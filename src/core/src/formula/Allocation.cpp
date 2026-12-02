#include <core/formula/Allocation.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>

namespace qds::core {
namespace {

EvaluationResult failure(const FormulaNode &node, QString message)
{
    return {std::nullopt, std::move(message), node.span()};
}

bool validArray(const ArrayValue &array)
{
    return !array.dimensions().isEmpty() && array.dimensions().size() == array.shape().size()
        && ArrayStorage::elementCount(array.shape()) == static_cast<std::size_t>(array.values().size());
}

struct ValueView {
    const Value *value = nullptr;
    const ArrayValue *array = nullptr;
    QVector<std::size_t> positions;
    QVector<std::size_t> steps;

    double at(const QVector<std::size_t> &coordinates) const
    {
        if (!array)
            return *std::get_if<double>(value);
        std::size_t flat = 0;
        for (std::size_t index = 0; index < positions.size(); ++index)
            flat += coordinates[positions[index]] * steps[index];
        return array->values()[flat];
    }
};

std::optional<ValueView> bindView(const Value &value, const QVector<QString> &dimensions,
    const EvaluationContext &context)
{
    ValueView view {&value};
    view.array = std::get_if<ArrayValue>(&value);
    if (!view.array)
        return view;
    if (!validArray(*view.array) || view.array->dimensions().size() > dimensions.size())
        return std::nullopt;
    for (std::size_t position = 0; position < view.array->dimensions().size(); ++position) {
        const QString &name = view.array->dimensions()[position];
        const Dimension *dimension = context.readDimension ? context.readDimension(name) : nullptr;
        if (!dimension || view.array->shape()[position] != dimension->elements.size())
            return std::nullopt;
        const auto target = dimensions.indexOf(name);
        if (target < 0)
            return std::nullopt;
        view.positions.push_back(static_cast<std::size_t>(target));
    }
    view.steps = ArrayStorage::strides(view.array->shape());
    return view;
}

bool appendBatchAxes(const Value &value, int trailingDimensions, QVector<QString> &dimensions,
    QVector<std::size_t> &shape)
{
    const ArrayValue *array = std::get_if<ArrayValue>(&value);
    if (!array)
        return true;
    if (!validArray(*array))
        return false;
    const int count = array->dimensions().size() - trailingDimensions;
    for (int position = 0; position < count; ++position) {
        const QString &name = array->dimensions()[position];
        const auto existing = dimensions.indexOf(name);
        if (existing >= 0) {
            if (shape[existing] != array->shape()[position])
                return false;
            continue;
        }
        dimensions.push_back(name);
        shape.push_back(array->shape()[position]);
    }
    return true;
}

struct Request {
    double quantity = 0.0;
    double priority = 0.0;
    std::size_t original = 0;
};

std::optional<QVector<double>> allocateOne(const QVector<double> &requests,
    const QVector<double> &priorities, double width, double supply)
{
    QVector<double> output(requests.size(), 0.0);
    if (!std::isfinite(width) || width <= 0.0 || !std::isfinite(supply) || supply < 0.0)
        return std::nullopt;
    double total = 0.0;
    QVector<Request> items;
    for (int index = 0; index < requests.size(); ++index) {
        if (!std::isfinite(requests[index]) || requests[index] < 0.0 || !std::isfinite(priorities[index]))
            return std::nullopt;
        total += requests[index];
        if (requests[index] != 0.0)
            items.push_back({requests[index], priorities[index], static_cast<std::size_t>(index)});
    }
    if (supply >= total) {
        for (const Request &item : items)
            output[item.original] = item.quantity;
        return output;
    }
    if (supply == 0.0)
        return output;

    std::stable_sort(items.begin(), items.end(), [](const Request &left, const Request &right) {
        return left.priority > right.priority;
    });
    const int count = items.size();
    QVector<double> allocated(count, 0.0);
    QVector<double> distances(count, std::numeric_limits<double>::infinity());
    for (int index = 0; index + 1 < count; ++index)
        distances[index] = std::min((items[index].priority - items[index + 1].priority) / width, 1.0)
            * items[index].quantity;
    QVector<bool> active(count, false);
    active[0] = true;
    int latest = 0;
    double remaining = supply;
    while (remaining > 0.0) {
        double activeTotal = 0.0;
        for (int index = 0; index < count; ++index) {
            if (active[index])
                activeTotal += items[index].quantity;
        }
        if (activeTotal <= 0.0 || !std::isfinite(activeTotal))
            return std::nullopt;
        QVector<double> slopes(count, 0.0);
        for (int index = 0; index < count; ++index) {
            if (active[index])
                slopes[index] = items[index].quantity / activeTotal;
        }
        double nextFull = std::numeric_limits<double>::infinity();
        for (int index = 0; index < count; ++index) {
            if (active[index])
                nextFull = std::min(nextFull, (items[index].quantity - allocated[index]) / slopes[index]);
        }
        double nextStart = std::numeric_limits<double>::infinity();
        if (latest + 1 < count)
            nextStart = (distances[latest] - allocated[latest]) / slopes[latest];
        const double step = std::min({remaining, nextFull, nextStart});
        if (!std::isfinite(step) || step < 0.0)
            return std::nullopt;
        bool changed = false;
        for (int index = 0; index < count; ++index) {
            if (active[index])
                allocated[index] += slopes[index] * step;
        }
        if (step == nextStart) {
            ++latest;
            active[latest] = true;
            changed = true;
        }
        if (step == nextFull) {
            for (int index = 0; index < count; ++index) {
                if (active[index] && allocated[index] == items[index].quantity) {
                    active[index] = false;
                    changed = true;
                }
            }
        }
        remaining -= step;
        if (!changed && step == 0.0)
            return std::nullopt;
    }
    for (int index = 0; index < count; ++index)
        output[items[index].original] = allocated[index];
    return output;
}

double profileAllocation(double request, const double *profile, double priority)
{
    const double center = profile[1];
    const double width = profile[2];
    if (request == 0.0)
        return 0.0;
    switch (static_cast<int>(profile[0])) {
    case 1:
        if (priority <= center - width / 2.0)
            return request;
        if (priority < center + width / 2.0)
            return request * (1.0 - (priority - center + width / 2.0) / width);
        return 0.0;
    case 2:
        if (priority <= center - width / 2.0)
            return request;
        if (priority < center)
            return request * (1.0 - 2.0 * std::pow(priority - center + width / 2.0, 2.0) / (width * width));
        if (priority < center + width / 2.0)
            return 2.0 * request * std::pow(center + width / 2.0 - priority, 2.0) / (width * width);
        return 0.0;
    case 3:
        return request * 0.5 * (2.0 - std::erfc((center - priority) / (std::sqrt(2.0) * width)));
    case 4:
        return priority < center
            ? request * (1.0 - 0.5 * std::exp((priority - center) / width))
            : request * 0.5 * std::exp((center - priority) / width);
    default:
        return std::numeric_limits<double>::quiet_NaN();
    }
}

double allocationAt(const QVector<double> &requests, const QVector<double> &profiles, double priority)
{
    double result = 0.0;
    for (int index = 0; index < requests.size(); ++index)
        result += profileAllocation(requests[index], profiles.constData() + index * 4, priority);
    return result;
}

std::optional<QVector<double>> allocateAvailableOne(const QVector<double> &requests,
    const QVector<double> &profiles, double available)
{
    if (!std::isfinite(available) || available < 0.0 || profiles.size() != requests.size() * 4)
        return std::nullopt;
    double total = 0.0;
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();
    for (int index = 0; index < requests.size(); ++index) {
        const double *profile = profiles.constData() + index * 4;
        if (!std::isfinite(requests[index]) || requests[index] < 0.0
            || !std::isfinite(profile[0]) || std::floor(profile[0]) != profile[0]
            || profile[0] < 1.0 || profile[0] > 4.0 || !std::isfinite(profile[1])
            || !std::isfinite(profile[2]) || profile[2] <= 0.0)
            return std::nullopt;
        total += requests[index];
        low = std::min(low, profile[1] - profile[2]);
        high = std::max(high, profile[1] + profile[2]);
    }
    if (!std::isfinite(total))
        return std::nullopt;
    if (available >= total)
        return requests;
    if (available == 0.0)
        return QVector<double>(requests.size(), 0.0);
    bool bracketed = false;
    for (int iteration = 0; iteration < 64; ++iteration) {
        const bool lowEnough = allocationAt(requests, profiles, low) >= available;
        const bool highEnough = allocationAt(requests, profiles, high) <= available;
        if (lowEnough && highEnough) {
            bracketed = true;
            break;
        }
        const double distance = std::max(1.0, high - low);
        if (!lowEnough)
            low -= distance;
        if (!highEnough)
            high += distance;
    }
    if (!bracketed)
        return std::nullopt;
    for (int iteration = 0; iteration < 80; ++iteration) {
        const double middle = (low + high) / 2.0;
        if (allocationAt(requests, profiles, middle) > available)
            low = middle;
        else
            high = middle;
    }
    const double priority = (low + high) / 2.0;
    QVector<double> output(requests.size());
    for (int index = 0; index < requests.size(); ++index)
        output[index] = profileAllocation(requests[index], profiles.constData() + index * 4, priority);
    return output;
}

std::optional<QVector<double>> allocateAtMarketPriority(const QVector<double> &requests,
    const QVector<double> &priorities, double width, double marketPriority)
{
    if (!std::isfinite(width) || width <= 0.0 || !std::isfinite(marketPriority)
        || requests.size() != priorities.size())
        return std::nullopt;
    QVector<double> output(requests.size());
    for (int index = 0; index < requests.size(); ++index) {
        if (!std::isfinite(requests[index]) || requests[index] < 0.0 || !std::isfinite(priorities[index]))
            return std::nullopt;
        const double fraction = (priorities[index] + width / 2.0 - marketPriority) / width;
        output[index] = requests[index] * std::clamp(fraction, 0.0, 1.0);
    }
    return output;
}

std::optional<double> marketPriority(const QVector<double> &requests, const QVector<double> &priorities,
    double width, double supply)
{
    if (!std::isfinite(supply) || supply < 0.0 || requests.isEmpty() || requests.size() != priorities.size())
        return std::nullopt;
    double total = 0.0;
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();
    for (int index = 0; index < requests.size(); ++index) {
        if (!std::isfinite(requests[index]) || requests[index] < 0.0 || !std::isfinite(priorities[index]))
            return std::nullopt;
        total += requests[index];
        low = std::min(low, priorities[index] - width / 2.0);
        high = std::max(high, priorities[index] + width / 2.0);
    }
    if (!std::isfinite(width) || width <= 0.0 || !std::isfinite(total))
        return std::nullopt;
    if (supply >= total)
        return low;
    if (supply == 0.0)
        return high;
    for (int iteration = 0; iteration < 80; ++iteration) {
        const double middle = (low + high) / 2.0;
        const auto allocated = allocateAtMarketPriority(requests, priorities, width, middle);
        if (!allocated)
            return std::nullopt;
        if (std::accumulate(allocated->begin(), allocated->end(), 0.0) > supply)
            low = middle;
        else
            high = middle;
    }
    return (low + high) / 2.0;
}

std::optional<double> demandAtPrice(double quantity, const double *profile, double price)
{
    if (!std::isfinite(quantity) || quantity < 0.0 || !std::isfinite(price)
        || !std::isfinite(profile[0]) || std::floor(profile[0]) != profile[0]
        || profile[0] < 0.0 || profile[0] > 5.0)
        return std::nullopt;
    const int type = static_cast<int>(profile[0]);
    if (type == 0)
        return quantity;
    if (type >= 1 && type <= 4) {
        if (!std::isfinite(profile[1]) || !std::isfinite(profile[2]) || profile[2] <= 0.0)
            return std::nullopt;
        return profileAllocation(quantity, profile, price);
    }
    if (!std::isfinite(profile[1]) || profile[1] == 0.0 || !std::isfinite(profile[2]) || profile[2] <= 0.0
        || !std::isfinite(profile[3]))
        return std::nullopt;
    if (profile[3] <= 0.0)
        return quantity;
    const double base = price > profile[2] ? price / profile[1] : profile[2] / profile[1];
    const double result = quantity * std::pow(base, -profile[3]);
    return std::isfinite(result) ? std::optional<double>(result) : std::nullopt;
}

std::optional<double> supplyAtPrice(double quantity, const double *profile, double price)
{
    if (!std::isfinite(quantity) || quantity < 0.0 || !std::isfinite(price)
        || !std::isfinite(profile[0]) || std::floor(profile[0]) != profile[0]
        || profile[0] < 0.0 || profile[0] > 5.0)
        return std::nullopt;
    const int type = static_cast<int>(profile[0]);
    if (type == 0)
        return quantity;
    if (type >= 1 && type <= 4) {
        if (!std::isfinite(profile[1]) || !std::isfinite(profile[2]) || profile[2] <= 0.0)
            return std::nullopt;
        return quantity - profileAllocation(quantity, profile, price);
    }
    if (!std::isfinite(profile[1]) || profile[1] == 0.0 || !std::isfinite(profile[2]) || profile[2] <= 0.0
        || !std::isfinite(profile[3]))
        return std::nullopt;
    if (profile[3] <= 0.0)
        return quantity;
    const double base = price < profile[2] ? price / profile[1] : profile[2] / profile[1];
    const double result = quantity * std::pow(base, profile[3]);
    return std::isfinite(result) ? std::optional<double>(result) : std::nullopt;
}

} // namespace

EvaluationResult evaluateAllocateByPriority(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context)
{
    const ArrayValue *requests = std::get_if<ArrayValue>(&arguments[0]);
    const ArrayValue *priorities = std::get_if<ArrayValue>(&arguments[1]);
    const auto *sizeValue = std::get_if<double>(&arguments[2]);
    if (!requests || !priorities || !validArray(*requests) || !validArray(*priorities)
        || requests->dimensions().isEmpty() || priorities->dimensions().isEmpty()
        || requests->dimensions().back() != priorities->dimensions().back()
        || requests->shape().back() != priorities->shape().back() || !sizeValue
        || !std::isfinite(*sizeValue) || std::floor(*sizeValue) != *sizeValue
        || *sizeValue != static_cast<double>(requests->shape().back()))
        return failure(node, "ALLOCATE BY PRIORITY requires matching allocation dimensions and size");

    QVector<QString> batchDimensions;
    QVector<std::size_t> batchShape;
    if (!appendBatchAxes(arguments[4], 0, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[3], 0, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[1], 1, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[0], 1, batchDimensions, batchShape))
        return failure(node, "ALLOCATE BY PRIORITY batch dimensions are incompatible");
    QVector<QString> outputDimensions = batchDimensions;
    outputDimensions.push_back(requests->dimensions().back());
    QVector<std::size_t> outputShape = batchShape;
    outputShape.push_back(requests->shape().back());
    const auto requestView = bindView(arguments[0], outputDimensions, context);
    const auto priorityView = bindView(arguments[1], outputDimensions, context);
    const auto widthView = bindView(arguments[3], batchDimensions, context);
    const auto supplyView = bindView(arguments[4], batchDimensions, context);
    if (!requestView || !priorityView || !widthView || !supplyView)
        return failure(node, "ALLOCATE BY PRIORITY array dimensions are incompatible");

    const std::size_t size = requests->shape().back();
    const std::size_t batches = ArrayStorage::elementCount(batchShape);
    QVector<double> output(ArrayStorage::elementCount(outputShape), 0.0);
    for (std::size_t batch = 0; batch < batches; ++batch) {
        const QVector<std::size_t> batchCoordinates = ArrayStorage::coordinates(batch, batchShape);
        QVector<std::size_t> coordinates = batchCoordinates;
        coordinates.push_back(0);
        QVector<double> requestValues(size);
        QVector<double> priorityValues(size);
        for (std::size_t index = 0; index < size; ++index) {
            coordinates.back() = index;
            requestValues[index] = requestView->at(coordinates);
            priorityValues[index] = priorityView->at(coordinates);
        }
        auto allocated = allocateOne(requestValues, priorityValues, widthView->at(batchCoordinates),
            supplyView->at(batchCoordinates));
        if (!allocated)
            return failure(node, "Invalid ALLOCATE BY PRIORITY request, width, or supply");
        for (std::size_t index = 0; index < size; ++index)
            output[batch * size + index] = (*allocated)[index];
    }
    return {Value(ArrayValue {outputDimensions, outputShape, std::move(output)}), {}, {}};
}

EvaluationResult evaluateAllocateAvailable(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context)
{
    const ArrayValue *requests = std::get_if<ArrayValue>(&arguments[0]);
    const ArrayValue *profiles = std::get_if<ArrayValue>(&arguments[1]);
    if (!requests || !profiles || !validArray(*requests) || !validArray(*profiles)
        || requests->dimensions().isEmpty() || profiles->dimensions().size() < 2
        || requests->dimensions().back() != profiles->dimensions()[profiles->dimensions().size() - 2]
        || requests->shape().back() != profiles->shape()[profiles->shape().size() - 2]
        || profiles->shape().back() != 4)
        return failure(node, "ALLOCATE AVAILABLE requires requests and four-value priority profiles");

    QVector<QString> batchDimensions;
    QVector<std::size_t> batchShape;
    if (!appendBatchAxes(arguments[2], 0, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[0], 1, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[1], 2, batchDimensions, batchShape))
        return failure(node, "ALLOCATE AVAILABLE batch dimensions are incompatible");
    QVector<QString> outputDimensions = batchDimensions;
    outputDimensions.push_back(requests->dimensions().back());
    QVector<std::size_t> outputShape = batchShape;
    outputShape.push_back(requests->shape().back());
    QVector<QString> profileDimensions = outputDimensions;
    profileDimensions.push_back(profiles->dimensions().back());
    const auto requestView = bindView(arguments[0], outputDimensions, context);
    const auto profileView = bindView(arguments[1], profileDimensions, context);
    const auto availableView = bindView(arguments[2], batchDimensions, context);
    if (!requestView || !profileView || !availableView)
        return failure(node, "ALLOCATE AVAILABLE array dimensions are incompatible");

    const std::size_t size = requests->shape().back();
    const std::size_t batches = ArrayStorage::elementCount(batchShape);
    QVector<double> output(ArrayStorage::elementCount(outputShape), 0.0);
    for (std::size_t batch = 0; batch < batches; ++batch) {
        const QVector<std::size_t> batchCoordinates = ArrayStorage::coordinates(batch, batchShape);
        QVector<std::size_t> coordinates = batchCoordinates;
        coordinates.push_back(0);
        coordinates.push_back(0);
        QVector<double> requestValues(size);
        QVector<double> profileValues(size * 4);
        for (std::size_t index = 0; index < size; ++index) {
            coordinates[batchDimensions.size()] = index;
            requestValues[index] = requestView->at(coordinates);
            for (std::size_t item = 0; item < 4; ++item) {
                coordinates.back() = item;
                profileValues[index * 4 + item] = profileView->at(coordinates);
            }
        }
        auto allocated = allocateAvailableOne(requestValues, profileValues, availableView->at(batchCoordinates));
        if (!allocated)
            return failure(node, "Invalid ALLOCATE AVAILABLE request, priority profile, or availability");
        for (std::size_t index = 0; index < size; ++index)
            output[batch * size + index] = (*allocated)[index];
    }
    return {Value(ArrayValue {outputDimensions, outputShape, std::move(output)}), {}, {}};
}

EvaluationResult evaluateAllocP(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context)
{
    const ArrayValue *requests = std::get_if<ArrayValue>(&arguments[0]);
    const ArrayValue *priorities = std::get_if<ArrayValue>(&arguments[1]);
    if (!requests || !priorities || !validArray(*requests) || !validArray(*priorities)
        || requests->dimensions().isEmpty() || requests->dimensions() != priorities->dimensions()
        || requests->shape() != priorities->shape())
        return failure(node, "ALLOC P requires matching request and priority arrays");
    QVector<QString> batchDimensions;
    QVector<std::size_t> batchShape;
    if (!appendBatchAxes(arguments[3], 0, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[2], 0, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[0], 1, batchDimensions, batchShape))
        return failure(node, "ALLOC P batch dimensions are incompatible");
    QVector<QString> outputDimensions = batchDimensions;
    outputDimensions.push_back(requests->dimensions().back());
    QVector<std::size_t> outputShape = batchShape;
    outputShape.push_back(requests->shape().back());
    const auto requestView = bindView(arguments[0], outputDimensions, context);
    const auto priorityView = bindView(arguments[1], outputDimensions, context);
    const auto widthView = bindView(arguments[2], batchDimensions, context);
    const auto marketView = bindView(arguments[3], batchDimensions, context);
    if (!requestView || !priorityView || !widthView || !marketView)
        return failure(node, "ALLOC P array dimensions are incompatible");
    const std::size_t size = requests->shape().back();
    const std::size_t batches = ArrayStorage::elementCount(batchShape);
    QVector<double> output(ArrayStorage::elementCount(outputShape), 0.0);
    for (std::size_t batch = 0; batch < batches; ++batch) {
        const QVector<std::size_t> batchCoordinates = ArrayStorage::coordinates(batch, batchShape);
        QVector<std::size_t> coordinates = batchCoordinates;
        coordinates.push_back(0);
        QVector<double> requestValues(size);
        QVector<double> priorityValues(size);
        for (std::size_t index = 0; index < size; ++index) {
            coordinates.back() = index;
            requestValues[index] = requestView->at(coordinates);
            priorityValues[index] = priorityView->at(coordinates);
        }
        const auto allocated = allocateAtMarketPriority(requestValues, priorityValues,
            widthView->at(batchCoordinates), marketView->at(batchCoordinates));
        if (!allocated)
            return failure(node, "Invalid ALLOC P request, priority, width, or market priority");
        for (std::size_t index = 0; index < size; ++index)
            output[batch * size + index] = (*allocated)[index];
    }
    return {Value(ArrayValue {outputDimensions, outputShape, std::move(output)}), {}, {}};
}

EvaluationResult evaluateMarketP(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context)
{
    const ArrayValue *requests = std::get_if<ArrayValue>(&arguments[0]);
    const ArrayValue *priorities = std::get_if<ArrayValue>(&arguments[1]);
    const auto *sizeValue = std::get_if<double>(&arguments[2]);
    if (!requests || !priorities || !validArray(*requests) || !validArray(*priorities)
        || requests->dimensions().isEmpty() || requests->dimensions() != priorities->dimensions()
        || requests->shape() != priorities->shape() || !sizeValue || !std::isfinite(*sizeValue)
        || std::floor(*sizeValue) != *sizeValue || *sizeValue != static_cast<double>(requests->shape().back()))
        return failure(node, "MARKETP requires matching request/priority arrays and allocation size");
    QVector<QString> batchDimensions;
    QVector<std::size_t> batchShape;
    if (!appendBatchAxes(arguments[4], 0, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[3], 0, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[0], 1, batchDimensions, batchShape))
        return failure(node, "MARKETP batch dimensions are incompatible");
    QVector<QString> inputDimensions = batchDimensions;
    inputDimensions.push_back(requests->dimensions().back());
    const auto requestView = bindView(arguments[0], inputDimensions, context);
    const auto priorityView = bindView(arguments[1], inputDimensions, context);
    const auto widthView = bindView(arguments[3], batchDimensions, context);
    const auto supplyView = bindView(arguments[4], batchDimensions, context);
    if (!requestView || !priorityView || !widthView || !supplyView)
        return failure(node, "MARKETP array dimensions are incompatible");
    const std::size_t size = requests->shape().back();
    const std::size_t batches = ArrayStorage::elementCount(batchShape);
    QVector<double> output(batches);
    for (std::size_t batch = 0; batch < batches; ++batch) {
        const QVector<std::size_t> batchCoordinates = ArrayStorage::coordinates(batch, batchShape);
        QVector<std::size_t> coordinates = batchCoordinates;
        coordinates.push_back(0);
        QVector<double> requestValues(size);
        QVector<double> priorityValues(size);
        for (std::size_t index = 0; index < size; ++index) {
            coordinates.back() = index;
            requestValues[index] = requestView->at(coordinates);
            priorityValues[index] = priorityView->at(coordinates);
        }
        const auto priority = marketPriority(requestValues, priorityValues, widthView->at(batchCoordinates),
            supplyView->at(batchCoordinates));
        if (!priority)
            return failure(node, "Invalid MARKETP request, priority, width, or supply");
        output[batch] = *priority;
    }
    if (batchDimensions.isEmpty())
        return {Value(output[0]), {}, {}};
    return {Value(ArrayValue {batchDimensions, batchShape, std::move(output)}), {}, {}};
}

using PriceQuantity = std::optional<double> (*)(double, const double *, double);

EvaluationResult evaluateAtPrice(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context, PriceQuantity quantityAtPrice, bool supply)
{
    const char *functionName = supply ? "SUPPLY AT PRICE" : "DEMAND AT PRICE";
    const ArrayValue *requests = std::get_if<ArrayValue>(&arguments[0]);
    const ArrayValue *profiles = std::get_if<ArrayValue>(&arguments[1]);
    if (!requests || !profiles || !validArray(*requests) || !validArray(*profiles)
        || requests->dimensions().isEmpty() || profiles->dimensions().size() < 2
        || requests->dimensions().back() != profiles->dimensions()[profiles->dimensions().size() - 2]
        || requests->shape().back() != profiles->shape()[profiles->shape().size() - 2]
        || profiles->shape().back() != 4)
        return failure(node, QStringLiteral("%1 requires requests and four-value priority profiles").arg(functionName));
    QVector<QString> batchDimensions;
    QVector<std::size_t> batchShape;
    if (!appendBatchAxes(arguments[2], 0, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[0], 1, batchDimensions, batchShape)
        || !appendBatchAxes(arguments[1], 2, batchDimensions, batchShape))
        return failure(node, QStringLiteral("%1 batch dimensions are incompatible").arg(functionName));
    QVector<QString> outputDimensions = batchDimensions;
    outputDimensions.push_back(requests->dimensions().back());
    QVector<std::size_t> outputShape = batchShape;
    outputShape.push_back(requests->shape().back());
    QVector<QString> profileDimensions = outputDimensions;
    profileDimensions.push_back(profiles->dimensions().back());
    const auto requestView = bindView(arguments[0], outputDimensions, context);
    const auto profileView = bindView(arguments[1], profileDimensions, context);
    const auto priceView = bindView(arguments[2], batchDimensions, context);
    if (!requestView || !profileView || !priceView)
        return failure(node, QStringLiteral("%1 array dimensions are incompatible").arg(functionName));
    const std::size_t size = requests->shape().back();
    const std::size_t batches = ArrayStorage::elementCount(batchShape);
    QVector<double> output(ArrayStorage::elementCount(outputShape), 0.0);
    for (std::size_t batch = 0; batch < batches; ++batch) {
        const QVector<std::size_t> batchCoordinates = ArrayStorage::coordinates(batch, batchShape);
        QVector<std::size_t> coordinates = batchCoordinates;
        coordinates.push_back(0);
        coordinates.push_back(0);
        for (std::size_t index = 0; index < size; ++index) {
            coordinates[batchDimensions.size()] = index;
            const double quantity = requestView->at(coordinates);
            double profile[4];
            for (std::size_t item = 0; item < 4; ++item) {
                coordinates.back() = item;
                profile[item] = profileView->at(coordinates);
            }
            const auto result = quantityAtPrice(quantity, profile, priceView->at(batchCoordinates));
            if (!result)
                return failure(node, QStringLiteral("Invalid %1 quantity, profile, or price").arg(functionName));
            output[batch * size + index] = *result;
        }
    }
    return {Value(ArrayValue {outputDimensions, outputShape, std::move(output)}), {}, {}};
}

EvaluationResult evaluateDemandAtPrice(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context)
{
    return evaluateAtPrice(node, arguments, context, demandAtPrice, false);
}

EvaluationResult evaluateSupplyAtPrice(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context)
{
    return evaluateAtPrice(node, arguments, context, supplyAtPrice, true);
}

} // namespace qds::core
