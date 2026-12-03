#include <core/MissingValue.h>
#include <core/simulation/Simulation.h>

#include <QtTest>

#include <algorithm>
#include <cmath>

using namespace qds::core;

namespace {

EntityId addData(Document &document, const QString &name, const QVector<double> &times = {},
    const QVector<double> &values = {})
{
    const EntityId id = document.createVariable(ElementKind::Data);
    document.rename(id, name);
    QVector<Value> samples;
    samples.reserve(values.size());
    for (const double value : values)
        samples.push_back(value);
    const auto series = DataSeries::create(times, samples);
    if (!series || !document.setRawSeries(id, *series))
        return 0;
    return id;
}

EntityId addVariable(Document &document, const QString &name, const QString &equation,
    ElementKind kind = ElementKind::Variable)
{
    const EntityId id = document.createVariable(kind);
    document.rename(id, name);
    return document.setEquation(id, equation) ? id : 0;
}

SimulationCompileResult compile(Document &document)
{
    document.setSimulationSettings({0.0, 6.0, 1.0, 1.0});
    SimulationCompileResult result = compileSimulation(document);
    if (!result.plan) {
        for (const ModelIssue &issue : result.issues)
            qWarning() << issue.entityId << issue.code << issue.message;
    }
    return result;
}

SimulationRun runDocument(Document &document)
{
    SimulationCompileResult compiled = compile(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
        qFatal("Unexpected GET DATA compilation failure");
    }
    return SimulationRunner(*compiled.plan).run();
}

bool hasIssue(const SimulationCompileResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

void expectNear(double actual, double expected)
{
    QVERIFY2(std::abs(actual - expected) < 1e-9,
        qPrintable(QStringLiteral("actual=%1 expected=%2").arg(actual).arg(expected)));
}

void expectArrayValues(const SimulationRun &run, const QString &name, const QVector<double> &expected)
{
    const QVector<ArrayValue> samples = run.arraySeries(name);
    QVERIFY(!samples.isEmpty());
    QCOMPARE(samples.first().values(), expected);
}

void addOrdinaryQueries(Document &document, const QString &data = QStringLiteral("samples"))
{
    addVariable(document, "at_exact", "GET_DATA_AT_TIME(" + data + ", 2)");
    addVariable(document, "at_missing", "GET_DATA_AT_TIME(" + data + ", 3)");
    addVariable(document, "at_na_sample", "GET_DATA_AT_TIME(" + data + ", 1)");
    addVariable(document, "at_na_time", "GET_DATA_AT_TIME(" + data + ", :NA:)");
    addVariable(document, "between", "GET_DATA_BETWEEN_TIMES(" + data + ", 3, 0)");
    addVariable(document, "between_na", "GET_DATA_BETWEEN_TIMES(" + data + ", 1, 0)");
    addVariable(document, "backward", "GET_DATA_BETWEEN_TIMES(" + data + ", 1, -1)");
    addVariable(document, "forward", "GET_DATA_BETWEEN_TIMES(" + data + ", 1, 1)");
    addVariable(document, "before", "GET_DATA_BETWEEN_TIMES(" + data + ", -1, 0)");
    addVariable(document, "after", "GET_DATA_BETWEEN_TIMES(" + data + ", 7, 0)");
}

class TestDataQueries : public QObject
{
    Q_OBJECT

private slots:
    void atTimeAndBetweenTimes();
    void arrayAtTimeAndBetweenTimes();
    void statisticsAndMetadata();
    void derivedInitialAndDynamic();
    void emptyNonDataAndRunIsolation();
    void diagnostics();
};

void TestDataQueries::atTimeAndBetweenTimes()
{
    Document document;
    const EntityId samples = addData(document, "samples", {0.0, 1.0, 2.0, 4.0, 6.0},
        {1.0, missingValue(), 3.0, 5.0, 7.0});
    QVERIFY(samples);
    addOrdinaryQueries(document);
    const EntityId at = document.findByName("at_exact")->id();
    const SimulationCompileResult compiled = compile(document);
    QVERIFY(compiled.plan);
    QCOMPARE(compiled.plan->references(at), QVector<EntityId> {samples});
    SimulationRunner runner(*compiled.plan);
    const SimulationRun run = runner.run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("at_exact").first(), 3.0);
    QCOMPARE(run.series("at_missing").first(), missingValue());
    QCOMPARE(run.series("at_na_sample").first(), missingValue());
    QCOMPARE(run.series("at_na_time").first(), 1.0);
    QCOMPARE(run.series("between").first(), 4.0);
    QCOMPARE(run.series("between_na").first(), 2.0);
    QCOMPARE(run.series("backward").first(), 1.0);
    QCOMPARE(run.series("forward").first(), 3.0);
    QCOMPARE(run.series("before").first(), missingValue());
    QCOMPARE(run.series("after").first(), missingValue());
}

void TestDataQueries::arrayAtTimeAndBetweenTimes()
{
    Document document;
    QVERIFY(document.defineDimension("N", 2));
    const EntityId input = document.createVariable(ElementKind::Data);
    document.rename(input, "samples");
    document.setDimensions(input, {"N"});
    const auto series = DataSeries::create({0.0, 1.0, 2.0, 4.0}, {
        Value(ArrayValue {{"n"}, {2}, {1.0, 10.0}}),
        Value(ArrayValue {{"n"}, {2}, {missingValue(), 20.0}}),
        Value(ArrayValue {{"n"}, {2}, {3.0, missingValue()}}),
        Value(ArrayValue {{"n"}, {2}, {5.0, 40.0}})});
    QVERIFY(series);
    QVERIFY(document.setRawSeries(input, *series));
    const auto addQuery = [&document](const QString &name, const QString &equation) {
        const EntityId id = addVariable(document, name, equation);
        document.setDimensions(id, {"N"});
    };
    addQuery("at_exact", "GET_DATA_AT_TIME(samples, 2)");
    addQuery("at_missing", "GET_DATA_AT_TIME(samples, 3)");
    addQuery("at_na_time", "GET_DATA_AT_TIME(samples, :NA:)");
    addQuery("between_na", "GET_DATA_BETWEEN_TIMES(samples, 1, 0)");
    addQuery("between", "GET_DATA_BETWEEN_TIMES(samples, 3, 0)");
    addQuery("backward", "GET_DATA_BETWEEN_TIMES(samples, 3, -1)");
    addQuery("forward", "GET_DATA_BETWEEN_TIMES(samples, 3, 1)");
    addQuery("before", "GET_DATA_BETWEEN_TIMES(samples, -1, 0)");
    addQuery("after", "GET_DATA_BETWEEN_TIMES(samples, 7, 0)");
    const EntityId empty = document.createVariable(ElementKind::Data);
    document.rename(empty, "empty");
    document.setDimensions(empty, {"N"});
    addQuery("empty_at", "GET_DATA_AT_TIME(empty, 0)");

    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 4.0, 1.0, 1.0, method});
        const SimulationCompileResult compiled = compileSimulation(document);
        QVERIFY(compiled.plan);
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        expectArrayValues(run, "at_exact", {3.0, missingValue()});
        expectArrayValues(run, "at_missing", {missingValue(), missingValue()});
        expectArrayValues(run, "at_na_time", {1.0, 10.0});
        expectArrayValues(run, "between_na", {missingValue(), 20.0});
        expectArrayValues(run, "backward", {3.0, 20.0});
        expectArrayValues(run, "forward", {5.0, 40.0});
        expectArrayValues(run, "before", {missingValue(), missingValue()});
        expectArrayValues(run, "after", {missingValue(), missingValue()});
        expectArrayValues(run, "empty_at", {missingValue(), missingValue()});
        const QVector<double> between = run.arraySeries("between").first().values();
        QCOMPARE(between.size(), 2);
        QCOMPARE(between[0], 4.0);
        expectNear(between[1], 100.0 / 3.0);
    }
}

void TestDataQueries::statisticsAndMetadata()
{
    Document document;
    QVERIFY(addData(document, "samples", {0.0, 1.0, 2.0, 4.0, 6.0},
        {1.0, missingValue(), 3.0, 5.0, 7.0}));
    addVariable(document, "first", "INITIAL(GET_DATA_FIRST_TIME(samples))");
    addVariable(document, "last", "INITIAL(GET_DATA_LAST_TIME(samples))");
    addVariable(document, "total", "INITIAL(GET_DATA_TOTAL_POINTS(samples))");
    addVariable(document, "minimum", "INITIAL(GET_DATA_MIN(samples, 0, 6))");
    addVariable(document, "maximum", "INITIAL(GET_DATA_MAX(samples, 0, 6))");
    addVariable(document, "mean_value", "INITIAL(GET_DATA_MEAN(samples, 0, 6))");
    addVariable(document, "median_even", "INITIAL(GET_DATA_MEDIAN(samples, 0, 6))");
    addVariable(document, "median_odd", "INITIAL(GET_DATA_MEDIAN(samples, 2, 6))");
    addVariable(document, "stdv", "INITIAL(GET_DATA_STDV(samples, 0, 6))");
    addVariable(document, "stdv_one", "INITIAL(GET_DATA_STDV(samples, 2, 2))");
    addVariable(document, "empty_range", "INITIAL(GET_DATA_MEAN(samples, 8, 10))");
    addVariable(document, "reversed_range", "INITIAL(GET_DATA_MAX(samples, 6, 0))");
    const SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("first").first(), 0.0);
    QCOMPARE(run.series("last").first(), 6.0);
    QCOMPARE(run.series("total").first(), 4.0);
    QCOMPARE(run.series("minimum").first(), 1.0);
    QCOMPARE(run.series("maximum").first(), 7.0);
    QCOMPARE(run.series("mean_value").first(), 4.0);
    QCOMPARE(run.series("median_even").first(), 4.0);
    QCOMPARE(run.series("median_odd").first(), 5.0);
    expectNear(run.series("stdv").first(), std::sqrt(20.0 / 3.0));
    QCOMPARE(run.series("stdv_one").first(), missingValue());
    QCOMPARE(run.series("empty_range").first(), missingValue());
    QCOMPARE(run.series("reversed_range").first(), missingValue());
    for (const QString &name : {"first", "last", "total", "mean_value", "median_even", "stdv"}) {
        const QVector<double> values = run.series(name);
        QVERIFY(!values.isEmpty());
        for (const double value : values)
            QCOMPARE(value, values.first());
    }
}

void TestDataQueries::derivedInitialAndDynamic()
{
    Document document;
    QVERIFY(addData(document, "samples", {0.0, 1.0, 2.0, 4.0, 6.0},
        {1.0, missingValue(), 3.0, 5.0, 7.0}));
    QVERIFY(addVariable(document, "derived", "samples * 2", ElementKind::Data));
    addVariable(document, "derived_at", "INITIAL(GET_DATA_AT_TIME(derived, 2))");
    addVariable(document, "derived_between", "INITIAL(GET_DATA_BETWEEN_TIMES(derived, 3, 0))");
    addVariable(document, "derived_total", "INITIAL(GET_DATA_TOTAL_POINTS(derived))");
    addVariable(document, "dynamic_at", "GET_DATA_AT_TIME(samples, TIME)");
    addVariable(document, "dynamic_between", "GET_DATA_BETWEEN_TIMES(samples, TIME + 0.5, 0)");
    MacroDefinitionData queryMacro;
    queryMacro.displayName = "QueryAt";
    queryMacro.parameters = {{"x", {}}};
    queryMacro.equations = {{"QueryAt", "GET_DATA_AT_TIME(x, 2)"}};
    QVERIFY(document.defineMacro(queryMacro));
    addVariable(document, "macro_query", "QueryAt(samples)");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 6.0, 1.0, 1.0, method});
        const SimulationCompileResult compiled = compileSimulation(document);
        if (!compiled.plan) {
            for (const ModelIssue &issue : compiled.issues)
                qWarning() << issue.entityId << issue.code << issue.message;
        }
        QVERIFY(compiled.plan);
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(run.series("derived_at").first(), 6.0);
        QCOMPARE(run.series("derived_between").first(), 8.0);
        QCOMPARE(run.series("derived_total").first(), 5.0);
        QCOMPARE(run.series("macro_query").first(), 3.0);
        QCOMPARE(run.series("dynamic_at"), (QVector<double> {1.0, missingValue(), 3.0, missingValue(), 5.0,
            missingValue(), 7.0}));
        QCOMPARE(run.series("dynamic_between"), (QVector<double> {1.5, 2.5, 3.5, 4.5, 5.5, 6.5, missingValue()}));
    }
}

void TestDataQueries::emptyNonDataAndRunIsolation()
{
    Document document;
    const EntityId empty = addData(document, "empty");
    QVERIFY(empty);
    QVERIFY(addData(document, "all_na", {0.0, 1.0}, {missingValue(), missingValue()}));
    addVariable(document, "plain", "42");
    addVariable(document, "empty_total", "GET_DATA_TOTAL_POINTS(empty)");
    addVariable(document, "empty_first", "GET_DATA_FIRST_TIME(empty)");
    addVariable(document, "empty_at", "GET_DATA_AT_TIME(empty, 0)");
    addVariable(document, "all_na_total", "GET_DATA_TOTAL_POINTS(all_na)");
    addVariable(document, "plain_total", "GET_DATA_TOTAL_POINTS(plain)");
    addVariable(document, "plain_at", "GET_DATA_AT_TIME(plain, 0)");
    addVariable(document, "plain_mean", "GET_DATA_MEAN(plain, 0, 1)");
    const SimulationCompileResult compiled = compile(document);
    QVERIFY(compiled.plan);
    SimulationRunner runner(*compiled.plan);
    const SimulationRun first = runner.run();
    const SimulationRun second = runner.run();
    for (const SimulationRun &run : {first, second}) {
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(run.series("empty_total").first(), 0.0);
        QCOMPARE(run.series("empty_first").first(), missingValue());
        QCOMPARE(run.series("empty_at").first(), missingValue());
        QCOMPARE(run.series("all_na_total").first(), 0.0);
        QCOMPARE(run.series("plain_total").first(), missingValue());
        QCOMPARE(run.series("plain_at").first(), missingValue());
        QCOMPARE(run.series("plain_mean").first(), missingValue());
    }
    QCOMPARE(first.series("empty_total"), second.series("empty_total"));

    Document self;
    addVariable(self, "not_data", "GET_DATA_TOTAL_POINTS(not_data)");
    const SimulationRun selfRun = runDocument(self);
    QCOMPARE(selfRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(selfRun.series("not_data").first(), missingValue());
}

void TestDataQueries::diagnostics()
{
    Document expression;
    QVERIFY(addData(expression, "samples", {0.0}, {1.0}));
    addVariable(expression, "result", "GET_DATA_AT_TIME(samples + 1, 0)");
    QVERIFY(hasIssue(compile(expression), "invalid-data-query-input"));

    Document arity;
    QVERIFY(addData(arity, "samples", {0.0}, {1.0}));
    addVariable(arity, "result", "GET_DATA_AT_TIME(samples)");
    QVERIFY(hasIssue(compile(arity), "invalid-arity"));

    Document array;
    QVERIFY(array.defineDimension("N", 2));
    const EntityId input = array.createVariable(ElementKind::Data);
    array.rename(input, "samples");
    array.setDimensions(input, {"N"});
    const auto series = DataSeries::create({0.0}, {Value(ArrayValue {{"n"}, {2}, {1.0, 2.0}})});
    QVERIFY(series);
    QVERIFY(array.setRawSeries(input, *series));
    addVariable(array, "result", "GET_DATA_TOTAL_POINTS(samples)");
    QVERIFY(hasIssue(compile(array), "unsupported-data-query-array"));

    Document dataEquation;
    QVERIFY(addData(dataEquation, "samples", {0.0}, {1.0}));
    addVariable(dataEquation, "result", "GET_DATA_AT_TIME(samples, 0)", ElementKind::Data);
    QVERIFY(hasIssue(compile(dataEquation), "invalid-data-function"));

    Document invalidMode;
    QVERIFY(addData(invalidMode, "samples", {0.0, 1.0}, {1.0, 2.0}));
    addVariable(invalidMode, "result", "GET_DATA_BETWEEN_TIMES(samples, 0.5, 2)");
    const SimulationRun invalidRun = runDocument(invalidMode);
    QCOMPARE(invalidRun.status(), SimulationRunStatus::Failed);
    QVERIFY(std::any_of(invalidRun.issues().begin(), invalidRun.issues().end(), [](const ModelIssue &issue) {
        return issue.message.contains("mode must be");
    }));
}

} // namespace

QObject *createTestDataQueries()
{
    return new TestDataQueries;
}
#include "TestDataQueries.moc"
