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
    bool hasMissingArrayElements() const { return m_hasMissingArrayElements; }

    bool operator==(const DataSeries &other) const { return m_times == other.m_times && m_values == other.m_values; }
    bool operator!=(const DataSeries &other) const { return !(*this == other); }

private:
    DataSeries(QVector<double> times, QVector<Value> values, bool hasMissingArrayElements)
        : m_times(std::move(times))
        , m_values(std::move(values))
        , m_hasMissingArrayElements(hasMissingArrayElements)
    {
    }

    QVector<double> m_times;
    QVector<Value> m_values;
    bool m_hasMissingArrayElements = false;
};

bool isAvailableData(const Value &value);
Value sampleData(const DataSeries &series, DataInterpolationMode mode, double time);
Value dataAtTime(const DataSeries &series, double time);
Value dataBetweenTimes(const DataSeries &series, double time, DataInterpolationMode mode);
int dataTotalPoints(const DataSeries &series);
double dataFirstTime(const DataSeries &series);
double dataLastTime(const DataSeries &series);
double dataMin(const DataSeries &series, double start, double end);
double dataMax(const DataSeries &series, double start, double end);
double dataMean(const DataSeries &series, double start, double end);
double dataMedian(const DataSeries &series, double start, double end);
double dataStdv(const DataSeries &series, double start, double end);

} // namespace qds::core
