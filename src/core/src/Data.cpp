#include <core/Data.h>

#include <algorithm>
#include <cmath>
#include <variant>

namespace qds::core {
namespace {

bool validArraySample(const ArrayValue &array)
{
    return !array.dimensions().isEmpty() && array.dimensions().size() == array.shape().size()
        && ArrayStorage::elementCount(array.shape()) == array.values().size();
}

template <bool CheckMissing>
Value interpolateImpl(const Value &left, const Value &right, double leftTime, double rightTime, double time,
    bool *arrayMissing)
{
    if constexpr (CheckMissing)
        *arrayMissing = false;
    if (rightTime == leftTime)
        return left;
    const double fraction = (time - leftTime) / (rightTime - leftTime);
    if (const auto *leftScalar = std::get_if<double>(&left)) {
        const auto *rightScalar = std::get_if<double>(&right);
        return *leftScalar + (*rightScalar - *leftScalar) * fraction;
    }
    const ArrayValue &leftArray = std::get<ArrayValue>(left);
    const ArrayValue &rightArray = std::get<ArrayValue>(right);
    QVector<double> values(leftArray.values().size());
    for (int index = 0; index < values.size(); ++index) {
        if constexpr (CheckMissing) {
            if (isMissingValue(leftArray.values()[index]) || isMissingValue(rightArray.values()[index])) {
                *arrayMissing = true;
                return missingValue();
            }
        }
        values[index] = leftArray.values()[index] + (rightArray.values()[index] - leftArray.values()[index]) * fraction;
    }
    return ArrayValue {leftArray.dimensions(), leftArray.shape(), std::move(values)};
}

Value interpolate(const Value &left, const Value &right, double leftTime, double rightTime, double time)
{
    return interpolateImpl<false>(left, right, leftTime, rightTime, time, nullptr);
}

Value interpolateChecked(const Value &left, const Value &right, double leftTime, double rightTime, double time,
    bool *arrayMissing)
{
    return interpolateImpl<true>(left, right, leftTime, rightTime, time, arrayMissing);
}

const double *availableScalar(const Value &value)
{
    const auto *scalar = std::get_if<double>(&value);
    return scalar && !isMissingValue(*scalar) ? scalar : nullptr;
}

const double *availableElement(const Value &value, int element)
{
    if (const auto *scalar = availableScalar(value))
        return scalar;
    const auto *array = std::get_if<ArrayValue>(&value);
    if (!array)
        return nullptr;
    const double *item = &array->values()[element];
    return isMissingValue(*item) ? nullptr : item;
}

bool hasMissingElement(const Value &value)
{
    const auto *array = std::get_if<ArrayValue>(&value);
    if (!array)
        return false;
    for (const double item : array->values()) {
        if (isMissingValue(item))
            return true;
    }
    return false;
}

Value samplePartiallyMissingArray(const DataSeries &series, DataInterpolationMode mode, double time, int upperIndex,
    int left, int right, bool clampEndpoints)
{
    const ArrayValue *layout = left >= 0 ? std::get_if<ArrayValue>(&series.values()[left]) : nullptr;
    if (!layout && right < series.size())
        layout = std::get_if<ArrayValue>(&series.values()[right]);
    if (!layout)
        return missingValue();
    QVector<double> output(layout->values().size());
    for (int element = 0; element < output.size(); ++element) {
        int leftIndex = upperIndex - 1;
        const double *leftValue = nullptr;
        while (leftIndex >= 0) {
            leftValue = availableElement(series.values()[leftIndex], element);
            if (leftValue)
                break;
            --leftIndex;
        }
        int rightIndex = upperIndex;
        const double *rightValue = nullptr;
        while (rightIndex < series.size()) {
            rightValue = availableElement(series.values()[rightIndex], element);
            if (rightValue)
                break;
            ++rightIndex;
        }
        if (mode == DataInterpolationMode::HoldBackward || mode == DataInterpolationMode::LookForward) {
            const double *selected = nullptr;
            if (mode == DataInterpolationMode::HoldBackward)
                selected = leftValue ? leftValue : (clampEndpoints ? rightValue : nullptr);
            else
                selected = rightValue ? rightValue : (clampEndpoints ? leftValue : nullptr);
            output[element] = selected ? *selected : missingValue();
        } else if (!leftValue) {
            output[element] = clampEndpoints && rightValue ? *rightValue : missingValue();
        } else if (!rightValue) {
            output[element] = clampEndpoints ? *leftValue : missingValue();
        } else {
            const double fraction = (time - series.times()[leftIndex])
                / (series.times()[rightIndex] - series.times()[leftIndex]);
            output[element] = *leftValue + (*rightValue - *leftValue) * fraction;
        }
    }
    return ArrayValue {layout->dimensions(), layout->shape(), std::move(output)};
}

struct DataRange {
    int begin = 0;
    int end = 0;
};

DataRange dataRange(const DataSeries &series, double start, double end)
{
    if (!std::isfinite(start) || !std::isfinite(end) || isMissingValue(start) || isMissingValue(end) || start > end)
        return {};
    const int begin = static_cast<int>(std::lower_bound(series.times().begin(), series.times().end(), start)
        - series.times().begin());
    const int finish = static_cast<int>(std::upper_bound(series.times().begin(), series.times().end(), end)
        - series.times().begin());
    return {begin, finish};
}

} // namespace

bool isAvailableData(const Value &value)
{
    const auto *scalar = std::get_if<double>(&value);
    return !scalar || !isMissingValue(*scalar);
}

std::optional<DataSeries> DataSeries::create(QVector<double> times, QVector<Value> values)
{
    if (times.size() != values.size())
        return std::nullopt;
    const ArrayValue *layout = nullptr;
    bool hasScalar = false;
    bool hasMissingArrayElements = false;
    for (int index = 0; index < times.size(); ++index) {
        if (!std::isfinite(times[index]) || (index > 0 && times[index] <= times[index - 1]))
            return std::nullopt;
        if (!isAvailableData(values[index]))
            continue;
        if (const auto *array = std::get_if<ArrayValue>(&values[index])) {
            if (!validArraySample(*array) || hasScalar)
                return std::nullopt;
            if (layout && (layout->dimensions() != array->dimensions() || layout->shape() != array->shape()))
                return std::nullopt;
            hasMissingArrayElements = hasMissingArrayElements || hasMissingElement(values[index]);
            layout = array;
        } else {
            if (layout)
                return std::nullopt;
            hasScalar = true;
        }
    }
    return DataSeries(std::move(times), std::move(values), hasMissingArrayElements);
}

Value sampleData(const DataSeries &series, DataInterpolationMode mode, double time)
{
    const auto upper = std::lower_bound(series.times().begin(), series.times().end(), time);
    const int upperIndex = static_cast<int>(upper - series.times().begin());
    if (upperIndex < series.size() && *upper == time) {
        const Value &value = series.values()[upperIndex];
        if (isAvailableData(value))
            return value;
        if (mode == DataInterpolationMode::Raw)
            return missingValue();
    }
    if (mode == DataInterpolationMode::Raw || series.isEmpty())
        return missingValue();

    int left = upperIndex - 1;
    while (left >= 0 && !isAvailableData(series.values()[left]))
        --left;
    int right = upperIndex;
    while (right < series.size() && !isAvailableData(series.values()[right]))
        ++right;
    if (series.hasMissingArrayElements()) {
        if (mode == DataInterpolationMode::Interpolate && left >= 0 && right < series.size()
            && std::get_if<ArrayValue>(&series.values()[left])) {
            bool arrayMissing = false;
            Value interpolated = interpolateChecked(series.values()[left], series.values()[right], series.times()[left],
                series.times()[right], time, &arrayMissing);
            if (!arrayMissing)
                return interpolated;
            return samplePartiallyMissingArray(series, mode, time, upperIndex, left, right, true);
        }
        if ((left >= 0 && hasMissingElement(series.values()[left]))
            || (right < series.size() && hasMissingElement(series.values()[right])))
            return samplePartiallyMissingArray(series, mode, time, upperIndex, left, right, true);
    }
    if (mode == DataInterpolationMode::HoldBackward) {
        if (left >= 0)
            return series.values()[left];
        return right < series.size() ? series.values()[right] : Value(missingValue());
    }
    if (mode == DataInterpolationMode::LookForward) {
        if (right < series.size())
            return series.values()[right];
        return left >= 0 ? series.values()[left] : Value(missingValue());
    }
    if (left < 0)
        return right < series.size() ? series.values()[right] : Value(missingValue());
    if (right >= series.size())
        return series.values()[left];
    return interpolate(series.values()[left], series.values()[right], series.times()[left], series.times()[right], time);
}

Value dataAtTime(const DataSeries &series, double time)
{
    if (isMissingValue(time)) {
        for (const Value &value : series.values()) {
            if (isAvailableData(value))
                return value;
        }
        return missingValue();
    }
    if (!std::isfinite(time))
        return missingValue();
    const auto found = std::lower_bound(series.times().begin(), series.times().end(), time);
    if (found == series.times().end() || *found != time)
        return missingValue();
    const int index = static_cast<int>(found - series.times().begin());
    return isAvailableData(series.values()[index]) ? series.values()[index] : Value(missingValue());
}

Value dataBetweenTimes(const DataSeries &series, double time, DataInterpolationMode mode)
{
    if (!std::isfinite(time) || isMissingValue(time) || series.isEmpty())
        return missingValue();
    if (mode == DataInterpolationMode::Raw)
        return dataAtTime(series, time);
    const auto upper = std::lower_bound(series.times().begin(), series.times().end(), time);
    const int upperIndex = static_cast<int>(upper - series.times().begin());
    if (upperIndex < series.size() && *upper == time && isAvailableData(series.values()[upperIndex]))
        return series.values()[upperIndex];
    int left = upperIndex - 1;
    while (left >= 0 && !isAvailableData(series.values()[left]))
        --left;
    int right = upperIndex;
    while (right < series.size() && !isAvailableData(series.values()[right]))
        ++right;
    if (series.hasMissingArrayElements()) {
        if (mode == DataInterpolationMode::Interpolate && left >= 0 && right < series.size()
            && std::get_if<ArrayValue>(&series.values()[left])) {
            bool arrayMissing = false;
            Value interpolated = interpolateChecked(series.values()[left], series.values()[right], series.times()[left],
                series.times()[right], time, &arrayMissing);
            if (!arrayMissing)
                return interpolated;
            return samplePartiallyMissingArray(series, mode, time, upperIndex, left, right, false);
        }
        if ((left >= 0 && hasMissingElement(series.values()[left]))
            || (right < series.size() && hasMissingElement(series.values()[right])))
            return samplePartiallyMissingArray(series, mode, time, upperIndex, left, right, false);
    }
    if (left < 0 || right >= series.size())
        return missingValue();
    if (mode == DataInterpolationMode::HoldBackward)
        return series.values()[left];
    if (mode == DataInterpolationMode::LookForward)
        return series.values()[right];
    return interpolate(series.values()[left], series.values()[right], series.times()[left], series.times()[right], time);
}

int dataTotalPoints(const DataSeries &series)
{
    int count = 0;
    for (const Value &value : series.values())
        count += isAvailableData(value) ? 1 : 0;
    return count;
}

double dataFirstTime(const DataSeries &series)
{
    for (int index = 0; index < series.size(); ++index) {
        if (isAvailableData(series.values()[index]))
            return series.times()[index];
    }
    return missingValue();
}

double dataLastTime(const DataSeries &series)
{
    for (int index = series.size() - 1; index >= 0; --index) {
        if (isAvailableData(series.values()[index]))
            return series.times()[index];
    }
    return missingValue();
}

double dataMin(const DataSeries &series, double start, double end)
{
    const DataRange range = dataRange(series, start, end);
    double result = 0.0;
    int count = 0;
    for (int index = range.begin; index < range.end; ++index) {
        const double *value = availableScalar(series.values()[index]);
        if (!value)
            continue;
        result = count++ == 0 ? *value : std::min(result, *value);
    }
    return count > 0 ? result : missingValue();
}

double dataMax(const DataSeries &series, double start, double end)
{
    const DataRange range = dataRange(series, start, end);
    double result = 0.0;
    int count = 0;
    for (int index = range.begin; index < range.end; ++index) {
        const double *value = availableScalar(series.values()[index]);
        if (!value)
            continue;
        result = count++ == 0 ? *value : std::max(result, *value);
    }
    return count > 0 ? result : missingValue();
}

double dataMean(const DataSeries &series, double start, double end)
{
    const DataRange range = dataRange(series, start, end);
    double sum = 0.0;
    int count = 0;
    for (int index = range.begin; index < range.end; ++index) {
        const double *value = availableScalar(series.values()[index]);
        if (!value)
            continue;
        sum += *value;
        ++count;
    }
    return count > 0 ? sum / count : missingValue();
}

double dataMedian(const DataSeries &series, double start, double end)
{
    const DataRange range = dataRange(series, start, end);
    QVector<double> values;
    values.reserve(range.end - range.begin);
    for (int index = range.begin; index < range.end; ++index) {
        const double *value = availableScalar(series.values()[index]);
        if (value)
            values.push_back(*value);
    }
    if (values.isEmpty())
        return missingValue();
    std::sort(values.begin(), values.end());
    const int middle = values.size() / 2;
    if (values.size() % 2 != 0)
        return values[middle];
    return values[middle - 1] + (values[middle] - values[middle - 1]) / 2.0;
}

double dataStdv(const DataSeries &series, double start, double end)
{
    const DataRange range = dataRange(series, start, end);
    double mean = 0.0;
    double squaredDeviations = 0.0;
    int count = 0;
    for (int index = range.begin; index < range.end; ++index) {
        const double *value = availableScalar(series.values()[index]);
        if (!value)
            continue;
        ++count;
        const double delta = *value - mean;
        mean += delta / count;
        squaredDeviations += delta * (*value - mean);
    }
    return count >= 2 ? std::sqrt(squaredDeviations / (count - 1)) : missingValue();
}

} // namespace qds::core
