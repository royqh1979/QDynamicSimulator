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

Value interpolate(const Value &left, const Value &right, double leftTime, double rightTime, double time)
{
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
    for (int index = 0; index < values.size(); ++index)
        values[index] = leftArray.values()[index] + (rightArray.values()[index] - leftArray.values()[index]) * fraction;
    return ArrayValue {leftArray.dimensions(), leftArray.shape(), std::move(values)};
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
            layout = array;
        } else {
            if (layout)
                return std::nullopt;
            hasScalar = true;
        }
    }
    return DataSeries(std::move(times), std::move(values));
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

} // namespace qds::core
