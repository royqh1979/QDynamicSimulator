#include <core/Document.h>
#include <core/simulation/Simulation.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>

using namespace qds::core;

namespace {

std::atomic<std::size_t> allocationCount {0};
std::atomic<std::size_t> allocationBytes {0};

struct Scenario {
    QString name;
    bool outputMacro = false;
    bool delayP = false;
    bool localMacro = false;
    IntegrationMethod method = IntegrationMethod::Euler;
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

void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept { std::free(memory); }

namespace {

Document scenarioDocument(const Scenario &scenario, int steps)
{
    Document document;
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setEquation(input, "1 + TIME");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    if (scenario.delayP) {
        document.setEquation(output, "delayp(input, 3:pipeline)");
        const EntityId pipeline = document.createVariable(ElementKind::Variable);
        document.rename(pipeline, "pipeline");
    } else {
        MacroDefinitionData macro;
        macro.displayName = scenario.outputMacro ? "ScaleOutputs" : "Scale";
        macro.parameters = {{"x", {}}};
        macro.equations = {{macro.displayName, scenario.localMacro ? "shared * 2" : "x * 2"}};
        if (scenario.localMacro)
            macro.equations.push_back({"shared", "x + 1"});
        if (scenario.outputMacro) {
            macro.equations.push_back({"extra", "x"});
            macro.outputs = {{"extra"}};
        }
        document.defineMacro(macro);
        document.setEquation(output, scenario.outputMacro ? "ScaleOutputs(input:extra)" : "Scale(input)");
        if (scenario.outputMacro) {
            const EntityId extra = document.createVariable(ElementKind::Variable);
            document.rename(extra, "extra");
        }
    }
    document.setSimulationSettings({0.0, steps * 0.01, 0.01, 0.01, scenario.method});
    return document;
}

double checksum(const SimulationRun &run, const Scenario &scenario)
{
    double result = run.series("output").back();
    if (scenario.delayP)
        result += run.series("pipeline").back();
    else if (scenario.outputMacro)
        result += run.series("extra").back();
    return result;
}

} // namespace

int main(int argc, char **argv)
{
    const int runs = argc > 1 ? QString(argv[1]).toInt() : 1000;
    const int steps = argc > 2 ? QString(argv[2]).toInt() : 1000;
    if (runs <= 0 || steps <= 0)
        return 2;
    const QString filter = argc > 3 ? QString(argv[3]) : QString();

    const QVector<Scenario> scenarios {
        {"macro_without_outputs", false, false, false, IntegrationMethod::Euler},
        {"macro_with_output", true, false, false, IntegrationMethod::Euler},
        {"delayp", false, true, false, IntegrationMethod::Euler},
        {"macro_without_outputs_rk4", false, false, false, IntegrationMethod::RungeKutta4},
        {"macro_with_output_rk4", true, false, false, IntegrationMethod::RungeKutta4},
        {"delayp_rk4", false, true, false, IntegrationMethod::RungeKutta4},
        {"macro_with_local", false, false, true, IntegrationMethod::Euler},
        {"macro_with_local_output", true, false, true, IntegrationMethod::Euler},
        {"macro_with_local_rk4", false, false, true, IntegrationMethod::RungeKutta4},
        {"macro_with_local_output_rk4", true, false, true, IntegrationMethod::RungeKutta4}
    };
    QTextStream out(stdout);
    out << "scenario,phase,runs,steps,total_ms,ns_per_run,ns_per_step,checksum,allocations,allocated_bytes\n";
    for (const Scenario &scenario : scenarios) {
        if (!filter.isEmpty() && scenario.name != filter)
            continue;
        const Document document = scenarioDocument(scenario, steps);
        allocationCount.store(0);
        allocationBytes.store(0);
        QElapsedTimer timer;
        timer.start();
        SimulationCompileResult compiled;
        for (int index = 0; index < runs; ++index)
            compiled = compileSimulation(document);
        const qint64 compileNs = timer.nsecsElapsed();
        if (!compiled.plan)
            return 3;
        out << scenario.name << ",compile," << runs << ',' << steps << ','
            << QString::number(compileNs / 1e6, 'f', 6) << ','
            << QString::number(compileNs / double(runs), 'f', 3) << ",0,0," << allocationCount.load() << ','
            << allocationBytes.load() << '\n';

        allocationCount.store(0);
        allocationBytes.store(0);
#ifdef QDS_PROFILE_MACRO_TIMING
        resetMacroProfileTimes();
#endif
        timer.restart();
        double result = 0.0;
        for (int index = 0; index < runs; ++index) {
            const SimulationRun run = SimulationRunner(document, *compiled.plan).run();
            if (run.status() != SimulationRunStatus::Completed)
                return 4;
            result += checksum(run, scenario);
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (!std::isfinite(result))
            return 5;
        out << scenario.name << ",run," << runs << ',' << steps << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(runs), 'f', 3) << ','
            << QString::number(elapsedNs / double(runs * steps), 'f', 3) << ','
            << QString::number(result / runs, 'g', 17) << ',' << allocationCount.load() << ','
            << allocationBytes.load() << '\n';
#ifdef QDS_PROFILE_MACRO_TIMING
        const QVector<QString> phases {"invoke", "arguments", "setup", "main", "outputs", "assignment"};
        const QVector<quint64> times = macroProfileTimes();
        for (int index = 0; index < phases.size(); ++index)
            out << "macro_timing," << phases[index] << ',' << times[index] << ','
                << QString::number(times[index] / double(runs * steps), 'f', 6) << '\n';
#endif
    }
    return 0;
}
