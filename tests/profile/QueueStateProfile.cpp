#include <core/Document.h>
#include <core/simulation/Simulation.h>

#include <QElapsedTimer>
#include <QTextStream>

using namespace qds::core;

namespace {

Document queueDocument(bool array, IntegrationMethod method, int steps, int arraySize, bool varyingQuant = true)
{
    Document document;
    if (array)
        document.defineDimension("N", arraySize);
    const EntityId profile = document.createLookup();
    document.rename(profile, "profile");
    document.setLookup(profile, LookupDefinition::create({0.0, 1.0}, {1.0, 1.0}, LookupKind::Continuous));
    const auto add = [&document, array](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
        if (array)
            document.setDimensions(id, {"N"});
        return id;
    };
    add("q", array ? "QUEUE_FIFO(10, 20, profile, 100 * N, 4)" : "QUEUE_FIFO(10, 20, profile, 100, 4)");
    add("average", array && varyingQuant ? "QUEUE_AGE_AVERAGE(q, 10 * N)" : "QUEUE_AGE_AVERAGE(q, 10)");
    add("oldest", "QUEUE_AGE_OLDEST(q)");
    add("older", "QUEUE_AGE_IN_RANGE(q, 2, :NA:)");
    document.setSimulationSettings({0.0, steps * 0.01, 0.01, steps * 0.01, method});
    return document;
}

bool runScenario(const QString &name, bool array, IntegrationMethod method, int runs, int steps, int arraySize,
    bool varyingQuant = true)
{
    Document document = queueDocument(array, method, steps, arraySize, varyingQuant);
    QElapsedTimer timer;
    timer.start();
    const SimulationCompileResult compiled = compileSimulation(document);
    const qint64 compileNs = timer.nsecsElapsed();
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            QTextStream(stderr) << issue.code << ':' << issue.message << '\n';
        return false;
    }
    timer.restart();
    double checksum = 0.0;
    for (int index = 0; index < runs; ++index) {
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        if (run.status() != SimulationRunStatus::Completed || run.times().size() != 2) {
            QTextStream(stderr) << "Queue run failed: " << name << '\n';
            return false;
        }
        if (array) {
            for (const double value : run.arraySeries("q").back().values())
                checksum += value;
            for (const double value : run.arraySeries("average").back().values())
                checksum += value;
            for (const double value : run.arraySeries("older").back().values())
                checksum += value;
        } else {
            checksum += run.series("q").back() + run.series("average").back() + run.series("older").back();
        }
    }
    const qint64 runNs = timer.nsecsElapsed();
    QTextStream(stdout) << name << ",compile_ms=" << compileNs / 1e6 << ",run_ms=" << runNs / 1e6
                        << ",ns_per_step=" << runNs / double(runs * steps) << ",age_bins=4"
                        << ",checksum=" << checksum / runs << '\n';
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    const int runs = argc > 1 ? QString(argv[1]).toInt() : 100;
    const int steps = argc > 2 ? QString(argv[2]).toInt() : 1000;
    const int arraySize = argc > 3 ? QString(argv[3]).toInt() : 16;
    if (runs <= 0 || steps <= 0 || arraySize <= 0)
        return 2;
    if (!runScenario(QStringLiteral("queue_euler"), false, IntegrationMethod::Euler, runs, steps, arraySize)
        || !runScenario(QStringLiteral("queue_rk4"), false, IntegrationMethod::RungeKutta4, runs, steps, arraySize)
        || !runScenario(QStringLiteral("queue_array"), true, IntegrationMethod::RungeKutta4, runs, steps, arraySize)
        || !runScenario(QStringLiteral("queue_array_scalar_quant"), true, IntegrationMethod::RungeKutta4, runs, steps, arraySize, false))
        return 3;
    return 0;
}
