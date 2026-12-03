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

void addProfile(Document &document)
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

class TestConveyor : public QObject
{
    Q_OBJECT

private slots:
    void noLeakConservation();
    void leakageAndVariableTime();
    void arraysMacrosAndPersistence();
    void diagnostics();
};

void TestConveyor::noLeakConservation()
{
    Document document;
    addProfile(document);
    add(document, "input", "10");
    add(document, "q", "DELAY_CONVEYOR(input, 4, 0, profile, 100, 4)");
    const EntityId total = add(document, "total", "INTEG(input - q, 100)");
    document.setInitialEquation(total, "100");
    document.setSimulationSettings({0.0, 4.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q").front(), 6.25);
    QCOMPARE(run.series("q").at(1), 6.25);
    QCOMPARE(run.series("q").at(2), 6.25);
    QCOMPARE(run.series("q").at(3), 6.25);
    QCOMPARE(run.series("q").back(), 6.2646484375);
    QCOMPARE(run.series("total").back(), 115.0);
}

void TestConveyor::leakageAndVariableTime()
{
    Document document;
    addProfile(document);
    add(document, "input", "10");
    add(document, "q", "DELAY_CONVEYOR(input, 4, 0.1, profile, 100, 4)");
    const EntityId total = add(document, "total", "INTEG(input - q - 0.1 * total, 100)");
    document.setInitialEquation(total, "100");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("q").back(), 5.625);
    QCOMPARE(run.series("total").back(), 93.75);

    document.setEquation(document.findByName("q")->id(), "DELAY_CONVEYOR(input, 2, 0, profile, 100, 4)");
    const SimulationRun changed = runModel(document);
    QCOMPARE(changed.series("q").front(), 12.5);
    QCOMPARE(changed.series("q").back(), 12.5);
}

void TestConveyor::arraysMacrosAndPersistence()
{
    Document document;
    document.defineDimension("N", 2);
    addProfile(document);
    const EntityId queue = add(document, "q", "DELAY_CONVEYOR(0, 4, 0, profile, 100 * N, 4)");
    document.setDimensions(queue, {"N"});
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.arraySeries("q").front().values(), (QVector<double> {6.25, 12.5}));
    QCOMPARE(run.arraySeries("q").back().values(), (QVector<double> {6.25, 12.5}));

    Document macro;
    addProfile(macro);
    MacroDefinitionData definition;
    definition.displayName = "MyConveyor";
    definition.parameters = {{"initial_value", {}}};
    definition.equations = {{definition.displayName, "DELAY_CONVEYOR(0, 4, 0, profile, initial_value, 4)"}};
    QVERIFY(macro.defineMacro(definition));
    add(macro, "first", "MyConveyor(100)");
    add(macro, "second", "MyConveyor(200)");
    const SimulationRun macroRun = runModel(macro);
    QCOMPARE(macroRun.series("first").front(), 1.5625);
    QCOMPARE(macroRun.series("second").front(), 3.125);

    QString error;
    const QByteArray xml = qds::io::DocumentFile::toXml(document, {}, &error);
    QVERIFY(!xml.isEmpty());
    Document loaded;
    qds::io::Workspace workspace;
    QVERIFY(qds::io::DocumentFile::fromXml(xml, loaded, workspace, &error));
    const SimulationRun restored = runModel(loaded);
    QCOMPARE(restored.arraySeries("q").front().values(), (QVector<double> {6.25, 12.5}));
}

void TestConveyor::diagnostics()
{
    Document nested;
    addProfile(nested);
    add(nested, "q", "DELAY_CONVEYOR(0, 0, profile, 100, 4) + 1");
    const SimulationCompileResult nestedCompiled = compileSimulation(nested);
    QVERIFY(!nestedCompiled.plan);
    QVERIFY(std::any_of(nestedCompiled.issues.begin(), nestedCompiled.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-conveyor-placement";
    }));

    Document profile;
    add(profile, "profile", "1");
    add(profile, "q", "DELAY_CONVEYOR(0, 4, 0, profile, 100, 4)");
    const SimulationCompileResult profileCompiled = compileSimulation(profile);
    QVERIFY(!profileCompiled.plan);
    QVERIFY(std::any_of(profileCompiled.issues.begin(), profileCompiled.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-conveyor-profile";
    }));

    Document leak;
    addProfile(leak);
    add(leak, "q", "DELAY_CONVEYOR(0, 4, -0.1, profile, 100, 4)");
    const SimulationRun negative = runModel(leak);
    QCOMPARE(negative.status(), SimulationRunStatus::Failed);

    for (const QString &equation : {
             QStringLiteral("DELAY_CONVEYOR(:NA:,4,0,profile,100,4)"),
             QStringLiteral("DELAY_CONVEYOR(0,:NA:,0,profile,100,4)"),
             QStringLiteral("DELAY_CONVEYOR(0,4,:NA:,profile,100,4)"),
             QStringLiteral("DELAY_CONVEYOR(0,4,0,profile,:NA:,4)"),
             QStringLiteral("DELAY_CONVEYOR(0,4,0,profile,100,:NA:)")}) {
        Document document;
        addProfile(document);
        add(document, "q", equation);
        document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
        QCOMPARE(runModel(document).status(), SimulationRunStatus::Failed);
    }
}

QObject *createTestConveyor()
{
    return new TestConveyor;
}

#include "TestConveyor.moc"
