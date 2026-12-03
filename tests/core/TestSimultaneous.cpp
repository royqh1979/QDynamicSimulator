#include <core/simulation/Simulation.h>
#include <io/MdlFile.h>

#include "../profile/SimultaneousProfile.h"

#include <QtTest>

#include <algorithm>
#include <cmath>

using namespace qds::core;
using qds::io::MdlFile;

namespace {

EntityId addVariable(Document &document, const QString &name, const QString &equation)
{
    const EntityId id = document.createVariable(ElementKind::Variable);
    document.rename(id, name);
    document.setEquation(id, equation);
    return id;
}

SimulationCompileResult compile(Document &document)
{
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    return compileSimulation(document);
}

SimulationRun runDocument(Document &document)
{
    SimulationCompileResult compiled = compile(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
        qFatal("Unexpected SIMULTANEOUS compilation failure");
    }
    return SimulationRunner(*compiled.plan).run();
}

bool hasIssue(const SimulationCompileResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

double expectedVensimFixedPoint(double time)
{
    const double customers = 20.0 * time;
    if (customers == 0.0)
        return 0.0;
    double lower = 0.0;
    double upper = 2.0;
    for (int iteration = 0; iteration < 80; ++iteration) {
        const double middle = (lower + upper) / 2.0;
        const double ratio = middle / 0.8;
        const double effect = ratio <= 1.0 ? 1.0 : ratio < 2.0 ? 2.0 - ratio : 0.0;
        const double residual = customers * effect / 100.0 - middle;
        if (residual > 0.0)
            lower = middle;
        else
            upper = middle;
    }
    return (lower + upper) / 2.0;
}

class TestSimultaneous : public QObject
{
    Q_OBJECT

private slots:
    void directAndIndirectFixedPoints();
    void independentGroupsAndMacro();
    void multipleDriversAndSnapshots();
    void nonConvergenceAndCancellation();
    void diagnostics();
    void vensimExample();
};

void TestSimultaneous::directAndIndirectFixedPoints()
{
    Document direct;
    addVariable(direct, "x", "SIMULTANEOUS(x / 2 + 1, 0)");
    const SimulationRun directRun = runDocument(direct);
    QCOMPARE(directRun.status(), SimulationRunStatus::Completed);
    for (const double value : directRun.series("x"))
        QVERIFY(std::abs(value - 2.0) < 1e-8);

    Document indirect;
    addVariable(indirect, "x", "SIMULTANEOUS(y + 1, 0)");
    addVariable(indirect, "y", "x * 0.5");
    const SimulationRun indirectRun = runDocument(indirect);
    QCOMPARE(indirectRun.status(), SimulationRunStatus::Completed);
    for (int index = 0; index < indirectRun.times().size(); ++index) {
        QVERIFY(std::abs(indirectRun.series("x")[index] - 2.0) < 1e-8);
        QVERIFY(std::abs(indirectRun.series("y")[index] - 1.0) < 1e-8);
    }
}

void TestSimultaneous::independentGroupsAndMacro()
{
    Document document;
    addVariable(document, "first", "SIMULTANEOUS(first / 2 + 2, 0)");
    addVariable(document, "second", "SIMULTANEOUS(second / 4 + 3, 0)");
    MacroDefinitionData macro;
    macro.displayName = "Iterative";
    macro.parameters = {{"input", {}}};
    macro.equations = {{"Iterative", "SIMULTANEOUS(Iterative / 2 + input, 0)"}};
    QVERIFY(document.defineMacro(macro));
    addVariable(document, "macro_result", "Iterative(6)");
    const SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    for (const QString &name : {"first", "second", "macro_result"}) {
        const QVector<double> values = run.series(name);
        QVERIFY(!values.isEmpty());
        for (const double value : values)
            QVERIFY(std::abs(value - (name == "macro_result" ? 12.0 : 4.0)) < 1e-8);
    }
}

void TestSimultaneous::multipleDriversAndSnapshots()
{
    Document document;
    addVariable(document, "x", "SIMULTANEOUS(y + 1, 0)");
    addVariable(document, "y", "SIMULTANEOUS(x * 0.5, 0)");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    qds_simultaneous_profile::reset();
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    for (int index = 0; index < run.times().size(); ++index) {
        QVERIFY(std::abs(run.series("x")[index] - 2.0) < 1e-8);
        QVERIFY(std::abs(run.series("y")[index] - 1.0) < 1e-8);
    }
    QCOMPARE(qds_simultaneous_profile::previousTimeRestores, 6);
    QVERIFY(qds_simultaneous_profile::iterations > 0);
    QVERIFY(qds_simultaneous_profile::evaluations >= 2 * qds_simultaneous_profile::iterations);

    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, IntegrationMethod::Euler});
    qds_simultaneous_profile::reset();
    const SimulationCompileResult eulerCompiled = compileSimulation(document);
    QVERIFY(eulerCompiled.plan);
    QCOMPARE(SimulationRunner(*eulerCompiled.plan).run().status(), SimulationRunStatus::Completed);
    QCOMPARE(qds_simultaneous_profile::previousTimeRestores, 0);

    Document initialOnly;
    addVariable(initialOnly, "x", "SIMULTANEOUS(x * x, if_then_else(TIME = 0, 0.2, 1.2))");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        initialOnly.setSimulationSettings({0.0, 2.0, 1.0, 1.0, method});
        const SimulationCompileResult initialCompiled = compileSimulation(initialOnly);
        if (!initialCompiled.plan) {
            for (const ModelIssue &issue : initialCompiled.issues)
                qWarning() << issue.code << issue.message;
        }
        QVERIFY(initialCompiled.plan);
        const SimulationRun initialRun = SimulationRunner(*initialCompiled.plan).run();
        QCOMPARE(initialRun.status(), SimulationRunStatus::Completed);
        for (const double value : initialRun.series("x"))
            QVERIFY(std::abs(value) < 1e-8);
    }
}

void TestSimultaneous::nonConvergenceAndCancellation()
{
    Document document;
    addVariable(document, "x", "SIMULTANEOUS(x + 1, 0)");
    const SimulationRun nonConverged = runDocument(document);
    QCOMPARE(nonConverged.status(), SimulationRunStatus::Completed);
    QVERIFY(!nonConverged.issues().isEmpty());
    for (const ModelIssue &issue : nonConverged.issues()) {
        QCOMPARE(issue.severity, IssueSeverity::Warning);
        QCOMPARE(issue.code, QStringLiteral("simultaneous-not-converged"));
    }
    QCOMPARE(nonConverged.series("x").back(), 4000.0);

    int checks = 0;
    const SimulationCompileResult cancelCompiled = compileSimulation(document);
    QVERIFY(cancelCompiled.plan);
    const SimulationRun cancelled = SimulationRunner(*cancelCompiled.plan).run([&checks] {
        return ++checks > 50;
    });
    QCOMPARE(cancelled.status(), SimulationRunStatus::Cancelled);
    QVERIFY(std::any_of(cancelled.issues().begin(), cancelled.issues().end(), [](const ModelIssue &issue) {
        return issue.code == "simulation-cancelled";
    }));

    Document invalid;
    addVariable(invalid, "x", "SIMULTANEOUS(SQRT(:NA:), 0)");
    QCOMPARE(runDocument(invalid).status(), SimulationRunStatus::Failed);
}

void TestSimultaneous::diagnostics()
{
    Document nonRoot;
    addVariable(nonRoot, "x", "SIMULTANEOUS(x, 0) + 1");
    QVERIFY(hasIssue(compile(nonRoot), "invalid-simultaneous-placement"));

    Document nested;
    addVariable(nested, "x", "SIMULTANEOUS(x / 2 + 1, SIMULTANEOUS(0, 0))");
    QVERIFY(hasIssue(compile(nested), "nested-simultaneous"));

    Document random;
    addVariable(random, "x", "SIMULTANEOUS(RANDOM(0, 1), 0)");
    QVERIFY(hasIssue(compile(random), "unsafe-simultaneous-content"));

    Document stateful;
    addVariable(stateful, "x", "SIMULTANEOUS(PREVIOUS(x, 0), 0)");
    QVERIFY(hasIssue(compile(stateful), "unsafe-simultaneous-content"));

    Document array;
    QVERIFY(array.defineDimension("N", 2));
    const EntityId x = addVariable(array, "x", "SIMULTANEOUS(x / 2 + 1, 0)");
    array.setDimensions(x, {"N"});
    QVERIFY(hasIssue(compile(array), "unsupported-simultaneous-array"));

    Document stock;
    const EntityId stockId = stock.createVariable(ElementKind::Stock);
    stock.rename(stockId, "stock");
    stock.setInitialEquation(stockId, "SIMULTANEOUS(1, 0)");
    QVERIFY(hasIssue(compile(stock), "unsupported-simultaneous-array"));

    Document ordinaryCycle;
    addVariable(ordinaryCycle, "x", "y + 1");
    addVariable(ordinaryCycle, "y", "x + 1");
    QVERIFY(hasIssue(compile(ordinaryCycle), "simultaneous-equations"));
}

void TestSimultaneous::vensimExample()
{
    Document document;
    QString error;
    QVector<ModelIssue> warnings;
    QVERIFY2(MdlFile::importText(QStringLiteral(
        "Capacity = 100 ~~|\n"
        "implicit step = 0.5 ~~|\n"
        "congestion effect lookup([(0,0)-(2,2)],(0,1),(1,1),(2,0)) ~~|\n"
        "Customers = RAMP(20, INITIAL TIME, FINAL TIME) ~~|\n"
        "effect of congestion = congestion effect lookup(capacity utilization/normal capacity utilization) ~~|\n"
        "normal capacity utilization = 0.8 ~~|\n"
        "normal call rate = 1 ~~|\n"
        "phone calls = Customers * normal call rate * effect of congestion ~~|\n"
        "capacity utilization = SIMULTANEOUS(capacity utilization + "
        "(phone calls/Capacity-capacity utilization)*implicit step, normal capacity utilization) ~~|\n"
        "FINAL TIME = 10 ~~|\nINITIAL TIME = 0 ~~|\nTIME STEP = 1 ~~|\nSAVEPER = TIME STEP ~~|\n"),
        document, &error, &warnings), qPrintable(error));
    const SimulationCompileResult compiled = compileSimulation(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
    }
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QVERIFY(run.issues().isEmpty());
    const QVector<double> actual = run.series("capacity_utilization");
    QCOMPARE(actual.size(), 11);
    for (int index = 0; index < actual.size(); ++index) {
        const double expected = expectedVensimFixedPoint(index);
        QVERIFY2(std::abs(actual[index] - expected) < 1e-6,
            qPrintable(QStringLiteral("time=%1 actual=%2 expected=%3").arg(index).arg(actual[index]).arg(expected)));
    }
}

} // namespace

QObject *createTestSimultaneous()
{
    return new TestSimultaneous;
}
#include "TestSimultaneous.moc"
