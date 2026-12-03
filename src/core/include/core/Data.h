#pragma once

#include <core/MissingValue.h>
#include <core/Value.h>

#include <optional>
#include <QVector>

namespace qds::core {

enum class DataInterpolationMode {
    Interpolate,
    HoldBackward,
    LookForward,
    Raw
};

class DataSeries
{
public:
    DataSeries() = default;

    static std::optional<DataSeries> create(QVector<double> times, QVector<Value> values);

    int size() const { return m_times.size(); }
    bool isEmpty() const { return m_times.isEmpty(); }
    const QVector<double> &times() const { return m_times; }
    const QVector<Value> &values() const { return m_values; }

    bool operator==(const DataSeries &other) const { return m_times == other.m_times && m_values == other.m_values; }
    bool operator!=(const DataSeries &other) const { return !(*this == other); }

private:
    DataSeries(QVector<double> times, QVector<Value> values)
        : m_times(std::move(times))
        , m_values(std::move(values))
    {
    }

    QVector<double> m_times;
    QVector<Value> m_values;
};

bool isAvailableData(const Value &value);
Value sampleData(const DataSeries &series, DataInterpolationMode mode, double time);

} // namespace qds::core
