#include <core/simulation/Simulation.h>
#include <io/MdlFile.h>
#include <io/DocumentFile.h>

#include "../profile/IrrProfile.h"

#include <QtTest>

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

Document irrDocument(const QString &stream, const QString &initial = QStringLiteral("-100"),
    const QString &fiscal = QStringLiteral("1"), const QString &initialTime = QStringLiteral("0"))
{
    Document document;
    addVariable(document, "stream", stream);
    addVariable(document, "fiscal", fiscal);
    addVariable(document, "initial_amount", initial);
    addVariable(document, "initial_time", initialTime);
    addVariable(document, "irr", "INTERNAL_RATE_OF_RETURN(stream,fiscal,initial_amount,initial_time)");
    return document;
}

SimulationCompileResult compile(Document &document)
{
    return compileSimulation(document);
}

SimulationRun runDocument(Document &document, double stop = 2.0, double dt = 1.0,
    IntegrationMethod method = IntegrationMethod::Euler)
{
    document.setSimulationSettings({0.0, stop, dt, dt, method});
    const SimulationCompileResult compiled = compile(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
        qFatal("Unexpected IRR compilation failure");
    }
    return SimulationRunner(*compiled.plan).run();
}

bool hasIssue(const SimulationCompileResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

class TestIrr : public QObject
{
    Q_OBJECT

private slots:
    void analyticRoots();
    void missingResults();
    void arraysMacroAndIntegration();
    void diagnosticsAndPersistence();
};

void TestIrr::analyticRoots()
{
    Document onePeriod = irrDocument(QStringLiteral("IF TIME < 1 THEN 120 ELSE 0"));
    const SimulationRun oneRun = runDocument(onePeriod);
    QCOMPARE(oneRun.status(), SimulationRunStatus::Completed);
    for (const double value : oneRun.series("irr"))
        QVERIFY(std::abs(value - 0.2) < 1e-8);

    Document negative = irrDocument(QStringLiteral("IF TIME < 1 THEN -50 ELSE 0"), QStringLiteral("100"));
    const SimulationRun negativeRun = runDocument(negative);
    QCOMPARE(negativeRun.status(), SimulationRunStatus::Completed);
    for (const double value : negativeRun.series("irr"))
        QVERIFY(std::abs(value + 0.5) < 1e-8);

    Document zero = irrDocument(QStringLiteral("IF TIME < 1 THEN 100 ELSE 0"));
    const SimulationRun zeroRun = runDocument(zero);
    QCOMPARE(zeroRun.status(), SimulationRunStatus::Completed);
    for (const double value : zeroRun.series("irr"))
        QVERIFY(std::abs(value) < 1e-10);

    Document twoPeriods = irrDocument(QStringLiteral("121*STEP(1,1)-121*STEP(1,2)"));
    const SimulationRun twoRun = runDocument(twoPeriods, 2.0, 1.0);
    QCOMPARE(twoRun.status(), SimulationRunStatus::Completed);
    QVERIFY(isMissingValue(twoRun.series("irr")[0]));
    QVERIFY(std::abs(twoRun.series("irr")[1] - 0.1) < 1e-8);
    QVERIFY(std::abs(twoRun.series("irr")[2] - 0.1) < 1e-8);
}

void TestIrr::missingResults()
{
    for (const QString &stream : {QStringLiteral("0"), QStringLiteral("100"), QStringLiteral("-100")}) {
        Document document = irrDocument(stream, QStringLiteral("0"));
        const SimulationRun run = runDocument(document, 0.0, 1.0);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QVERIFY(isMissingValue(run.series("irr").front()));
    }

    Document tooLarge = irrDocument(QStringLiteral("IF TIME < 1 THEN 500 ELSE 0"));
    const SimulationRun largeRun = runDocument(tooLarge, 0.0, 1.0);
    QCOMPARE(largeRun.status(), SimulationRunStatus::Completed);
    QVERIFY(isMissingValue(largeRun.series("irr").front()));
}

void TestIrr::arraysMacroAndIntegration()
{
    Document array;
    array.defineDimension("N", 2);
    const EntityId stream = addVariable(array, "stream", "120,110");
    array.setDimensions(stream, {"N"});
    const EntityId initial = addVariable(array, "initial_amount", "-100,-100");
    array.setDimensions(initial, {"N"});
    const EntityId irr = addVariable(array, "irr", "INTERNAL_RATE_OF_RETURN(stream,1,initial_amount,0)");
    array.setDimensions(irr, {"N"});
    const SimulationRun arrayRun = runDocument(array, 0.0, 1.0);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    const QVector<double> values = arrayRun.arraySeries("irr").front().values();
    QVERIFY(std::abs(values[0] - 0.2) < 1e-8);
    QVERIFY(std::abs(values[1] - 0.1) < 1e-8);

    Document macro;
    MacroDefinitionData definition;
    definition.displayName = "Return";
    definition.parameters = {{"input", {}}, {"initial", {}}};
    definition.equations = {{"Return", "INTERNAL_RATE_OF_RETURN(input,1,initial,0)"}};
    QVERIFY(macro.defineMacro(definition));
    addVariable(macro, "result", "Return(120,-100)");
    const SimulationRun macroRun = runDocument(macro, 0.0, 1.0);
    QCOMPARE(macroRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(macroRun.series("result").front() - 0.2) < 1e-8);

    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        Document document = irrDocument(QStringLiteral("IF TIME < 1 THEN 120 ELSE 0"));
        qds_irr_profile::reset();
        const SimulationRun run = runDocument(document, 2.0, 1.0, method);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(qds_irr_profile::solves, quint64 {4});
        for (const double value : run.series("irr"))
            QVERIFY(std::abs(value - 0.2) < 1e-8);
        if (method == IntegrationMethod::RungeKutta4)
            QVERIFY(qds_irr_profile::evaluations > qds_irr_profile::solves);
    }

    Document crossing = irrDocument(QStringLiteral("121*STEP(1,1)-121*STEP(1,2)"));
    const SimulationRun crossingRun = runDocument(crossing, 1.0, 1.0);
    QVERIFY(isMissingValue(crossingRun.series("irr")[0]));
    QVERIFY(std::abs(crossingRun.series("irr")[1] - 0.1) < 1e-8);

    Document minimumFiscal = irrDocument(QStringLiteral("120"), QStringLiteral("-100"), QStringLiteral("0.5"));
    const SimulationRun minimumRun = runDocument(minimumFiscal, 0.0, 1.0);
    QVERIFY(std::abs(minimumRun.series("irr").front() - 0.2) < 1e-8);

    Document fixedInitial = irrDocument(QStringLiteral("IF TIME < 1 THEN 120 ELSE 0"), QStringLiteral("IF TIME = 0 THEN -100 ELSE 0"));
    const SimulationRun fixedRun = runDocument(fixedInitial, 1.0, 1.0);
    for (const double value : fixedRun.series("irr"))
        QVERIFY(std::abs(value - 0.2) < 1e-8);
}

void TestIrr::diagnosticsAndPersistence()
{
    Document nonRoot = irrDocument(QStringLiteral("120"));
    nonRoot.setEquation(nonRoot.findByName("irr")->id(),
        "INTERNAL_RATE_OF_RETURN(stream,fiscal,initial_amount,initial_time)+1");
    QVERIFY(hasIssue(compile(nonRoot), "invalid-irr-placement"));

    Document invalidFiscal = irrDocument(QStringLiteral("120"), QStringLiteral("-100"), QStringLiteral("0"));
    QCOMPARE(runDocument(invalidFiscal, 0.0, 1.0).status(), SimulationRunStatus::Failed);

    Document document = irrDocument(QStringLiteral("120"));
    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationCompileResult compiled = compile(document);
    QVERIFY(compiled.plan);
    const SimulationRun first = SimulationRunner(*compiled.plan).run();
    const SimulationRun second = SimulationRunner(*compiled.plan).run();
    QCOMPARE(first.series("irr"), second.series("irr"));

    QString error;
    const QByteArray xml = qds::io::DocumentFile::toXml(document, {}, &error);
    QVERIFY(!xml.isEmpty());
    Document restored;
    qds::io::Workspace workspace;
    QVERIFY2(qds::io::DocumentFile::fromXml(xml, restored, workspace, &error), qPrintable(error));
    const SimulationCompileResult restoredCompiled = compile(restored);
    QVERIFY(restoredCompiled.plan);
    QCOMPARE(SimulationRunner(*restoredCompiled.plan).run().series("irr"), first.series("irr"));

    Document imported;
    QVector<ModelIssue> warnings;
    QVERIFY2(MdlFile::importText(QStringLiteral(
        "stream = 120 ~~|\n"
        "irr = INTERNAL RATE OF RETURN(stream,1,-100,0) ~~|\n"
        "FINAL TIME = 0 ~~|\nINITIAL TIME = 0 ~~|\nTIME STEP = 1 ~~|\nSAVEPER = 1 ~~|\n"),
        imported, &error, &warnings), qPrintable(error));
    const SimulationCompileResult importedCompiled = compile(imported);
    QVERIFY(importedCompiled.plan);
    const SimulationRun importedRun = SimulationRunner(*importedCompiled.plan).run();
    QVERIFY(std::abs(importedRun.series("irr").front() - 0.2) < 1e-8);
}

} // namespace

QObject *createTestIrr()
{
    return new TestIrr;
}
#include "TestIrr.moc"
