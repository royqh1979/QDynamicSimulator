#include <core/simulation/Simulation.h>

#include "FindZeroProfile.h"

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

Document makeScalar(int method, IntegrationMethod integration, int steps)
{
    Document document;
    addVariable(document, "x", QStringLiteral("FIND_ZERO(1,z,1,1,1,0,1e-9,100,%1)").arg(method));
    addVariable(document, "z", "x*x-target");
    addVariable(document, "target", "(TIME+2)^2");
    document.setSimulationSettings({0.0, static_cast<double>(steps), 1.0, 1.0, integration});
    return document;
}

Document makeMarket(int steps)
{
    Document document;
    document.defineDimension("N", 3);
    const EntityId ones = addVariable(document, "ones", "1");
    document.setDimensions(ones, {"N"});
    const EntityId price = addVariable(document, "price", "FIND_ZERO(ones,excess,ones,ones,3,0,1e-9,100,0)");
    document.setDimensions(price, {"N"});
    const EntityId excess = addVariable(document, "excess", "demand-supply");
    document.setDimensions(excess, {"N"});
    const EntityId demand = addVariable(document, "demand", "100-price");
    document.setDimensions(demand, {"N"});
    const EntityId supply = addVariable(document, "supply", "price");
    document.setDimensions(supply, {"N"});
    document.setSimulationSettings({0.0, static_cast<double>(steps), 1.0, 1.0});
    return document;
}

Document makeBatch(int steps)
{
    Document document;
    document.defineDimension("B", 2);
    document.defineDimension("N", 2);
    const EntityId ones = addVariable(document, "ones", "1");
    document.setDimensions(ones, {"B", "N"});
    const EntityId target = addVariable(document, "target", "10,20,30,40");
    document.setDimensions(target, {"B", "N"});
    const EntityId x = addVariable(document, "x", "FIND_ZERO(ones,z,ones,ones,2,0,1e-9,100,0)");
    document.setDimensions(x, {"B", "N"});
    const EntityId z = addVariable(document, "z", "x-target");
    document.setDimensions(z, {"B", "N"});
    document.setSimulationSettings({0.0, static_cast<double>(steps), 1.0, 1.0});
    return document;
}

Document makeAcyclic(IntegrationMethod integration, int steps)
{
    Document document;
    addVariable(document, "x", "TIME+2");
    document.setSimulationSettings({0.0, static_cast<double>(steps), 1.0, 1.0, integration});
    return document;
}

double finalChecksum(const SimulationRun &run, const QString &name)
{
    if (run.arraySeries(name).isEmpty())
        return run.series(name).back();
    double result = 0.0;
    for (const double value : run.arraySeries(name).back().values())
        result += value;
    return result;
}

void profile(const QString &name, const QString &variable, Document document, double expected,
    int iterations, QTextStream &out)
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
    qds_find_zero_profile::reset();
    timer.restart();
    double checksum = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        if (run.status() != SimulationRunStatus::Completed || !run.issues().isEmpty())
            std::abort();
        checksum += finalChecksum(run, variable);
    }
    const qint64 runNs = timer.nsecsElapsed();
    if (std::abs(checksum / iterations - expected) > 1e-7 * std::max(1.0, std::abs(expected)))
        std::abort();
    out << name << ',' << iterations << ',' << document.simulationSettings().stopTime() << ','
        << QString::number(compileNs / 1e6, 'f', 6) << ','
        << QString::number(runNs / 1e6, 'f', 6) << ','
        << QString::number(runNs / double(iterations) / 1000.0, 'f', 6) << ','
        << qds_find_zero_profile::solves << ',' << qds_find_zero_profile::iterations << ','
        << qds_find_zero_profile::residualEvaluations << ',' << qds_find_zero_profile::finiteDifferenceColumns << ','
        << qds_find_zero_profile::previousTimeRestores << ',' << qds_find_zero_profile::failures << ','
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
    out << "scenario,iterations,steps,compile_ms,run_ms,us_per_run,solves,broyden_iterations,"
        "residual_evaluations,finite_difference_columns,previous_time_restores,failures,checksum\n";
    profile(QStringLiteral("acyclic"), QStringLiteral("x"), makeAcyclic(IntegrationMethod::Euler, steps),
        steps + 2.0, iterations, out);
    profile(QStringLiteral("scalar_method_0"), QStringLiteral("x"), makeScalar(0, IntegrationMethod::Euler, steps),
        steps + 2.0, iterations, out);
    profile(QStringLiteral("scalar_method_1"), QStringLiteral("x"), makeScalar(1, IntegrationMethod::Euler, steps),
        steps + 2.0, iterations, out);
    profile(QStringLiteral("scalar_rk4_method_0"), QStringLiteral("x"),
        makeScalar(0, IntegrationMethod::RungeKutta4, steps), steps + 2.0, iterations, out);
    profile(QStringLiteral("vector_market"), QStringLiteral("price"), makeMarket(steps), 150.0, iterations, out);
    profile(QStringLiteral("batch_vector"), QStringLiteral("x"), makeBatch(steps), 100.0, iterations, out);
    return 0;
}
