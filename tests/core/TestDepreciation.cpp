#include <core/simulation/Simulation.h>
#include <io/MdlFile.h>
#include <io/DocumentFile.h>

#include "../profile/DepreciationProfile.h"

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

SimulationCompileResult compile(Document &document)
{
    return compileSimulation(document);
}

SimulationRun runDocument(Document &document, double stop = 72.0, double dt = 12.0,
    IntegrationMethod method = IntegrationMethod::Euler)
{
    document.setSimulationSettings({0.0, stop, dt, dt, method});
    const SimulationCompileResult compiled = compile(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
        qFatal("Unexpected DEPRECIATE compilation failure");
    }
    return SimulationRunner(*compiled.plan).run();
}

bool hasIssue(const SimulationCompileResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

Document straightlineDocument(const QString &stream = QStringLiteral("1"), const QString &initial = QStringLiteral("0"))
{
    Document document;
    addVariable(document, "stream", stream);
    addVariable(document, "dtime", "60");
    addVariable(document, "fisc", "12");
    addVariable(document, "initial_stream", initial);
    addVariable(document, "depr", "DEPRECIATE_STRAIGHTLINE(stream,dtime,fisc,initial_stream)");
    return document;
}

Document scheduleDocument(const QString &stream = QStringLiteral("1"), bool equilibrium = false,
    const QString &scheduleValues = QStringLiteral("0.4,0.15,0.15,0.15,0.15"), double fiscalStart = 0.0)
{
    Document document;
    document.defineDimension("Syear", {"y1", "y2", "y3", "y4", "y5"});
    addVariable(document, "stream", stream);
    const EntityId schedule = addVariable(document, "schedule", scheduleValues);
    document.setDimensions(schedule, {"Syear"});
    const EntityId initial = addVariable(document, "initial_assets",
        equilibrium ? "7.2,5.4,3.6,1.8,0" : "0,0,0,0,0");
    document.setDimensions(initial, {"Syear"});
    addVariable(document, "dtime", "60");
    addVariable(document, "fs", QString::number(fiscalStart));
    addVariable(document, "depr", "DEPRECIATE_BY_SCHEDULE(stream,schedule[1],initial_assets[1],dtime,fs)");
    return document;
}

class TestDepreciation : public QObject
{
    Q_OBJECT

private slots:
    void straightline();
    void schedule();
    void arraysMacroAndIntegration();
    void diagnostics();
    void mdlImport();
};

void TestDepreciation::straightline()
{
    Document growing = straightlineDocument();
    const SimulationRun growingRun = runDocument(growing);
    QCOMPARE(growingRun.status(), SimulationRunStatus::Completed);
    const QVector<double> expected {0.2, 0.4, 0.6, 0.8, 1.0, 1.0, 1.0};
    QCOMPARE(growingRun.series("depr").size(), expected.size());
    for (int index = 0; index < expected.size(); ++index)
        QVERIFY(std::abs(growingRun.series("depr")[index] - expected[index]) < 1e-9);

    Document steady = straightlineDocument(QStringLiteral("1"), QStringLiteral("1"));
    const SimulationRun steadyRun = runDocument(steady);
    QCOMPARE(steadyRun.status(), SimulationRunStatus::Completed);
    for (const double value : steadyRun.series("depr"))
        QVERIFY(std::abs(value - 1.0) < 1e-9);

    Document pulse = straightlineDocument(QStringLiteral("IF TIME < 12 THEN 1 ELSE 0"));
    const SimulationRun pulseRun = runDocument(pulse);
    QCOMPARE(pulseRun.status(), SimulationRunStatus::Completed);
    for (int index = 0; index < pulseRun.series("depr").size(); ++index) {
        const double expectedValue = index < 5 ? 0.2 : 0.0;
        QVERIFY(std::abs(pulseRun.series("depr")[index] - expectedValue) < 1e-9);
    }

    Document adjusted = straightlineDocument();
    adjusted.setEquation(adjusted.findByName("dtime")->id(), "50");
    const SimulationRun adjustedRun = runDocument(adjusted, 25.0, 12.5);
    QCOMPARE(adjustedRun.status(), SimulationRunStatus::Completed);
    const QVector<double> adjustedExpected {0.25, 0.5, 0.75};
    for (int index = 0; index < adjustedExpected.size(); ++index)
        QVERIFY(std::abs(adjustedRun.series("depr")[index] - adjustedExpected[index]) < 1e-9);
}

void TestDepreciation::schedule()
{
    Document growing = scheduleDocument();
    const SimulationRun growingRun = runDocument(growing);
    QCOMPARE(growingRun.status(), SimulationRunStatus::Completed);
    const QVector<double> expected {0.4, 0.55, 0.7, 0.85, 1.0, 1.0, 1.0};
    for (int index = 0; index < expected.size(); ++index)
        QVERIFY(std::abs(growingRun.series("depr")[index] - expected[index]) < 1e-9);

    Document steady = scheduleDocument(QStringLiteral("1"), true,
        QStringLiteral("40,15,15,15,15"));
    const SimulationRun steadyRun = runDocument(steady);
    QCOMPARE(steadyRun.status(), SimulationRunStatus::Completed);
    for (const double value : steadyRun.series("depr"))
        QVERIFY(std::abs(value - 1.0) < 1e-9);

    Document pulse = scheduleDocument(QStringLiteral("IF TIME < 12 THEN 1 ELSE 0"));
    const SimulationRun pulseRun = runDocument(pulse);
    QCOMPARE(pulseRun.status(), SimulationRunStatus::Completed);
    const QVector<double> pulseExpected {0.4, 0.15, 0.15, 0.15, 0.15, 0.0, 0.0};
    for (int index = 0; index < pulseExpected.size(); ++index)
        QVERIFY(std::abs(pulseRun.series("depr")[index] - pulseExpected[index]) < 1e-9);

    Document scalarZero = scheduleDocument();
    addVariable(scalarZero, "zero", "0");
    scalarZero.setEquation(scalarZero.findByName("depr")->id(),
        "DEPRECIATE_BY_SCHEDULE(stream,schedule[1],zero,dtime,fs)");
    const SimulationRun scalarZeroRun = runDocument(scalarZero, 12.0, 12.0);
    QCOMPARE(scalarZeroRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(scalarZeroRun.series("depr")[0] - 0.4) < 1e-9);
    QVERIFY(std::abs(scalarZeroRun.series("depr")[1] - 0.55) < 1e-9);

    Document aligned = scheduleDocument(QStringLiteral("1"), false, QStringLiteral("0.4,0.15,0.15,0.15,0.15"), 0.0);
    Document offset = scheduleDocument(QStringLiteral("1"), false, QStringLiteral("0.4,0.15,0.15,0.15,0.15"), 6.0);
    const SimulationRun alignedRun = runDocument(aligned, 6.0, 6.0);
    const SimulationRun offsetRun = runDocument(offset, 6.0, 6.0);
    QVERIFY(std::abs(alignedRun.series("depr").back() - 0.4) < 1e-9);
    QVERIFY(std::abs(offsetRun.series("depr").back() - 0.475) < 1e-9);
}

void TestDepreciation::arraysMacroAndIntegration()
{
    Document array;
    array.defineDimension("M", 2);
    const EntityId stream = addVariable(array, "stream", "1,2");
    array.setDimensions(stream, {"M"});
    const EntityId depr = addVariable(array, "depr", "DEPRECIATE_STRAIGHTLINE(stream,60,12,0)");
    array.setDimensions(depr, {"M"});
    const SimulationRun arrayRun = runDocument(array, 12.0, 12.0);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(arrayRun.arraySeries("depr")[0].values()[0] - 0.2) < 1e-9);
    QVERIFY(std::abs(arrayRun.arraySeries("depr")[0].values()[1] - 0.4) < 1e-9);
    QVERIFY(std::abs(arrayRun.arraySeries("depr")[1].values()[0] - 0.4) < 1e-9);
    QVERIFY(std::abs(arrayRun.arraySeries("depr")[1].values()[1] - 0.8) < 1e-9);

    Document macro;
    MacroDefinitionData definition;
    definition.displayName = "Straight";
    definition.parameters = {{"input", {}}};
    definition.equations = {{"Straight", "DEPRECIATE_STRAIGHTLINE(input,60,12,0)"}};
    QVERIFY(macro.defineMacro(definition));
    addVariable(macro, "result", "Straight(1)");
    const SimulationRun macroRun = runDocument(macro, 0.0, 12.0);
    QCOMPARE(macroRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(macroRun.series("result").front() - 0.2) < 1e-9);

    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        Document document = straightlineDocument();
        qds_depreciation_profile::reset();
        const SimulationRun run = runDocument(document, 72.0, 12.0, method);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(qds_depreciation_profile::rollovers, quint64 {6});
        QCOMPARE(qds_depreciation_profile::initializations, quint64 {1});
        QCOMPARE(qds_depreciation_profile::inputSamples, quint64 {8});
    }

    Document multi = straightlineDocument();
    multi.setSimulationSettings({0.0, 24.0, 12.0, 12.0});
    const SimulationCompileResult compiled = compile(multi);
    QVERIFY(compiled.plan);
    const SimulationRun first = SimulationRunner(*compiled.plan).run();
    const SimulationRun second = SimulationRunner(*compiled.plan).run();
    QCOMPARE(first.series("depr"), second.series("depr"));

    Document crossing = straightlineDocument();
    const SimulationRun crossingRun = runDocument(crossing, 30.0, 30.0);
    QCOMPARE(crossingRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(crossingRun.series("depr").back() - 0.6) < 1e-9);

    Document shortStep = straightlineDocument();
    const SimulationRun shortRun = runDocument(shortStep, 17.0, 10.0);
    QCOMPARE(shortRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(shortRun.series("depr").back() - 0.4) < 1e-9);
}

void TestDepreciation::diagnostics()
{
    Document nonRoot = straightlineDocument();
    const EntityId output = nonRoot.findByName("depr")->id();
    nonRoot.setEquation(output, "DEPRECIATE_STRAIGHTLINE(stream,dtime,fisc,initial_stream)+1");
    QVERIFY(hasIssue(compile(nonRoot), "invalid-depreciation-placement"));

    Document invalidTime = straightlineDocument();
    invalidTime.setEquation(invalidTime.findByName("fisc")->id(), "0");
    QCOMPARE(runDocument(invalidTime).status(), SimulationRunStatus::Failed);

    Document negative = scheduleDocument(QStringLiteral("1"), false, QStringLiteral("1,-1,0,0,0"));
    QCOMPARE(runDocument(negative).status(), SimulationRunStatus::Failed);

    Document zero = scheduleDocument(QStringLiteral("1"), false, QStringLiteral("0,0,0,0,0"));
    QCOMPARE(runDocument(zero).status(), SimulationRunStatus::Failed);

    Document scalarInitial = scheduleDocument();
    scalarInitial.setEquation(scalarInitial.findByName("depr")->id(),
        "DEPRECIATE_BY_SCHEDULE(stream,schedule[1],initial_zero,dtime,fs)");
    addVariable(scalarInitial, "initial_zero", "1");
    QCOMPARE(runDocument(scalarInitial).status(), SimulationRunStatus::Failed);

    Document literal = scheduleDocument();
    literal.setEquation(literal.findByName("depr")->id(),
        "DEPRECIATE_BY_SCHEDULE(stream,schedule[1],0,dtime,fs)");
    QVERIFY(hasIssue(compile(literal), "invalid-depreciation-schedule"));

    Document nonFirst = scheduleDocument();
    nonFirst.setEquation(nonFirst.findByName("depr")->id(),
        "DEPRECIATE_BY_SCHEDULE(stream,schedule[2],initial_assets[1],dtime,fs)");
    QVERIFY(hasIssue(compile(nonFirst), "invalid-depreciation-schedule"));
}

void TestDepreciation::mdlImport()
{
    Document document;
    QString error;
    QVector<ModelIssue> warnings;
    QVERIFY2(MdlFile::importText(QStringLiteral(
        "invest = 1 ~~|\n"
        "initial_stream = 0 ~~|\n"
        "depr = DEPRECIATE STRAIGHTLINE(invest,60,12,initial_stream) ~~|\n"
        "FINAL TIME = 24 ~~|\nINITIAL TIME = 0 ~~|\nTIME STEP = 12 ~~|\nSAVEPER = 12 ~~|\n"),
        document, &error, &warnings), qPrintable(error));
    const SimulationCompileResult compiled = compile(document);
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<double> expected {0.2, 0.4, 0.6};
    for (int index = 0; index < expected.size(); ++index)
        QVERIFY(std::abs(run.series("depr")[index] - expected[index]) < 1e-9);

    const QByteArray xml = qds::io::DocumentFile::toXml(document, {}, &error);
    QVERIFY2(!xml.isEmpty(), qPrintable(error));
    Document restored;
    qds::io::Workspace workspace;
    QVERIFY2(qds::io::DocumentFile::fromXml(xml, restored, workspace, &error), qPrintable(error));
    const SimulationCompileResult restoredCompiled = compile(restored);
    QVERIFY(restoredCompiled.plan);
    const SimulationRun restoredRun = SimulationRunner(*restoredCompiled.plan).run();
    QCOMPARE(restoredRun.series("depr"), run.series("depr"));

    Document scheduled;
    QVERIFY2(MdlFile::importText(QStringLiteral(
        "Syear: y1,y2,y3,y4,y5 ~~|\n"
        "stream = 1 ~~|\n"
        "schedule[Syear] = 0.4,0.15,0.15,0.15,0.15 ~~|\n"
        "assets[Syear] = 0,0,0,0,0 ~~|\n"
        "depr = DEPRECIATE BY SCHEDULE(stream,schedule[y1],assets[y1],60,0) ~~|\n"
        "FINAL TIME = 12 ~~|\nINITIAL TIME = 0 ~~|\nTIME STEP = 12 ~~|\nSAVEPER = 12 ~~|\n"),
        scheduled, &error, &warnings), qPrintable(error));
    const SimulationCompileResult scheduledCompiled = compile(scheduled);
    if (!scheduledCompiled.plan) {
        for (const ModelIssue &issue : scheduledCompiled.issues)
            qWarning() << issue.code << issue.message;
    }
    QVERIFY(scheduledCompiled.plan);
    const SimulationRun scheduledRun = SimulationRunner(*scheduledCompiled.plan).run();
    QCOMPARE(scheduledRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(scheduledRun.series("depr")[0] - 0.4) < 1e-9);
    QVERIFY(std::abs(scheduledRun.series("depr")[1] - 0.55) < 1e-9);
}

} // namespace

QObject *createTestDepreciation()
{
    return new TestDepreciation;
}
#include "TestDepreciation.moc"
