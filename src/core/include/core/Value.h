#pragma once

#include <core/ArrayStorage.h>
#include <core/Dimension.h>

#include <memory>
#include <QString>
#include <variant>
#include <QVector>

namespace qds::core {

struct ArrayData {
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
    QVector<double> values;
};

class ArrayValue
{
public:
    ArrayValue() : ArrayValue({}, {}, {}) {}
    ArrayValue(QVector<QString> dimensions, QVector<std::size_t> shape, QVector<double> values);

    const QVector<QString> &dimensions() const { return m_data->dimensions; }
    const QVector<std::size_t> &shape() const { return m_data->shape; }
    const QVector<double> &values() const { return m_data->values; }
    QVector<double> &values();

    bool operator==(const ArrayValue &other) const;

private:
    std::shared_ptr<ArrayData> m_data;
};

using Value = std::variant<double, ArrayValue>;

} // namespace qds::core
