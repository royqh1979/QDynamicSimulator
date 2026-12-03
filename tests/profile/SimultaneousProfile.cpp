#include <core/simulation/Simulation.h>

#include "SimultaneousProfile.h"

#include <QElapsedTimer>
#include <QTextStream>

#include <cmath>
#include <cstdlib>

using namespace qds::core;

namespace {

EntityId addVariable(Document &document, const QString &name, const QString &equation)
{
    const EntityId id = document.createVariable(ElementKind::Variable);
    document.rename(id, name);
    document.setEquation(id, equation);
    return id;
}

Document makeDocument(bool indirect, IntegrationMethod method, int steps)
{
    Document document;
    if (indirect) {
        addVariable(document, "x", "SIMULTANEOUS(y + 1, 0)");
        addVariable(document, "y", "x * 0.5");
    } else {
        addVariable(document, "x", "SIMULTANEOUS(x / 2 + 1, 0)");
    }
    document.setSimulationSettings({0.0, static_cast<double>(steps), 1.0, 1.0, method});
    return document;
}

void profile(bool indirect, IntegrationMethod method, int iterations, int steps, QTextStream &out)
{
    Document document = makeDocument(indirect, method, steps);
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
    qds_simultaneous_profile::reset();
    timer.restart();
    double checksum = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        if (run.status() != SimulationRunStatus::Completed || !run.issues().isEmpty())
            std::abort();
        checksum += run.series("x").back();
        if (indirect)
            checksum += run.series("y").back();
    }
    const qint64 runNs = timer.nsecsElapsed();
    const double expected = indirect ? 3.0 : 2.0;
    if (std::abs(checksum / iterations - expected) > 1e-8)
        std::abort();
    out << (indirect ? "indirect" : "direct") << '_' << (method == IntegrationMethod::Euler ? "euler" : "rk4")
        << ',' << iterations << ',' << steps << ','
        << QString::number(compileNs / 1e6, 'f', 6) << ','
        << QString::number(runNs / 1e6, 'f', 6) << ','
        << QString::number(runNs / double(iterations) / 1000.0, 'f', 6) << ','
        << qds_simultaneous_profile::iterations << ','
        << qds_simultaneous_profile::evaluations << ','
        << qds_simultaneous_profile::previousTimeRestores << ','
        << QString::number(checksum / iterations, 'g', 17) << '\n';
}

} // namespace

int main(int argc, char **argv)
{
    const int iterations = argc > 1 ? QString(argv[1]).toInt() : 100;
    const int steps = argc > 2 ? QString(argv[2]).toInt() : 1000;
    if (iterations <= 0 || steps <= 0)
        return 2;
    QTextStream out(stdout);
    out << "scenario,iterations,steps,compile_ms,run_ms,us_per_run,iterations_total,evaluations_total,restores_total,checksum\n";
    profile(false, IntegrationMethod::Euler, iterations, steps, out);
    profile(true, IntegrationMethod::Euler, iterations, steps, out);
    profile(false, IntegrationMethod::RungeKutta4, iterations, steps, out);
    profile(true, IntegrationMethod::RungeKutta4, iterations, steps, out);
    return 0;
}
