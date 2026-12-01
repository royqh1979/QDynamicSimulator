#pragma once

#include <QVector>
#include <QString>

#include <algorithm>
#include <cstddef>
#include <numeric>

namespace qds::core::ArrayStorage {

inline std::size_t elementCount(const QVector<std::size_t> &shape)
{
    std::size_t count = 1;
    for (const std::size_t size : shape)
        count *= size;
    return count;
}

inline QVector<std::size_t> strides(const QVector<std::size_t> &shape)
{
    QVector<std::size_t> result(shape.size(), 1);
    for (int index = shape.size(); index-- > 1;)
        result[index - 1] = result[index] * shape[index];
    return result;
}

inline std::size_t flatIndex(const QVector<std::size_t> &coordinates, const QVector<std::size_t> &shape)
{
    std::size_t flat = 0;
    for (int index = 0; index < coordinates.size(); ++index)
        flat = flat * shape[index] + coordinates[index];
    return flat;
}

inline QVector<std::size_t> coordinates(std::size_t flat, const QVector<std::size_t> &shape)
{
    const QVector<std::size_t> steps = strides(shape);
    QVector<std::size_t> result(shape.size());
    for (int index = 0; index < shape.size(); ++index) {
        result[index] = flat / steps[index];
        flat %= steps[index];
    }
    return result;
}

inline bool sameLayout(const QVector<QString> &leftDimensions, const QVector<std::size_t> &leftShape,
    const QVector<QString> &rightDimensions, const QVector<std::size_t> &rightShape)
{
    return leftDimensions == rightDimensions && leftShape == rightShape;
}

inline bool compatibleDimensions(const QVector<QString> &leftDimensions, const QVector<std::size_t> &leftShape,
    const QVector<QString> &rightDimensions, const QVector<std::size_t> &rightShape)
{
    if (leftDimensions.size() != rightDimensions.size() || leftShape.size() != leftDimensions.size()
        || rightShape.size() != rightDimensions.size())
        return false;
    for (int left = 0; left < leftDimensions.size(); ++left) {
        const auto found = std::find(rightDimensions.begin(), rightDimensions.end(), leftDimensions[left]);
        if (found == rightDimensions.end())
            return false;
        const std::size_t right = static_cast<std::size_t>(found - rightDimensions.begin());
        if (leftShape[left] != rightShape[right])
            return false;
    }
    return true;
}

inline bool broadcastableDimensions(const QVector<QString> &sourceDimensions, const QVector<std::size_t> &sourceShape,
    const QVector<QString> &targetDimensions, const QVector<std::size_t> &targetShape)
{
    if (sourceDimensions.size() > targetDimensions.size() || sourceShape.size() != sourceDimensions.size()
        || targetShape.size() != targetDimensions.size())
        return false;
    for (int source = 0; source < sourceDimensions.size(); ++source) {
        const auto found = std::find(targetDimensions.begin(), targetDimensions.end(), sourceDimensions[source]);
        if (found == targetDimensions.end())
            return false;
        const std::size_t target = static_cast<std::size_t>(found - targetDimensions.begin());
        if (sourceShape[source] != targetShape[target])
            return false;
    }
    return true;
}

inline QVector<std::size_t> reorderMapping(const QVector<QString> &sourceDimensions,
    const QVector<std::size_t> &sourceShape, const QVector<QString> &targetDimensions,
    const QVector<std::size_t> &targetShape)
{
    if (!broadcastableDimensions(sourceDimensions, sourceShape, targetDimensions, targetShape))
        return {};
    std::size_t count = 1;
    for (const std::size_t size : targetShape)
        count *= size;
    QVector<std::size_t> result(count);
    if (sameLayout(sourceDimensions, sourceShape, targetDimensions, targetShape)) {
        std::iota(result.begin(), result.end(), 0);
        return result;
    }
    QVector<std::size_t> targetPositions;
    targetPositions.reserve(sourceDimensions.size());
    for (const QString &name : sourceDimensions)
        targetPositions.push_back(static_cast<std::size_t>(std::find(targetDimensions.begin(),
            targetDimensions.end(), name) - targetDimensions.begin()));
    const QVector<std::size_t> sourceStrides = strides(sourceShape);
    for (std::size_t flat = 0; flat < count; ++flat) {
        const QVector<std::size_t> coordinates = ArrayStorage::coordinates(flat, targetShape);
        std::size_t sourceFlat = 0;
        for (int index = 0; index < targetPositions.size(); ++index)
            sourceFlat += coordinates[targetPositions[index]] * sourceStrides[index];
        result[flat] = sourceFlat;
    }
    return result;
}

inline QVector<double> reorderedValues(const QVector<double> &values, const QVector<QString> &sourceDimensions,
    const QVector<std::size_t> &sourceShape, const QVector<QString> &targetDimensions,
    const QVector<std::size_t> &targetShape)
{
    const QVector<std::size_t> mapping = reorderMapping(sourceDimensions, sourceShape, targetDimensions, targetShape);
    if (mapping.size() != elementCount(targetShape))
        return {};
    if (sameLayout(sourceDimensions, sourceShape, targetDimensions, targetShape))
        return values;
    QVector<double> result(mapping.size());
    for (int target = 0; target < result.size(); ++target)
        result[target] = values[mapping[target]];
    return result;
}

} // namespace qds::core::ArrayStorage
