#include <core/Document.h>
#include <core/simulation/Simulation.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>
#ifdef QDS_PROFILE_SIMULATION_TIMING
#include <x86intrin.h>
#endif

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
    bool directFormulas = false;
    int additionalOutputs = 0;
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
        if (scenario.directFormulas) {
            document.setEquation(output, "input * 2");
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
                for (int index = 0; index < scenario.additionalOutputs; ++index) {
                    const QString name = QString("extra%1").arg(index + 2);
                    macro.equations.push_back({name, "x"});
                    macro.outputs.push_back({name});
                }
            }
            document.defineMacro(macro);
            QString equation = scenario.outputMacro ? "ScaleOutputs(input:extra" : "Scale(input)";
            if (scenario.outputMacro) {
                for (int index = 0; index < scenario.additionalOutputs; ++index)
                    equation += QString(",extra%1").arg(index + 2);
                equation += ')';
            }
            document.setEquation(output, equation);
        }
        if (scenario.outputMacro) {
            const EntityId extra = document.createVariable(ElementKind::Variable);
            document.rename(extra, "extra");
            if (scenario.directFormulas)
                document.setEquation(extra, "input");
            for (int index = 0; index < scenario.additionalOutputs; ++index) {
                const EntityId additional = document.createVariable(ElementKind::Variable);
                document.rename(additional, QString("extra%1").arg(index + 2));
                if (scenario.directFormulas)
                    document.setEquation(additional, "input");
            }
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
    else if (scenario.outputMacro) {
        result += run.series("extra").back();
        for (int index = 0; index < scenario.additionalOutputs; ++index)
            result += run.series(QString("extra%1").arg(index + 2)).back();
    }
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
        {"without_invoke_single", false, false, false, IntegrationMethod::Euler, true},
        {"macro_with_output", true, false, false, IntegrationMethod::Euler},
        {"without_invoke", true, false, false, IntegrationMethod::Euler, true},
        {"macro_with_two_outputs", true, false, false, IntegrationMethod::Euler, false, 1},
        {"without_invoke_two_outputs", true, false, false, IntegrationMethod::Euler, true, 1},
        {"macro_with_three_outputs", true, false, false, IntegrationMethod::Euler, false, 2},
        {"without_invoke_three_outputs", true, false, false, IntegrationMethod::Euler, true, 2},
        {"macro_with_four_outputs", true, false, false, IntegrationMethod::Euler, false, 3},
        {"without_invoke_four_outputs", true, false, false, IntegrationMethod::Euler, true, 3},
        {"macro_with_five_outputs", true, false, false, IntegrationMethod::Euler, false, 4},
        {"without_invoke_five_outputs", true, false, false, IntegrationMethod::Euler, true, 4},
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
#ifdef QDS_PROFILE_SIMULATION_TIMING
        resetSimulationProfileTimes();
        quint64 checksumCycles = 0;
#endif
        timer.restart();
        double result = 0.0;
        for (int index = 0; index < runs; ++index) {
            const SimulationRun run = SimulationRunner(document, *compiled.plan).run();
            if (run.status() != SimulationRunStatus::Completed)
                return 4;
#ifdef QDS_PROFILE_SIMULATION_TIMING
            const quint64 checksumStart = __rdtsc();
#endif
            result += checksum(run, scenario);
#ifdef QDS_PROFILE_SIMULATION_TIMING
            checksumCycles += __rdtsc() - checksumStart;
#endif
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
#ifdef QDS_PROFILE_SIMULATION_TIMING
        const QVector<QString> simulationPhases {"run", "setup", "initialization", "evaluation", "rates", "history", "advance"};
        const QVector<quint64> simulationTimes = simulationProfileTimes();
        for (int index = 0; index < simulationPhases.size(); ++index)
            out << "simulation_timing," << simulationPhases[index] << ',' << simulationTimes[index] << ','
                << QString::number(simulationTimes[index] / double(runs * steps), 'f', 6) << '\n';
        out << "simulation_timing,checksum," << checksumCycles << ','
            << QString::number(checksumCycles / double(runs * steps), 'f', 6) << '\n';
#endif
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
