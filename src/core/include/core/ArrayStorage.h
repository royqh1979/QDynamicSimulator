#pragma once

#include <QVector>
#include <QString>

#include <algorithm>
#include <cstddef>
#include <numeric>

namespace qds::core::ArrayStorage {

enum class Order {
    Logical,
    Canonical
};

inline QVector<std::size_t> strides(const QVector<std::size_t> &shape)
{
    QVector<std::size_t> result(shape.size(), 1);
    for (std::size_t index = shape.size(); index-- > 1;)
        result[index - 1] = result[index] * shape[index];
    return result;
}

inline QVector<std::size_t> positions(const QVector<QString> &dimensions, Order order)
{
    QVector<std::size_t> result(dimensions.size());
    std::iota(result.begin(), result.end(), 0);
    if (order == Order::Canonical) {
        std::sort(result.begin(), result.end(), [&dimensions](std::size_t left, std::size_t right) {
            return dimensions[left] < dimensions[right];
        });
    }
    return result;
}

inline QVector<std::size_t> storageStrides(const QVector<QString> &dimensions,
    const QVector<std::size_t> &shape, Order order)
{
    if (order == Order::Logical || std::is_sorted(dimensions.begin(), dimensions.end()))
        return strides(shape);
    const QVector<std::size_t> orderPositions = positions(dimensions, order);
    QVector<std::size_t> physicalShape(shape.size());
    for (std::size_t index = 0; index < shape.size(); ++index)
        physicalShape[orderPositions[index]] = shape[index];
    const QVector<std::size_t> physicalStrides = strides(physicalShape);
    QVector<std::size_t> result(shape.size());
    for (std::size_t index = 0; index < shape.size(); ++index)
        result[index] = physicalStrides[orderPositions[index]];
    return result;
}

inline std::size_t flatIndex(const QVector<std::size_t> &coordinates, const QVector<QString> &dimensions,
    const QVector<std::size_t> &shape, Order order)
{
    const QVector<std::size_t> steps = storageStrides(dimensions, shape, order);
    std::size_t flat = 0;
    for (std::size_t index = 0; index < coordinates.size(); ++index)
        flat += coordinates[index] * steps[index];
    return flat;
}

inline QVector<std::size_t> coordinates(std::size_t flat, const QVector<QString> &dimensions,
    const QVector<std::size_t> &shape, Order order)
{
    if (order == Order::Logical || std::is_sorted(dimensions.begin(), dimensions.end())) {
        const QVector<std::size_t> steps = strides(shape);
        QVector<std::size_t> result(shape.size());
        for (std::size_t index = 0; index < shape.size(); ++index) {
            result[index] = flat / steps[index];
            flat %= steps[index];
        }
        return result;
    }
    const QVector<std::size_t> orderPositions = positions(dimensions, order);
    QVector<std::size_t> physicalShape(shape.size());
    for (std::size_t index = 0; index < shape.size(); ++index)
        physicalShape[orderPositions[index]] = shape[index];
    const QVector<std::size_t> physicalStrides = strides(physicalShape);
    QVector<std::size_t> physicalCoordinates(shape.size());
    for (std::size_t index = 0; index < shape.size(); ++index) {
        physicalCoordinates[index] = flat / physicalStrides[index];
        flat %= physicalStrides[index];
    }
    QVector<std::size_t> result(shape.size());
    for (std::size_t index = 0; index < shape.size(); ++index)
        result[index] = physicalCoordinates[orderPositions[index]];
    return result;
}

inline bool sameLayout(const QVector<QString> &leftDimensions, const QVector<std::size_t> &leftShape,
    const QVector<QString> &rightDimensions, const QVector<std::size_t> &rightShape, Order order)
{
    if (leftDimensions.size() != rightDimensions.size() || leftShape.size() != rightShape.size())
        return false;
    for (std::size_t left = 0; left < leftDimensions.size(); ++left) {
        const auto found = std::find(rightDimensions.begin(), rightDimensions.end(), leftDimensions[left]);
        if (found == rightDimensions.end())
            return false;
        const std::size_t right = static_cast<std::size_t>(found - rightDimensions.begin());
        if (leftShape[left] != rightShape[right] || (order == Order::Logical && left != right))
            return false;
    }
    return true;
}

inline QVector<std::size_t> logicalToPhysicalMapping(const QVector<QString> &dimensions,
    const QVector<std::size_t> &shape, Order order)
{
    std::size_t count = 1;
    for (const std::size_t size : shape)
        count *= size;
    QVector<std::size_t> result(count);
    if (order == Order::Logical || std::is_sorted(dimensions.begin(), dimensions.end())) {
        std::iota(result.begin(), result.end(), 0);
        return result;
    }
    const QVector<std::size_t> logicalStrides = strides(shape);
    const QVector<std::size_t> physicalStrides = storageStrides(dimensions, shape, order);
    for (std::size_t flat = 0; flat < count; ++flat) {
        std::size_t remaining = flat;
        std::size_t physical = 0;
        for (std::size_t index = 0; index < shape.size(); ++index) {
            const std::size_t coordinate = remaining / logicalStrides[index];
            remaining %= logicalStrides[index];
            physical += coordinate * physicalStrides[index];
        }
        result[flat] = physical;
    }
    return result;
}

inline QVector<double> physicalValues(const QVector<double> &logicalValues, const QVector<QString> &dimensions,
    const QVector<std::size_t> &shape, Order order)
{
    if (order == Order::Logical || std::is_sorted(dimensions.begin(), dimensions.end()))
        return logicalValues;
    const QVector<std::size_t> mapping = logicalToPhysicalMapping(dimensions, shape, order);
    QVector<double> result(logicalValues.size());
    for (std::size_t flat = 0; flat < mapping.size(); ++flat)
        result[mapping[flat]] = logicalValues[flat];
    return result;
}

inline QVector<double> logicalValues(const QVector<double> &physicalValues, const QVector<QString> &dimensions,
    const QVector<std::size_t> &shape, Order order)
{
    if (order == Order::Logical || std::is_sorted(dimensions.begin(), dimensions.end()))
        return physicalValues;
    const QVector<std::size_t> mapping = logicalToPhysicalMapping(dimensions, shape, order);
    QVector<double> result(physicalValues.size());
    for (std::size_t flat = 0; flat < mapping.size(); ++flat)
        result[flat] = physicalValues[mapping[flat]];
    return result;
}

} // namespace qds::core::ArrayStorage
