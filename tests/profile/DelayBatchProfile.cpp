#include <core/Document.h>
#include <core/simulation/Simulation.h>

#include <QElapsedTimer>
#include <QTextStream>

using namespace qds::core;

namespace {

Document batchDocument(bool array, IntegrationMethod method, int steps, int arraySize)
{
    Document document;
    if (array)
        document.defineDimension("N", arraySize);
    const auto add = [&document, array](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
        if (array)
            document.setDimensions(id, {"N"});
        return id;
    };
    add("input", array ? "10 * N" : "10");
    add("batch_size", array ? "25 * N" : "25");
    add("batch_duration", array ? "0.2 * N" : "0.2");
    add("backlog", array ? "25 * N" : "25");
    add("q", "DELAY_BATCH(input, batch_size, batch_duration, 0, 0, backlog)");
    add("received", "INTEG(q, 0)");
    add("pending", "INTEG(input - q, 0)");
    document.setSimulationSettings({0.0, steps * 0.01, 0.01, steps * 0.01, method});
    return document;
}

bool runScenario(const QString &name, bool array, IntegrationMethod method, int runs, int steps, int arraySize)
{
    Document document = batchDocument(array, method, steps, arraySize);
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
    double completedBatches = 0.0;
    for (int index = 0; index < runs; ++index) {
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        if (run.status() != SimulationRunStatus::Completed || run.times().size() != 2) {
            QTextStream(stderr) << "DELAY BATCH run failed: " << name << '\n';
            return false;
        }
        if (array) {
            const auto received = run.arraySeries("received").back().values();
            const auto pending = run.arraySeries("pending").back().values();
            for (int element = 0; element < received.size(); ++element) {
                checksum += received[element] + pending[element];
                completedBatches += received[element] / (25.0 * (element + 1));
            }
        } else {
            const double received = run.series("received").back();
            checksum += received + run.series("pending").back();
            completedBatches += received / 25.0;
        }
    }
    const qint64 runNs = timer.nsecsElapsed();
    QTextStream(stdout) << name << ",compile_ms=" << compileNs / 1e6 << ",run_ms=" << runNs / 1e6
                        << ",ns_per_step=" << runNs / double(runs * steps)
                        << ",batch_states=" << (array ? arraySize : 1)
                        << ",completed_batches=" << completedBatches / runs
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
    if (!runScenario(QStringLiteral("delay_batch_euler"), false, IntegrationMethod::Euler, runs, steps, arraySize)
        || !runScenario(QStringLiteral("delay_batch_rk4"), false, IntegrationMethod::RungeKutta4, runs, steps, arraySize)
        || !runScenario(QStringLiteral("delay_batch_array"), true, IntegrationMethod::RungeKutta4, runs, steps, arraySize))
        return 3;
    return 0;
}
