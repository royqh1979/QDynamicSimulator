#include <core/Document.h>
#include <core/simulation/Simulation.h>
#include <io/DocumentFile.h>

#include <QtTest>

using namespace qds::core;

namespace {

EntityId add(Document &document, const QString &name, const QString &equation, ElementKind kind = ElementKind::Variable)
{
    const EntityId id = document.createVariable(kind);
    document.rename(id, name);
    document.setEquation(id, equation);
    return id;
}

SimulationRun runModel(Document &document)
{
    const SimulationCompileResult compiled = compileSimulation(document);
    if (!compiled.plan) {
        QStringList messages;
        for (const ModelIssue &issue : compiled.issues)
            messages.push_back(issue.code + ':' + issue.message);
        qFatal("Unexpected compilation failure: %s", qPrintable(messages.join(',')));
    }
    return SimulationRunner(*compiled.plan).run();
}

} // namespace

class TestDelayBatch : public QObject
{
    Q_OBJECT

private slots:
    void initialEventsAndConservation();
    void fixedInputEulerAndRungeKutta();
    void variableParametersAndZeroDuration();
    void arraysMacrosRunIsolationAndPersistence();
    void actualFinalStepAndFeedback();
    void dependencyMetadata();
    void diagnostics();
};

void TestDelayBatch::initialEventsAndConservation()
{
    Document document;
    add(document, "q", "DELAY_BATCH(0, 10, 2, 5, 0, 25)");
    add(document, "received", "INTEG(q, 0)");
    document.setSimulationSettings({0.0, 5.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q"), (QVector<double> {5.0, 0.0, 10.0, 0.0, 10.0, 0.0}));
    QCOMPARE(run.series("received").back(), 25.0);

    Document backlog;
    add(backlog, "q", "DELAY_BATCH(0, 10, 2, 0, 99, 10)");
    backlog.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun immediate = runModel(backlog);
    QCOMPARE(immediate.series("q"), (QVector<double> {0.0, 0.0, 10.0}));

    Document future;
    add(future, "q", "DELAY_BATCH(0, 10, 2, 7, 2, 0)");
    future.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun delayed = runModel(future);
    QCOMPARE(delayed.series("q"), (QVector<double> {0.0, 0.0, 7.0}));
}

void TestDelayBatch::fixedInputEulerAndRungeKutta()
{
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        Document document;
        add(document, "input", "10");
        add(document, "q", "DELAY_BATCH(input, 25, 2, 0, 0, 0)");
        add(document, "received", "INTEG(q, 0)");
        add(document, "pending", "INTEG(input - q, 0)");
        document.setSimulationSettings({0.0, 6.0, 0.5, 0.5, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        const QVector<double> output = run.series("q");
        QCOMPARE(output.size(), 13);
        for (int index = 0; index < output.size(); ++index)
            QCOMPARE(output[index], index == 9 ? 50.0 : 0.0);
        QCOMPARE(run.series("received").back(), 25.0);
        QCOMPARE(run.series("pending").back(), 35.0);
    }
}

void TestDelayBatch::variableParametersAndZeroDuration()
{
    Document document;
    add(document, "input", "10");
    add(document, "batch_size", "10 + 10 * STEP(1, 2)");
    add(document, "batch_duration", "1 + STEP(1, 3)");
    add(document, "q", "DELAY_BATCH(input, batch_size, batch_duration, 0, 0, 0)");
    document.setSimulationSettings({0.0, 5.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q"), (QVector<double> {0.0, 0.0, 10.0, 0.0, 0.0, 20.0}));

    Document zero;
    add(zero, "q", "DELAY_BATCH(0, 10, 0, 5, 0, 25)");
    zero.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun immediate = runModel(zero);
    QCOMPARE(immediate.status(), SimulationRunStatus::Completed);
    QCOMPARE(immediate.series("q"), (QVector<double> {25.0, 0.0}));
}

void TestDelayBatch::arraysMacrosRunIsolationAndPersistence()
{
    Document document;
    document.defineDimension("N", 2);
    const EntityId input = add(document, "input", "10 * N");
    const EntityId size = add(document, "batch_size", "10 * N");
    const EntityId duration = add(document, "batch_duration", "N");
    const EntityId backlog = add(document, "backlog", "10 * N");
    const EntityId queue = add(document, "q", "DELAY_BATCH(input, batch_size, batch_duration, 0, 0, backlog)");
    for (const EntityId id : {input, size, duration, backlog, queue})
        document.setDimensions(id, {"N"});
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.arraySeries("q").at(0).values(), (QVector<double> {0.0, 0.0}));
    QCOMPARE(run.arraySeries("q").at(1).values(), (QVector<double> {10.0, 0.0}));
    QCOMPARE(run.arraySeries("q").at(2).values(), (QVector<double> {10.0, 20.0}));
    const SimulationRun second = runModel(document);
    QCOMPARE(second.arraySeries("q").at(2).values(), run.arraySeries("q").at(2).values());

    QString error;
    const QByteArray xml = qds::io::DocumentFile::toXml(document, {}, &error);
    QVERIFY(!xml.isEmpty());
    Document loaded;
    qds::io::Workspace workspace;
    QVERIFY(qds::io::DocumentFile::fromXml(xml, loaded, workspace, &error));
    const SimulationRun restored = runModel(loaded);
    QCOMPARE(restored.arraySeries("q").at(2).values(), (QVector<double> {10.0, 20.0}));

    Document macro;
    MacroDefinitionData definition;
    definition.displayName = "MyBatch";
    definition.parameters = {{"initial", {}}};
    definition.equations = {{definition.displayName, "DELAY_BATCH(0, 10, 1, 0, 0, initial)"}};
    QVERIFY(macro.defineMacro(definition));
    add(macro, "first", "MyBatch(10)");
    add(macro, "second", "MyBatch(20)");
    macro.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun macroRun = runModel(macro);
    QCOMPARE(macroRun.series("first"), (QVector<double> {0.0, 10.0, 0.0}));
    QCOMPARE(macroRun.series("second"), (QVector<double> {0.0, 10.0, 10.0}));
}

void TestDelayBatch::actualFinalStepAndFeedback()
{
    Document document;
    add(document, "q", "DELAY_BATCH(0, 10, 1, 10, 1, 0)");
    document.setSimulationSettings({0.0, 1.6, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q").size(), 3);
    QVERIFY(qAbs(run.series("q").at(1) - 10.0 / 0.6) < 1e-12);

    Document feedback;
    add(feedback, "q", "DELAY_BATCH(input, 10, 1, 0, 0, 10)");
    add(feedback, "input", "5 * q");
    feedback.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun feedbackRun = runModel(feedback);
    QCOMPARE(feedbackRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(feedbackRun.series("q").at(1), 10.0);
}

void TestDelayBatch::dependencyMetadata()
{
    const FunctionSignature *signature = findFunctionSignature(QStringLiteral("delay_batch"));
    QVERIFY(signature);
    QCOMPARE(signature->stateKind, FunctionStateKind::QueueState);
    QCOMPARE(signature->dependency.output, FunctionOutputDependency::StoredState);
    QVERIFY(!signature->dependency.requiresSplitScheduling);
    QCOMPARE(signature->dependency.arguments[0].phase, FunctionArgumentPhase::Commit);
    for (const std::size_t position : {std::size_t(1), std::size_t(2)})
        QCOMPARE(signature->dependency.arguments[position].phase, FunctionArgumentPhase::Caller);
    for (const std::size_t position : {std::size_t(3), std::size_t(4), std::size_t(5)})
        QCOMPARE(signature->dependency.arguments[position].phase, FunctionArgumentPhase::Initialization);
}

void TestDelayBatch::diagnostics()
{
    Document nested;
    add(nested, "q", "DELAY_BATCH(0, 10, 1, 0, 0, 0) + 1");
    const SimulationCompileResult nestedCompiled = compileSimulation(nested);
    QVERIFY(!nestedCompiled.plan);
    QVERIFY(std::any_of(nestedCompiled.issues.begin(), nestedCompiled.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-delay-batch-placement";
    }));

    for (const QString &equation : {
             QStringLiteral("DELAY_BATCH(0, 0, 1, 0, 0, 0)"),
             QStringLiteral("DELAY_BATCH(0, 10, -1, 0, 0, 0)"),
             QStringLiteral("DELAY_BATCH(0, 10, 1, -1, 0, 0)"),
             QStringLiteral("DELAY_BATCH(0, 10, 1, 0, 0, -1)")}) {
        Document invalid;
        add(invalid, "q", equation);
        const SimulationRun run = runModel(invalid);
        QCOMPARE(run.status(), SimulationRunStatus::Failed);
    }

    Document runtime;
    add(runtime, "batch_size", "IF_THEN_ELSE(TIME >= 1, 0, 10)");
    add(runtime, "q", "DELAY_BATCH(0, batch_size, 1, 0, 0, 0)");
    runtime.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun invalidRuntime = runModel(runtime);
    QCOMPARE(invalidRuntime.status(), SimulationRunStatus::Failed);

    for (const QString &equation : {
             QStringLiteral("DELAY_BATCH(0,10,1,:NA:,0,0)"), QStringLiteral("DELAY_BATCH(0,10,1,0,:NA:,0)"),
             QStringLiteral("DELAY_BATCH(0,10,1,0,0,:NA:)"), QStringLiteral("DELAY_BATCH(0,:NA:,1,0,0,0)"),
             QStringLiteral("DELAY_BATCH(0,10,:NA:,0,0,0)")}) {
        Document document;
        add(document, "q", equation);
        QCOMPARE(runModel(document).status(), SimulationRunStatus::Failed);
    }

    Document input;
    add(input, "q", "DELAY_BATCH(:NA:,10,1,0,0,0)");
    input.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    QCOMPARE(runModel(input).status(), SimulationRunStatus::Failed);
}

QObject *createTestDelayBatch()
{
    return new TestDelayBatch;
}

#include "TestDelayBatch.moc"
