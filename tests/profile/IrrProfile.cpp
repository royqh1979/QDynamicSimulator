#include <core/simulation/Simulation.h>

#include "IrrProfile.h"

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

EntityId addVariable(Document &document, const QString &name, const QString &equation)
{
    const EntityId id = document.createVariable(ElementKind::Variable);
    document.rename(id, name);
    document.setEquation(id, equation);
    return id;
}

Document makeDocument(IntegrationMethod method, int steps, int elements)
{
    Document document;
    if (elements > 1)
        document.defineDimension("N", elements);
    const EntityId stream = addVariable(document, "stream", "IF TIME < 12 THEN 10 ELSE 0");
    const EntityId initial = addVariable(document, "initial_amount", "-100");
    const EntityId irr = addVariable(document, "irr", "INTERNAL_RATE_OF_RETURN(stream,12,initial_amount,0)");
    if (elements > 1) {
        document.setDimensions(stream, {"N"});
        document.setDimensions(initial, {"N"});
        document.setDimensions(irr, {"N"});
    }
    document.setSimulationSettings({0.0, static_cast<double>(steps), 1.0, 1.0, method});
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
    qds_irr_profile::reset();
    const quint64 allocationBase = allocationCount.load(std::memory_order_relaxed);
    const quint64 byteBase = allocationBytes.load(std::memory_order_relaxed);
    timer.restart();
    double checksum = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        if (run.status() != SimulationRunStatus::Completed || !run.issues().isEmpty())
            std::abort();
        if (run.arraySeries("irr").isEmpty()) {
            checksum += run.series("irr").back();
        } else {
            for (const double value : run.arraySeries("irr").back().values())
                checksum += value;
        }
    }
    const qint64 runNs = timer.nsecsElapsed();
    if (std::abs(checksum / iterations - expected) > 1e-8)
        std::abort();
    out << name << ',' << iterations << ',' << document.simulationSettings().stopTime() << ','
        << QString::number(compileNs / 1e6, 'f', 6) << ',' << QString::number(runNs / 1e6, 'f', 6) << ','
        << QString::number(runNs / double(iterations) / 1000.0, 'f', 6) << ','
        << qds_irr_profile::evaluations << ',' << qds_irr_profile::solves << ',' << qds_irr_profile::npvEvaluations << ','
        << qds_irr_profile::inputSamples << ',' << qds_irr_profile::rollovers << ',' << qds_irr_profile::naResults << ','
        << allocationCount.load(std::memory_order_relaxed) - allocationBase << ','
        << allocationBytes.load(std::memory_order_relaxed) - byteBase << ','
        << QString::number(checksum / iterations, 'g', 17) << '\n';
}

} // namespace

void *operator new(std::size_t size)
{
    allocationCount.fetch_add(1, std::memory_order_relaxed);
    allocationBytes.fetch_add(static_cast<quint64>(size), std::memory_order_relaxed);
    void *result = std::malloc(size);
    if (!result)
        throw std::bad_alloc();
    return result;
}

void *operator new[](std::size_t size)
{
    allocationCount.fetch_add(1, std::memory_order_relaxed);
    allocationBytes.fetch_add(static_cast<quint64>(size), std::memory_order_relaxed);
    void *result = std::malloc(size);
    if (!result)
        throw std::bad_alloc();
    return result;
}

void operator delete(void *pointer) noexcept { std::free(pointer); }
void operator delete[](void *pointer) noexcept { std::free(pointer); }
void operator delete(void *pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void *pointer, std::size_t) noexcept { std::free(pointer); }

int main(int argc, char **argv)
{
    const int iterations = argc > 1 ? QString(argv[1]).toInt() : 20;
    const int steps = argc > 2 ? QString(argv[2]).toInt() : 200;
    if (iterations <= 0 || steps <= 0)
        return 2;
    QTextStream out(stdout);
    out << "scenario,iterations,steps,compile_ms,run_ms,us_per_run,evaluations,solves,npv_evaluations,"
        "input_samples,rollovers,na_results,allocations,allocated_bytes,checksum\n";
    profile(QStringLiteral("scalar_euler"), makeDocument(IntegrationMethod::Euler, steps, 1), 0.2, iterations, out);
    profile(QStringLiteral("scalar_rk4"), makeDocument(IntegrationMethod::RungeKutta4, steps, 1), 0.2, iterations, out);
    profile(QStringLiteral("array_16"), makeDocument(IntegrationMethod::Euler, steps, 16), 3.2, iterations, out);
    return 0;
}
