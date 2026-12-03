#include <core/Data.h>
#include <core/simulation/Simulation.h>
#include "DataCompiler.h"

#include <QElapsedTimer>
#include <QTextStream>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>

using namespace qds::core;

namespace {

std::atomic<quint64> allocationCount = 0;
std::atomic<quint64> allocationBytes = 0;

void recordAllocation(std::size_t size)
{
    allocationCount.fetch_add(1, std::memory_order_relaxed);
    allocationBytes.fetch_add(static_cast<quint64>(size), std::memory_order_relaxed);
}

Value referenceSample(const DataSeries &series, DataInterpolationMode mode, double time)
{
    if (series.isEmpty())
        return missingValue();
    const auto upper = std::lower_bound(series.times().begin(), series.times().end(), time);
    const int right = static_cast<int>(upper - series.times().begin());
    if (right < series.size() && series.times()[right] == time)
        return series.values()[right];
    if (mode == DataInterpolationMode::Raw)
        return missingValue();
    if (time <= series.times().front())
        return series.values().front();
    if (time >= series.times().back())
        return series.values().back();
    if (mode == DataInterpolationMode::HoldBackward)
        return series.values()[right - 1];
    if (mode == DataInterpolationMode::LookForward)
        return series.values()[right];
    const Value &leftValue = series.values()[right - 1];
    const Value &rightValue = series.values()[right];
    const double fraction = (time - series.times()[right - 1]) / (series.times()[right] - series.times()[right - 1]);
    if (const auto *leftScalar = std::get_if<double>(&leftValue)) {
        const auto *rightScalar = std::get_if<double>(&rightValue);
        return *leftScalar + (*rightScalar - *leftScalar) * fraction;
    }
    const ArrayValue &leftArray = std::get<ArrayValue>(leftValue);
    const ArrayValue &rightArray = std::get<ArrayValue>(rightValue);
    QVector<double> values(leftArray.values().size());
    for (int index = 0; index < values.size(); ++index)
        values[index] = leftArray.values()[index] + (rightArray.values()[index] - leftArray.values()[index]) * fraction;
    return ArrayValue {leftArray.dimensions(), leftArray.shape(), std::move(values)};
}

double checksum(const Value &value)
{
    if (const auto *scalar = std::get_if<double>(&value))
        return isMissingValue(*scalar) ? 0.0 : *scalar;
    double result = 0.0;
    for (const double item : std::get<ArrayValue>(value).values())
        result += item;
    return result;
}

DataSeries makeSeries(int samples, int elements)
{
    QVector<double> times;
    QVector<Value> values;
    for (int sample = 0; sample < samples; ++sample) {
        times.push_back(sample);
        if (elements == 1) {
            values.push_back(sample + 1.0);
        } else {
            QVector<double> items(elements);
            for (int index = 0; index < elements; ++index)
                items[index] = sample + index + 1.0;
            values.push_back(ArrayValue {{"n"}, {static_cast<std::size_t>(elements)}, std::move(items)});
        }
    }
    const auto result = DataSeries::create(std::move(times), std::move(values));
    if (!result)
        std::abort();
    return *result;
}

double referenceQuery(const DataSeries &series, int scenario, int iteration)
{
    if (scenario == 0)
        return iteration % series.size() + 1.0;
    if (scenario == 1)
        return (iteration % 251) / 4.0 + 1.0;
    if (scenario == 2)
        return series.times().front();
    if (scenario == 3)
        return series.times().back();
    if (scenario == 4)
        return series.size();
    if (scenario == 5)
        return 1.0;
    if (scenario == 6)
        return series.size();
    if (scenario == 7 || scenario == 8)
        return (series.size() + 1) / 2.0;
    double mean = 0.0;
    double squaredDeviations = 0.0;
    int count = 0;
    for (const Value &value : series.values()) {
        const double item = std::get<double>(value);
        ++count;
        const double delta = item - mean;
        mean += delta / count;
        squaredDeviations += delta * (item - mean);
    }
    return std::sqrt(squaredDeviations / (count - 1));
}

Value executeQuery(const DataSeries &series, int scenario, int iteration)
{
    switch (scenario) {
    case 0:
        return dataAtTime(series, iteration % series.size());
    case 1:
        return dataBetweenTimes(series, (iteration % 251) / 4.0, DataInterpolationMode::Interpolate);
    case 2:
        return dataFirstTime(series);
    case 3:
        return dataLastTime(series);
    case 4:
        return static_cast<double>(dataTotalPoints(series));
    case 5:
        return dataMin(series, 0.0, series.times().back());
    case 6:
        return dataMax(series, 0.0, series.times().back());
    case 7:
        return dataMean(series, 0.0, series.times().back());
    case 8:
        return dataMedian(series, 0.0, series.times().back());
    case 9:
        return dataStdv(series, 0.0, series.times().back());
    default:
        std::abort();
    }
}

void profileQueries(int iterations, QTextStream &out)
{
    const DataSeries series = makeSeries(64, 1);
    const char *names[] = {"at_time", "between_times", "first_time", "last_time", "total_points",
        "minimum", "maximum", "mean", "median", "stdv"};
    for (int scenario = 0; scenario < 10; ++scenario) {
        double expectedChecksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration)
            expectedChecksum += referenceQuery(series, scenario, iteration);
        const quint64 allocationBase = allocationCount.load(std::memory_order_relaxed);
        const quint64 byteBase = allocationBytes.load(std::memory_order_relaxed);
        QElapsedTimer timer;
        timer.start();
        double actualChecksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration)
            actualChecksum += checksum(executeQuery(series, scenario, iteration));
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(actualChecksum - expectedChecksum) > 1e-9 * std::max(1.0, std::abs(expectedChecksum)))
            std::abort();
        out << names[scenario] << ',' << iterations << ",64,1,"
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(actualChecksum / iterations, 'g', 17) << ','
            << allocationCount.load(std::memory_order_relaxed) - allocationBase << ','
            << allocationBytes.load(std::memory_order_relaxed) - byteBase << '\n';
    }
}

void profileArrayQueries(int iterations, QTextStream &out)
{
    const DataSeries series = makeSeries(64, 16);
    const char *names[] = {"array_at_time", "array_between_times"};
    for (int scenario = 0; scenario < 2; ++scenario) {
        double expectedChecksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const double time = scenario == 0 ? iteration % series.size() : (iteration % 251) / 4.0;
            const DataInterpolationMode mode = scenario == 0 ? DataInterpolationMode::Raw
                : DataInterpolationMode::Interpolate;
            expectedChecksum += checksum(referenceSample(series, mode, time));
        }
        const quint64 allocationBase = allocationCount.load(std::memory_order_relaxed);
        const quint64 byteBase = allocationBytes.load(std::memory_order_relaxed);
        QElapsedTimer timer;
        timer.start();
        double actualChecksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const Value value = scenario == 0 ? dataAtTime(series, iteration % series.size())
                : dataBetweenTimes(series, (iteration % 251) / 4.0, DataInterpolationMode::Interpolate);
            actualChecksum += checksum(value);
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(actualChecksum - expectedChecksum) > 1e-9 * std::max(1.0, std::abs(expectedChecksum)))
            std::abort();
        out << names[scenario] << ',' << iterations << ",64,16,"
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(actualChecksum / iterations, 'g', 17) << ','
            << allocationCount.load(std::memory_order_relaxed) - allocationBase << ','
            << allocationBytes.load(std::memory_order_relaxed) - byteBase << '\n';
    }
}

void profileBoundQueries(int iterations, QTextStream &out)
{
    const char *names[] = {"bound_sample_run", "bound_between_run"};
    const char *equations[] = {"samples", "GET_DATA_BETWEEN_TIMES(samples, TIME, 0)"};
    for (int scenario = 0; scenario < 2; ++scenario) {
        Document document;
        const EntityId samples = document.createVariable(ElementKind::Data);
        document.rename(samples, "samples");
        document.setRawSeries(samples, makeSeries(64, 1));
        const EntityId result = document.createVariable(ElementKind::Variable);
        document.rename(result, "result");
        document.setEquation(result, equations[scenario]);
        document.setSimulationSettings({0.0, 63.0, 1.0, 1.0});
        const SimulationCompileResult compiled = compileSimulation(document);
        if (!compiled.plan)
            std::abort();
        const quint64 allocationBase = allocationCount.load(std::memory_order_relaxed);
        const quint64 byteBase = allocationBytes.load(std::memory_order_relaxed);
        QElapsedTimer timer;
        timer.start();
        double actualChecksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const SimulationRun run = SimulationRunner(*compiled.plan).run();
            if (run.status() != SimulationRunStatus::Completed || run.series("result").size() != 64)
                std::abort();
            actualChecksum += run.series("result").back();
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(actualChecksum / iterations - 64.0) > 1e-9)
            std::abort();
        out << names[scenario] << ',' << iterations << ",64,1,"
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(actualChecksum / iterations, 'g', 17) << ','
            << allocationCount.load(std::memory_order_relaxed) - allocationBase << ','
            << allocationBytes.load(std::memory_order_relaxed) - byteBase << '\n';
    }
}

void profileDerived(int iterations, QTextStream &out)
{
    Document document;
    const EntityId a = document.createVariable(ElementKind::Data);
    document.rename(a, "a");
    document.setRawSeries(a, makeSeries(64, 1));
    const EntityId b = document.createVariable(ElementKind::Data);
    document.rename(b, "b");
    document.setRawSeries(b, makeSeries(64, 1));
    const EntityId intermediate = document.createVariable(ElementKind::Data);
    document.rename(intermediate, "intermediate");
    document.setEquation(intermediate, "a + b");
    const EntityId result = document.createVariable(ElementKind::Data);
    document.rename(result, "result");
    document.setEquation(result, "intermediate * 2");
    const EntityId shifted = document.createVariable(ElementKind::Data);
    document.rename(shifted, "shifted");
    document.setEquation(shifted, "TIME_SHIFT(result, 1)");
    const EntityId cumulative = document.createVariable(ElementKind::Data);
    document.rename(cumulative, "cumulative");
    document.setEquation(cumulative, "CUMULATE(result)");
    const EntityId filled = document.createVariable(ElementKind::Data);
    document.rename(filled, "filled");
    document.setEquation(filled, "X_IF_MISSING(a + b, 0)");
    const DataCompilationResult initial = compileDataSeries(document);
    if (!initial.issues.isEmpty() || initial.series.value(cumulative).isEmpty())
        std::abort();
    const double expected = checksum(initial.series.value(cumulative).values().back());
    const quint64 allocationBase = allocationCount.load(std::memory_order_relaxed);
    const quint64 byteBase = allocationBytes.load(std::memory_order_relaxed);
    QElapsedTimer timer;
    timer.start();
    double actual = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        const DataCompilationResult compiled = compileDataSeries(document);
        if (!compiled.issues.isEmpty() || compiled.series.value(cumulative).isEmpty())
            std::abort();
        actual += checksum(compiled.series.value(cumulative).values().back());
    }
    const qint64 elapsedNs = timer.nsecsElapsed();
    if (std::abs(actual / iterations - expected) > 1e-9 * std::max(1.0, std::abs(expected)))
        std::abort();
    out << "derived_compile," << iterations << ",64,1,"
        << QString::number(elapsedNs / 1e6, 'f', 6) << ','
        << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
        << QString::number(actual / iterations, 'g', 17) << ','
        << allocationCount.load(std::memory_order_relaxed) - allocationBase << ','
        << allocationBytes.load(std::memory_order_relaxed) - byteBase << '\n';
}

} // namespace

void *operator new(std::size_t size)
{
    recordAllocation(size);
    void *result = std::malloc(size);
    if (!result)
        throw std::bad_alloc();
    return result;
}

void *operator new[](std::size_t size)
{
    recordAllocation(size);
    void *result = std::malloc(size);
    if (!result)
        throw std::bad_alloc();
    return result;
}

void operator delete(void *pointer) noexcept
{
    std::free(pointer);
}

void operator delete[](void *pointer) noexcept
{
    std::free(pointer);
}

void operator delete(void *pointer, std::size_t) noexcept
{
    std::free(pointer);
}

void operator delete[](void *pointer, std::size_t) noexcept
{
    std::free(pointer);
}

int main(int argc, char **argv)
{
    const int iterations = argc > 1 ? std::atoi(argv[1]) : 10000;
    if (iterations <= 0)
        return 2;
    QTextStream out(stdout);
    out << "scenario,iterations,samples,elements,total_ms,ns_per_iteration,checksum,allocations,allocated_bytes\n";
    const DataInterpolationMode modes[] = {DataInterpolationMode::Interpolate, DataInterpolationMode::HoldBackward,
        DataInterpolationMode::LookForward, DataInterpolationMode::Raw};
    const char *names[] = {"interpolate", "hold_backward", "look_forward", "raw"};
    for (int scenario = 0; scenario < 5; ++scenario) {
        const int elements = scenario == 4 ? 16 : 1;
        const DataSeries series = makeSeries(64, elements);
        const DataInterpolationMode mode = scenario == 4 ? DataInterpolationMode::Interpolate : modes[scenario];
        const char *name = scenario == 4 ? "array_interpolate" : names[scenario];
        sampleData(series, mode, 0.25);
        const quint64 allocationBase = allocationCount.load(std::memory_order_relaxed);
        const quint64 byteBase = allocationBytes.load(std::memory_order_relaxed);
        QElapsedTimer timer;
        timer.start();
        double actualChecksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const double time = (iteration % 256) / 4.0;
            const Value value = sampleData(series, mode, time);
            actualChecksum += checksum(value);
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        double expectedChecksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const double time = (iteration % 256) / 4.0;
            expectedChecksum += checksum(referenceSample(series, mode, time));
        }
        if (std::abs(actualChecksum - expectedChecksum) > 1e-6 * std::max(1.0, std::abs(expectedChecksum)))
            return 3;
        out << name << ',' << iterations << ",64," << elements << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(actualChecksum / iterations, 'g', 17) << ','
            << allocationCount.load(std::memory_order_relaxed) - allocationBase << ','
            << allocationBytes.load(std::memory_order_relaxed) - byteBase << '\n';
    }
    profileQueries(iterations, out);
    profileArrayQueries(iterations, out);
    profileBoundQueries(iterations, out);
    profileDerived(iterations, out);
    return 0;
}
