#include <core/Document.h>
#include <core/simulation/Simulation.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <atomic>
#include <cstdlib>
#include <new>

using namespace qds::core;

namespace {

std::atomic<std::size_t> allocationCount {0};
std::atomic<std::size_t> allocationBytes {0};

Document shiftDocument(bool outerArray, IntegrationMethod method, int steps, int outerSize, bool subscript)
{
    Document document;
    document.defineDimension("A", 8);
    if (outerArray)
        document.defineDimension("G", outerSize);
    const EntityId stock = document.createVariable(ElementKind::Stock);
    document.rename(stock, "population");
    document.setDimensions(stock, outerArray ? QVector<QString> {"G", "A"} : QVector<QString> {"A"});
    document.setInitialEquation(stock, "10");
    const EntityId removed = document.createVariable(ElementKind::Variable);
    document.rename(removed, "removed");
    document.setEquation(removed, subscript
        ? "SHIFT_IF_TRUE(population[G, 1], 1, 8, 0, 1)" : "SHIFT_IF_TRUE(population, 1, 8, 0, 1)");
    if (outerArray)
        document.setDimensions(removed, {"G"});
    document.setSimulationSettings({0.0, steps * 0.01, 0.01, steps * 0.01, method});
    return document;
}

bool runScenario(const QString &name, bool outerArray, IntegrationMethod method, int runs, int steps, int outerSize,
    bool subscript = false)
{
    Document document = shiftDocument(outerArray, method, steps, outerSize, subscript);
    QElapsedTimer timer;
    timer.start();
    const SimulationCompileResult compiled = compileSimulation(document);
    const qint64 compileNs = timer.nsecsElapsed();
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            QTextStream(stderr) << issue.code << ':' << issue.message << '\n';
        return false;
    }
    allocationCount.store(0);
    allocationBytes.store(0);
    timer.restart();
    double checksum = 0.0;
    for (int index = 0; index < runs; ++index) {
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        if (run.status() != SimulationRunStatus::Completed || run.times().size() != 2) {
            QTextStream(stderr) << "SHIFT IF TRUE run failed: " << name << '\n';
            return false;
        }
        const auto population = run.arraySeries("population").back().values();
        for (const double value : population)
            checksum += value;
        if (outerArray) {
            for (const double value : run.arraySeries("removed").back().values())
                checksum += value;
        } else {
            checksum += run.series("removed").back();
        }
    }
    const qint64 runNs = timer.nsecsElapsed();
    const std::size_t batches = static_cast<std::size_t>(steps) * (outerArray ? outerSize : 1);
    QTextStream(stdout) << name << ",compile_ms=" << compileNs / 1e6 << ",run_ms=" << runNs / 1e6
                        << ",ns_per_step=" << runNs / double(runs * steps)
                        << ",ns_per_batch=" << runNs / double(runs * batches)
                        << ",shifted_batches=" << batches << ",checksum=" << checksum / runs
                        << ",allocations=" << allocationCount.load()
                        << ",allocated_bytes=" << allocationBytes.load() << '\n';
    return true;
}

} // namespace

void *operator new(std::size_t size)
{
    if (void *memory = std::malloc(size)) {
        allocationCount.fetch_add(1, std::memory_order_relaxed);
        allocationBytes.fetch_add(size, std::memory_order_relaxed);
        return memory;
    }
    throw std::bad_alloc();
}

void *operator new[](std::size_t size)
{
    if (void *memory = std::malloc(size)) {
        allocationCount.fetch_add(1, std::memory_order_relaxed);
        allocationBytes.fetch_add(size, std::memory_order_relaxed);
        return memory;
    }
    throw std::bad_alloc();
}

void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept { std::free(memory); }

int main(int argc, char **argv)
{
    const int runs = argc > 1 ? QString(argv[1]).toInt() : 100;
    const int steps = argc > 2 ? QString(argv[2]).toInt() : 1000;
    const int outerSize = argc > 3 ? QString(argv[3]).toInt() : 16;
    if (runs <= 0 || steps <= 0 || outerSize <= 0)
        return 2;
    if (!runScenario(QStringLiteral("array_shift_euler"), false, IntegrationMethod::Euler, runs, steps, outerSize)
        || !runScenario(QStringLiteral("array_shift_rk4"), false, IntegrationMethod::RungeKutta4, runs, steps, outerSize)
        || !runScenario(QStringLiteral("array_shift_outer"), true, IntegrationMethod::RungeKutta4, runs, steps, outerSize)
        || !runScenario(QStringLiteral("array_shift_subscript"), true, IntegrationMethod::RungeKutta4, runs, steps, outerSize, true))
        return 3;
    return 0;
}
