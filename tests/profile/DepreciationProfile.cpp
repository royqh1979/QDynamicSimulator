#include <core/simulation/Simulation.h>

#include "DepreciationProfile.h"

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

EntityId addVariable(Document &document, const QString &name, const QString &equation)
{
    const EntityId id = document.createVariable(ElementKind::Variable);
    document.rename(id, name);
    document.setEquation(id, equation);
    return id;
}

Document makeStraightline(IntegrationMethod method, int steps, int elements)
{
    Document document;
    if (elements > 1)
        document.defineDimension("N", elements);
    const EntityId stream = addVariable(document, "stream", "1");
    if (elements > 1)
        document.setDimensions(stream, {"N"});
    const EntityId output = addVariable(document, "depr", "DEPRECIATE_STRAIGHTLINE(stream,60,12,1)");
    if (elements > 1)
        document.setDimensions(output, {"N"});
    document.setSimulationSettings({0.0, static_cast<double>(steps), 1.0, 1.0, method});
    return document;
}

Document makeSchedule(int steps)
{
    Document document;
    document.defineDimension("Syear", {"y1", "y2", "y3", "y4", "y5"});
    addVariable(document, "stream", "1");
    const EntityId schedule = addVariable(document, "schedule", "40,15,15,15,15");
    document.setDimensions(schedule, {"Syear"});
    const EntityId initial = addVariable(document, "initial_assets", "7.2,5.4,3.6,1.8,0");
    document.setDimensions(initial, {"Syear"});
    addVariable(document, "depr", "DEPRECIATE_BY_SCHEDULE(stream,schedule[1],initial_assets[1],60,0)");
    document.setSimulationSettings({0.0, static_cast<double>(steps), 1.0, 1.0});
    return document;
}

void profile(const QString &name, Document document, double expected, int iterations, QTextStream &out)
{
    QElapsedTimer timer;
    timer.start();
    for (int iteration = 0; iteration < iterations; ++iteration) {
        if (!compileSimulation(document).plan)
            std::abort();
    }
    const qint64 compileNs = timer.nsecsElapsed();
    const SimulationCompileResult compiled = compileSimulation(document);
    if (!compiled.plan)
        std::abort();
    qds_depreciation_profile::reset();
    const quint64 allocationBase = allocationCount.load(std::memory_order_relaxed);
    const quint64 byteBase = allocationBytes.load(std::memory_order_relaxed);
    timer.restart();
    double checksum = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        if (run.status() != SimulationRunStatus::Completed || !run.issues().isEmpty())
            std::abort();
        if (run.arraySeries("depr").isEmpty()) {
            checksum += run.series("depr").back();
        } else {
            for (const double value : run.arraySeries("depr").back().values())
                checksum += value;
        }
    }
    const qint64 runNs = timer.nsecsElapsed();
    if (std::abs(checksum / iterations - expected) > 1e-9 * std::max(1.0, std::abs(expected)))
        std::abort();
    out << name << ',' << iterations << ',' << document.simulationSettings().stopTime() << ','
        << QString::number(compileNs / 1e6, 'f', 6) << ','
        << QString::number(runNs / 1e6, 'f', 6) << ','
        << QString::number(runNs / double(iterations) / 1000.0, 'f', 6) << ','
        << qds_depreciation_profile::evaluations << ',' << qds_depreciation_profile::inputSamples << ','
        << qds_depreciation_profile::rollovers << ',' << qds_depreciation_profile::initializations << ','
        << allocationCount.load(std::memory_order_relaxed) - allocationBase << ','
        << allocationBytes.load(std::memory_order_relaxed) - byteBase << ','
        << QString::number(checksum / iterations, 'g', 17) << '\n';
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
    const int iterations = argc > 1 ? QString(argv[1]).toInt() : 100;
    const int steps = argc > 2 ? QString(argv[2]).toInt() : 1000;
    if (iterations <= 0 || steps <= 0)
        return 2;
    QTextStream out(stdout);
    out << "scenario,iterations,steps,compile_ms,run_ms,us_per_run,evaluations,input_samples,rollovers,"
        "initializations,allocations,allocated_bytes,checksum\n";
    profile(QStringLiteral("straight_scalar_euler"), makeStraightline(IntegrationMethod::Euler, steps, 1),
        1.0, iterations, out);
    profile(QStringLiteral("straight_scalar_rk4"), makeStraightline(IntegrationMethod::RungeKutta4, steps, 1),
        1.0, iterations, out);
    profile(QStringLiteral("schedule_scalar"), makeSchedule(steps), 1.0, iterations, out);
    profile(QStringLiteral("straight_array_16"), makeStraightline(IntegrationMethod::Euler, steps, 16),
        16.0, iterations, out);
    return 0;
}
