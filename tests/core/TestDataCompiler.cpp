#include <core/Document.h>
#include <core/MissingValue.h>
#include <core/simulation/Simulation.h>

#include <QtTest>

#include <cmath>

using namespace qds::core;

namespace {

EntityId addRaw(Document &document, const QString &name, const QVector<double> &times, const QVector<double> &values,
    DataInterpolationMode mode = DataInterpolationMode::Interpolate)
{
    const EntityId id = document.createVariable(ElementKind::Data);
    document.rename(id, name);
    QVector<Value> samples;
    for (const double value : values)
        samples.push_back(value);
    const auto series = DataSeries::create(times, samples);
    if (!series)
        return 0;
    return document.setRawSeries(id, *series) && document.setDataInterpolationMode(id, mode) ? id : 0;
}

EntityId addDerived(Document &document, const QString &name, const QString &equation)
{
    const EntityId id = document.createVariable(ElementKind::Data);
    document.rename(id, name);
    return document.setEquation(id, equation) ? id : 0;
}

SimulationRun runDocument(const Document &document)
{
    const SimulationCompileResult compiled = compileSimulation(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
    }
    if (!compiled.plan)
        qFatal("Unexpected Data compilation failure");
    return SimulationRunner(*compiled.plan).run();
}

class TestDataCompiler : public QObject
{
    Q_OBJECT

private slots:
    void ordinaryAndDependencies();
    void missingAndSpecialFunctions();
    void arrays();
    void diagnostics();
};

void TestDataCompiler::ordinaryAndDependencies()
{
    Document document;
    QVERIFY(addRaw(document, "a", {0.0, 1.0, 2.0}, {1.0, 2.0, 4.0}));
    QVERIFY(addRaw(document, "b", {0.0, 0.5, 2.0}, {10.0, 20.0, 40.0}));
    QVERIFY(addDerived(document, "intermediate", "a + 1"));
    QVERIFY(addDerived(document, "result", "intermediate + b * 2"));
    document.setSimulationSettings({0.0, 2.0, 0.5, 0.5});
    const SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<double> expected {22.0, 42.5,
        3.0 + 2.0 * (20.0 + (40.0 - 20.0) * (1.0 - 0.5) / 1.5),
        4.0 + 2.0 * (20.0 + (40.0 - 20.0) * (1.5 - 0.5) / 1.5), 85.0};
    const QVector<double> actual = run.series("result");
    QCOMPARE(actual.size(), expected.size());
    for (int index = 0; index < actual.size(); ++index)
        QVERIFY2(std::abs(actual[index] - expected[index]) < 1e-9,
            qPrintable(QStringLiteral("actual=%1 expected=%2").arg(actual[index]).arg(expected[index])));
}

void TestDataCompiler::missingAndSpecialFunctions()
{
    Document document;
    QVERIFY(addRaw(document, "a", {0.0, 1.0, 2.0, 3.0}, {1.0, missingValue(), 3.0, missingValue()},
        DataInterpolationMode::Raw));
    QVERIFY(addRaw(document, "b", {0.0, 1.0, 2.0, 3.0}, {10.0, 20.0, missingValue(), missingValue()},
        DataInterpolationMode::Raw));
    QVERIFY(addDerived(document, "ordinary_missing", "a + b"));
    QVERIFY(addDerived(document, "filled", "X_IF_MISSING(a + b, 0)"));
    QVERIFY(addDerived(document, "single", "X_IF_MISSING(a, 99)"));
    QVERIFY(addDerived(document, "shifted", "TIME_SHIFT(a, 1)"));
    QVERIFY(addDerived(document, "cumulative", "CUMULATE(b)"));
    QVERIFY(addDerived(document, "final", "CUMULATEF(b)"));
    for (const ModelElement &element : document.model().elements()) {
        if (element.kind() == ElementKind::Data && element.formula().root())
            QVERIFY(document.setDataInterpolationMode(element.id(), DataInterpolationMode::Raw));
    }
    document.setSimulationSettings({0.0, 3.0, 1.0, 1.0});
    const SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("ordinary_missing"), (QVector<double> {11.0, missingValue(), missingValue(), missingValue()}));
    QCOMPARE(run.series("filled"), (QVector<double> {11.0, 20.0, 3.0, missingValue()}));
    QCOMPARE(run.series("single"), (QVector<double> {1.0, missingValue(), 3.0, missingValue()}));
    QCOMPARE(run.series("shifted"), (QVector<double> {missingValue(), 3.0, missingValue(), missingValue()}));
    QCOMPARE(run.series("cumulative"), (QVector<double> {10.0, 30.0, missingValue(), missingValue()}));
    QCOMPARE(run.series("final"), (QVector<double> {missingValue(), 30.0, missingValue(), missingValue()}));
}

void TestDataCompiler::arrays()
{
    Document document;
    QVERIFY(document.defineDimension("N", 2));
    const EntityId input = document.createVariable(ElementKind::Data);
    document.rename(input, "input");
    document.setDimensions(input, {"N"});
    const auto series = DataSeries::create({0.0, 1.0}, {
        Value(ArrayValue {{"n"}, {2}, {1.0, 2.0}}), Value(ArrayValue {{"n"}, {2}, {3.0, 4.0}})});
    QVERIFY(series);
    QVERIFY(document.setRawSeries(input, *series));
    const EntityId output = document.createVariable(ElementKind::Data);
    document.rename(output, "output");
    document.setDimensions(output, {"N"});
    document.setEquation(output, "input * 2");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.arraySeries("output")[0].values(), (QVector<double> {2.0, 4.0}));
    QCOMPARE(run.arraySeries("output")[1].values(), (QVector<double> {6.0, 8.0}));

    const EntityId elements = document.createVariable(ElementKind::Data);
    document.rename(elements, "elements");
    document.setDimensions(elements, {"N"});
    QVERIFY(document.setElementEquation(elements, {0}, "input[1] + 10"));
    QVERIFY(document.setElementEquation(elements, {1}, "input[2] + 20"));
    run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.arraySeries("elements")[0].values(), (QVector<double> {11.0, 22.0}));
    QCOMPARE(run.arraySeries("elements")[1].values(), (QVector<double> {13.0, 24.0}));
}

void TestDataCompiler::diagnostics()
{
    Document cycle;
    QVERIFY(addDerived(cycle, "a", "b + 1"));
    QVERIFY(addDerived(cycle, "b", "a + 1"));
    SimulationCompileResult result = compileSimulation(cycle);
    QVERIFY(!result.plan);
    QVERIFY(std::any_of(result.issues.begin(), result.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "cyclic-data-dependency";
    }));

    Document invalid;
    const EntityId dynamic = invalid.createVariable(ElementKind::Variable);
    invalid.rename(dynamic, "dynamic");
    invalid.setEquation(dynamic, "TIME");
    QVERIFY(addDerived(invalid, "result", "dynamic"));
    result = compileSimulation(invalid);
    QVERIFY(!result.plan);
    QVERIFY(std::any_of(result.issues.begin(), result.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-data-reference";
    }));

    Document time;
    QVERIFY(addDerived(time, "result", "TIME"));
    result = compileSimulation(time);
    QVERIFY(!result.plan);
    QVERIFY(std::any_of(result.issues.begin(), result.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-data-reference";
    }));

    Document placement;
    QVERIFY(addDerived(placement, "result", "X_IF_MISSING(1, 0) + 1"));
    result = compileSimulation(placement);
    QVERIFY(!result.plan);
    QVERIFY(std::any_of(result.issues.begin(), result.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-data-placement";
    }));

    Document external;
    QVERIFY(external.defineDimension("N", 2));
    const EntityId externalInput = external.createVariable(ElementKind::Data);
    external.rename(externalInput, "input");
    external.setDimensions(externalInput, {"N"});
    external.setEquation(externalInput, "GET_DIRECT_DATA('input.csv', '', '1', 'B2')");
    external.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    QHash<EntityId, DataSeries> externalSeries;
    const auto wrongLayout = DataSeries::create({0.0}, {Value(ArrayValue {{"m"}, {2}, {1.0, 2.0}})});
    QVERIFY(wrongLayout);
    externalSeries.insert(externalInput, *wrongLayout);
    result = compileSimulation(external, 0, &externalSeries);
    QVERIFY(!result.plan);
    QVERIFY(std::any_of(result.issues.begin(), result.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-external-data-layout";
    }));
    const auto scalarLayout = DataSeries::create({0.0}, {1.0});
    QVERIFY(scalarLayout);
    externalSeries.insert(externalInput, *scalarLayout);
    result = compileSimulation(external, 0, &externalSeries);
    QVERIFY(!result.plan);
    QVERIFY(std::any_of(result.issues.begin(), result.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "invalid-external-data-layout";
    }));
    const auto validLayout = DataSeries::create({0.0}, {Value(ArrayValue {{"n"}, {2}, {1.0, 2.0}})});
    QVERIFY(validLayout);
    externalSeries.insert(externalInput, *validLayout);
    result = compileSimulation(external, 0, &externalSeries);
    QVERIFY(result.plan);
    const SimulationRun externalRun = SimulationRunner(*result.plan).run();
    QCOMPARE(externalRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(externalRun.arraySeries("input").at(0).values(), (QVector<double> {1.0, 2.0}));
}

} // namespace

QObject *createTestDataCompiler()
{
    return new TestDataCompiler;
}
#include "TestDataCompiler.moc"
