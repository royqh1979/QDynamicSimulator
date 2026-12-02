#include <core/Document.h>
#include <core/simulation/Simulation.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <new>
#include <utility>

using namespace qds::core;

namespace {

std::atomic<std::size_t> allocationCount {0};
std::atomic<std::size_t> allocationBytes {0};

struct Scenario {
    QString name;
    QString input;
    QString equation;
    IntegrationMethod method = IntegrationMethod::Euler;
    bool array = false;
    bool stateMacro = false;
    double expected = std::numeric_limits<double>::quiet_NaN();
};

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

void operator delete(void *memory) noexcept
{
    std::free(memory);
}

void operator delete[](void *memory) noexcept
{
    std::free(memory);
}

void operator delete(void *memory, std::size_t) noexcept
{
    std::free(memory);
}

void operator delete[](void *memory, std::size_t) noexcept
{
    std::free(memory);
}

namespace {

Document integratedDocument(const Scenario &scenario, int steps, int arraySize, int &elements)
{
    Document document;
    elements = scenario.array ? arraySize : 1;
    if (scenario.array)
        document.defineDimension("N", elements);
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    if (scenario.array) {
        document.setDimensions(input, {"N"});
        document.setDimensions(output, {"N"});
    }
    document.setEquation(input, scenario.input);
    if (scenario.stateMacro) {
        MacroDefinitionData smooth;
        smooth.displayName = "VSMOOTH";
        smooth.parameters = {{"input", {}}, {"time", {}}};
        smooth.equations = {{"VSMOOTH", "INTEG((input - VSMOOTH) / time, input)"}};
        document.defineMacro(std::move(smooth));
    }
    document.setEquation(output, scenario.equation);
    const double dt = 0.01;
    const double stop = steps * dt;
    document.setSimulationSettings({0.0, stop, dt, stop, scenario.method});
    return document;
}

double npvExpected(int steps, double dt, bool endOfPeriod, double offset = 0.0)
{
    const double rate = 0.1;
    double accum = 0.0;
    double factor = endOfPeriod ? 1.0 / (1.0 + rate * dt) : 1.0;
    for (int index = 0; index < steps; ++index) {
        const double stream = index * dt + offset;
        accum += stream * factor * dt;
        factor /= 1.0 + rate * dt;
    }
    return accum + (steps * dt + offset) * factor * dt;
}

double npvExpectedArray(int steps, double dt, int arraySize, bool endOfPeriod)
{
    double result = 0.0;
    for (int index = 0; index < arraySize; ++index)
        result += npvExpected(steps, dt, endOfPeriod, index + 1.0);
    return result;
}

double finalChecksum(const SimulationRun &run, bool array, double expected)
{
    double result = 0.0;
    if (!array) {
        result = run.series("output").back();
    } else {
        for (const double value : run.arraySeries("output").back().values())
            result += value;
    }
    if (!std::isnan(expected)) {
        const double target = expected;
        if (std::abs(result - target) > 1e-6 * std::max(1.0, std::abs(target)))
            return std::numeric_limits<double>::quiet_NaN();
    }
    return result;
}

void printMeasurement(QTextStream &out, const Scenario &scenario, const QString &phase, int runs, int steps,
    int elements, qint64 elapsedNs, double checksum, std::size_t allocations, std::size_t bytes)
{
    const double totalMs = elapsedNs / 1e6;
    const double perRun = elapsedNs / double(runs);
    const double perElementStep = steps > 0 ? elapsedNs / double(runs * steps * elements) : 0.0;
    out << scenario.name << ',' << phase << ',' << runs << ',' << steps << ',' << elements << ',' << elements << ','
        << QString::number(totalMs, 'f', 6) << ',' << QString::number(perRun, 'f', 3) << ','
        << QString::number(perElementStep, 'f', 3) << ',' << QString::number(checksum, 'g', 17) << ','
        << allocations << ',' << bytes << '\n';
}

} // namespace

int main(int argc, char **argv)
{
    const int runs = argc > 1 ? QString(argv[1]).toInt() : 100;
    const int steps = argc > 2 ? QString(argv[2]).toInt() : 1000;
    const int arraySize = argc > 3 ? QString(argv[3]).toInt() : 16;
    const QString scenarioFilter = argc > 4 ? QString::fromLocal8Bit(argv[4]) : QString();
    if (runs <= 0 || steps <= 0 || arraySize <= 0)
        return 2;

    QTextStream out(stdout);
    out << "scenario,phase,runs,steps,elements,state_levels,total_ms,ns_per_run,ns_per_element_step,checksum,allocations,allocated_bytes\n";
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        for (const bool array : {false, true}) {
            const QString suffix = method == IntegrationMethod::Euler ? QStringLiteral("_euler") : QStringLiteral("_rk4");
            const QVector<Scenario> scenarios {
                {"integral" + suffix, array ? "N + TIME" : "TIME", "INTEG(input, 1)", method, array},
                {"forecast" + suffix, array ? "10 + N + TIME" : "10 + TIME", "FORECAST(input, 2, 3)", method, array},
                {"trend" + suffix, array ? "10 + N + SIN(TIME)" : "10 + SIN(TIME)",
                    "TREND(input, 2, 0.1)", method, array},
                {"npv" + suffix, array ? "N + TIME" : "TIME", "NPV(input, 0.1, 0, 1)", method, array, false,
                    array ? npvExpectedArray(steps, 0.01, arraySize, false) : npvExpected(steps, 0.01, false)},
                {"npve" + suffix, array ? "N + TIME" : "TIME", "NPVE(input, 0.1, 0, 1)", method, array, false,
                    array ? npvExpectedArray(steps, 0.01, arraySize, true) : npvExpected(steps, 0.01, true)},
                {"smooth_direct" + suffix, array ? "N + TIME" : "TIME",
                    "INTEG((input - output) / 2, input)", method, array},
                {"smooth_macro" + suffix, array ? "N + TIME" : "TIME",
                    "VSMOOTH(input, 2)", method, array, true}
            };
            for (const Scenario &scenario : scenarios) {
                if (!scenarioFilter.isEmpty() && !scenario.name.contains(scenarioFilter))
                    continue;
                int elements = 1;
                const Document document = integratedDocument(scenario, steps, arraySize, elements);
                const std::size_t allocationBase = allocationCount.load();
                const std::size_t byteBase = allocationBytes.load();
                QElapsedTimer timer;
                timer.start();
                SimulationCompileResult compiled;
                for (int index = 0; index < runs; ++index)
                    compiled = compileSimulation(document);
                const qint64 compileNs = timer.nsecsElapsed();
                if (!compiled.plan)
                    return 3;
                printMeasurement(out, scenario, QStringLiteral("compile"), runs, 0, elements, compileNs, 0.0,
                    allocationCount.load() - allocationBase, allocationBytes.load() - byteBase);

#ifdef QDS_PROFILE_SIMULATION_TIMING
                resetSimulationProfileTimes();
#endif
                const std::size_t runAllocationBase = allocationCount.load();
                const std::size_t runByteBase = allocationBytes.load();
                timer.restart();
                double checksum = 0.0;
                for (int index = 0; index < runs; ++index) {
                    const SimulationRun run = SimulationRunner(*compiled.plan).run();
                    if (run.status() != SimulationRunStatus::Completed) {
                        for (const ModelIssue &issue : run.issues())
                            QTextStream(stderr) << scenario.name << ':' << issue.code << ':' << issue.message << '\n';
                        return 4;
                    }
                    checksum += finalChecksum(run, array, scenario.expected);
                }
                const qint64 runNs = timer.nsecsElapsed();
                if (std::isnan(checksum))
                    return 5;
                printMeasurement(out, scenario, QStringLiteral("run"), runs, steps, elements, runNs,
                    checksum / runs, allocationCount.load() - runAllocationBase, allocationBytes.load() - runByteBase);
#ifdef QDS_PROFILE_SIMULATION_TIMING
                const QVector<QString> phases {"run", "setup", "initialization", "evaluation", "rates", "history", "advance"};
                const QVector<quint64> times = simulationProfileTimes();
                for (int index = 0; index < phases.size(); ++index)
                    out << scenario.name << ",timing_" << phases[index] << ',' << times[index] << '\n';
#endif
            }
        }
    }
    return 0;
}
