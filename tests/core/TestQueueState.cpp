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

void addUniformProfile(Document &document)
{
    const EntityId profile = document.createLookup();
    document.rename(profile, "profile");
    document.setLookup(profile, LookupDefinition::create({0.0, 1.0}, {1.0, 1.0}, LookupKind::Continuous));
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

class TestQueueState : public QObject
{
    Q_OBJECT

private slots:
    void fifoAndAgeQueries();
    void negativeFlowsAndEmptyQueue();
    void arraysAndOpenRanges();
    void rungeKuttaDoesNotAdvance();
    void macroInstancesAndDiagnostics();
    void naBoundaries();
    void persistence();
};

void TestQueueState::fifoAndAgeQueries()
{
    Document document;
    addUniformProfile(document);
    add(document, "q", "QUEUE_FIFO(0, 25, profile, 100, 4)");
    add(document, "average", "QUEUE_AGE_AVERAGE(q, 0)");
    add(document, "oldest25", "QUEUE_AGE_AVERAGE(q, 25)");
    add(document, "oldest50", "QUEUE_AGE_AVERAGE(q, 50)");
    add(document, "oldest", "QUEUE_AGE_OLDEST(q)");
    add(document, "older2", "QUEUE_AGE_IN_RANGE(q, 2, :NA:)");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q"), (QVector<double> {100.0, 75.0}));
    QCOMPARE(run.series("average"), (QVector<double> {2.5, 2.0}));
    QCOMPARE(run.series("oldest25"), (QVector<double> {4.0, 3.0}));
    QCOMPARE(run.series("oldest50"), (QVector<double> {3.5, 2.5}));
    QCOMPARE(run.series("oldest"), (QVector<double> {4.0, 3.0}));
    QCOMPARE(run.series("older2"), (QVector<double> {75.0, 50.0}));
}

void TestQueueState::negativeFlowsAndEmptyQueue()
{
    Document document;
    addUniformProfile(document);
    add(document, "q", "QUEUE_FIFO(-10, -20, profile, 50, 4)");
    add(document, "average", "QUEUE_AGE_AVERAGE(q, 0)");
    add(document, "oldest", "QUEUE_AGE_OLDEST(q)");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q").back(), 60.0);

    document.setEquation(document.findByName("q")->id(), "QUEUE_FIFO(0, 200, profile, 50, 4)");
    const SimulationRun negative = runModel(document);
    QCOMPARE(negative.series("q").back(), -150.0);
    QCOMPARE(negative.series("average").back(), 1.0);
    QCOMPARE(negative.series("oldest").back(), 1.0);
}

void TestQueueState::arraysAndOpenRanges()
{
    Document document;
    document.defineDimension("N", 2);
    addUniformProfile(document);
    const EntityId queue = add(document, "q", "QUEUE_FIFO(0, 0, profile, initial_value, 4)");
    const EntityId initial = add(document, "initial_value", "100 * N");
    const EntityId average = add(document, "average", "QUEUE_AGE_AVERAGE(q, quant)");
    const EntityId quant = add(document, "quant", "25 * N");
    const EntityId older = add(document, "older", "QUEUE_AGE_IN_RANGE(q, 2, :NA:)");
    const EntityId younger = add(document, "younger", "QUEUE_AGE_IN_RANGE(q, :NA:, 2)");
    const EntityId all = add(document, "all", "QUEUE_AGE_IN_RANGE(q, :NA:, :NA:)");
    for (EntityId id : {queue, initial, average, quant, older, younger, all})
        document.setDimensions(id, {"N"});
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.arraySeries("q").front().values(), (QVector<double> {100.0, 200.0}));
    QCOMPARE(run.arraySeries("average").front().values(), (QVector<double> {4.0, 4.0}));
    QCOMPARE(run.arraySeries("older").front().values(), (QVector<double> {75.0, 150.0}));
    QCOMPARE(run.arraySeries("younger").front().values(), (QVector<double> {50.0, 100.0}));
    QCOMPARE(run.arraySeries("all").front().values(), (QVector<double> {100.0, 200.0}));
}

void TestQueueState::rungeKuttaDoesNotAdvance()
{
    Document document;
    addUniformProfile(document);
    add(document, "q", "QUEUE_FIFO(10, 0, profile, 100, 4)");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q"), (QVector<double> {100.0, 110.0, 120.0}));
}

void TestQueueState::macroInstancesAndDiagnostics()
{
    Document document;
    addUniformProfile(document);
    MacroDefinitionData definition;
    definition.displayName = "MyQueue";
    definition.parameters = {{"initial", {}}};
    definition.equations = {{definition.displayName, "QUEUE_AGE_OLDEST(q)"},
        {"q", "QUEUE_FIFO(0, 0, profile, initial, 4)"}};
    QVERIFY(document.defineMacro(definition));
    add(document, "first", "MyQueue(100)");
    add(document, "second", "MyQueue(200)");
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("first").front(), 4.0);
    QCOMPARE(run.series("second").front(), 4.0);

    Document nested;
    addUniformProfile(nested);
    add(nested, "q", "QUEUE_FIFO(0, 0, profile, 100, 4) + 1");
    const SimulationCompileResult nestedCompiled = compileSimulation(nested);
    QVERIFY(!nestedCompiled.plan);
    QVERIFY(std::any_of(nestedCompiled.issues.begin(), nestedCompiled.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-queue-fifo-placement";
    }));

    Document invalidProfile;
    add(invalidProfile, "profile", "1");
    add(invalidProfile, "q", "QUEUE_FIFO(0, 0, profile, 100, 4)");
    const SimulationCompileResult profileCompiled = compileSimulation(invalidProfile);
    QVERIFY(!profileCompiled.plan);
    QVERIFY(std::any_of(profileCompiled.issues.begin(), profileCompiled.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-queue-profile";
    }));

    Document invalidQuery;
    add(invalidQuery, "q", "1");
    add(invalidQuery, "oldest", "QUEUE_AGE_OLDEST(q)");
    const SimulationCompileResult queryCompiled = compileSimulation(invalidQuery);
    QVERIFY(!queryCompiled.plan);
    QVERIFY(std::any_of(queryCompiled.issues.begin(), queryCompiled.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-queue-variable";
    }));

    Document invalidRange;
    addUniformProfile(invalidRange);
    add(invalidRange, "q", "QUEUE_FIFO(0, 0, profile, 100, 0)");
    const SimulationRun invalidRun = runModel(invalidRange);
    QCOMPARE(invalidRun.status(), SimulationRunStatus::Failed);
}

void TestQueueState::naBoundaries()
{
    for (const QString &equation : {
             QStringLiteral("QUEUE_FIFO(:NA:,0,profile,100,4)"), QStringLiteral("QUEUE_FIFO(0,:NA:,profile,100,4)"),
             QStringLiteral("QUEUE_FIFO(0,0,profile,:NA:,4)"), QStringLiteral("QUEUE_FIFO(0,0,profile,100,:NA:)")}) {
        Document document;
        addUniformProfile(document);
        add(document, "q", equation);
        document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Failed);
    }

    Document average;
    addUniformProfile(average);
    add(average, "q", "QUEUE_FIFO(0,0,profile,100,4)");
    add(average, "average", "QUEUE_AGE_AVERAGE(q,:NA:)");
    QCOMPARE(runModel(average).status(), SimulationRunStatus::Failed);

    Document open;
    addUniformProfile(open);
    add(open, "q", "QUEUE_FIFO(0,0,profile,100,4)");
    add(open, "all", "QUEUE_AGE_IN_RANGE(q,:NA:,:NA:)");
    const SimulationRun openRun = runModel(open);
    QCOMPARE(openRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(openRun.series("all").front(), 100.0);
}

void TestQueueState::persistence()
{
    Document document;
    addUniformProfile(document);
    add(document, "q", "QUEUE_FIFO(0, 25, profile, 100, 4)");
    add(document, "oldest", "QUEUE_AGE_OLDEST(q)");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    QString error;
    const QByteArray xml = qds::io::DocumentFile::toXml(document, {}, &error);
    QVERIFY(!xml.isEmpty());
    Document loaded;
    qds::io::Workspace workspace;
    QVERIFY(qds::io::DocumentFile::fromXml(xml, loaded, workspace, &error));
    const SimulationRun run = runModel(loaded);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q"), (QVector<double> {100.0, 75.0}));
    QCOMPARE(run.series("oldest"), (QVector<double> {4.0, 3.0}));
}

QObject *createTestQueueState()
{
    return new TestQueueState;
}

#include "TestQueueState.moc"
