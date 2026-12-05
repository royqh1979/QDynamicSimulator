#include <core/simulation/Simulation.h>
#include <core/formula/Analysis.h>
#include <core/MissingValue.h>

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>

using namespace qds::core;

namespace {

SimulationRun runModel(const Document &document, const SimulationRunner::Cancellation &cancelled = {})
{
    SimulationCompileResult compiled = compileSimulation(document);
    if (!compiled.plan) {
        QStringList messages;
        for (const ModelIssue &issue : compiled.issues)
            messages.push_back(issue.code + ':' + issue.message);
        qFatal("Unexpected compilation failure: %s", qPrintable(messages.join(',')));
    }
    return SimulationRunner(*compiled.plan).run(cancelled);
}

bool hasIssue(const SimulationCompileResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

void expectMatchingAnalysisReferences(const Document &document, const SimulationPlan &plan)
{
    const AnalysisReport analysis = analyzeDocument(document);
    for (const ModelElement &element : document.model().elements()) {
        QVector<EntityId> expected;
        const QSet<EntityId> references = analysis.references(element.id());
        for (const EntityId id : references)
            expected.push_back(id);
        std::sort(expected.begin(), expected.end());
        QCOMPARE(plan.references(element.id()), expected);
    }
}

void expectNear(double actual, double expected, double tolerance)
{
    QVERIFY2(std::abs(actual - expected) <= tolerance,
        qPrintable(QStringLiteral("actual=%1 expected=%2 tolerance=%3").arg(actual).arg(expected).arg(tolerance)));
}

Document exponentialDocument(double dt)
{
    Document document;
    const EntityId stock = document.createVariable(ElementKind::Stock);
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.rename(stock, "stock");
    document.setInitialEquation(stock, "1");
    document.setEquation(flow, "stock");
    document.setSimulationSettings({0.0, 1.0, dt, dt});
    return document;
}

Document randomDocument(int samples = 10000)
{
    Document document;
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("uniform", "RANDOM(0, 10)");
    add("normal_output", "NORMAL(2, 1)");
    add("lognormal_output", "LOGNORMAL(10, 1)");
    add("poisson_output", "POISSON(3)");
    add("exponential_output", "EXPRND(1)");
    document.setSimulationSettings({0.0, samples - 1.0, 1.0, 1.0});
    return document;
}

std::pair<double, double> meanVariance(const QVector<double> &values)
{
    Q_ASSERT(!values.isEmpty());
    const double mean = std::accumulate(values.begin(), values.end(), 0.0) / values.size();
    double variance = 0.0;
    for (const double value : values)
        variance += (value - mean) * (value - mean);
    return {mean, variance / values.size()};
}

double ksStatistic(QVector<double> samples, const std::function<double(double)> &cdf, bool discrete = false)
{
    std::sort(samples.begin(), samples.end());
    double statistic = 0.0;
    for (int first = 0; first < samples.size();) {
        int last = first + 1;
        while (last < samples.size() && samples[last] == samples[first])
            ++last;
        const double current = std::clamp(cdf(samples[first]), 0.0, 1.0);
        const double previous = first == 0 ? 0.0 : std::clamp(cdf(discrete ? samples[first - 1] : samples[first]), 0.0, 1.0);
        const double upper = static_cast<double>(last) / samples.size();
        const double lower = static_cast<double>(first) / samples.size();
        statistic = std::max({statistic, std::abs(upper - current), std::abs(previous - lower)});
        first = last;
    }
    return statistic;
}

double normalCdf(double value, double mean, double deviation)
{
    return 0.5 * (1.0 + std::erf((value - mean) / (deviation * std::sqrt(2.0))));
}

double poissonCdf(double value, double mean)
{
    const int limit = static_cast<int>(std::floor(value));
    double probability = std::exp(-mean);
    double cumulative = probability;
    for (int index = 0; index < limit; ++index) {
        probability *= mean / (index + 1);
        cumulative += probability;
    }
    return cumulative;
}

class TestSimulation : public QObject
{
    Q_OBJECT

private slots:
    void initializationAndEvaluationOrder();
    void stockFlowsAndConservation();
    void exponentialEulerAndConvergence();
    void logisticAndOscillatorBenchmarks();
    void saveIntervalsAndTimeBounds();
    void macrosAndResultAccess();
    void powerModuloFunction();
    void supplyAtPriceFunction();
    void macroArgumentsAreEvaluatedOnce();
    void staticMacroRungeKutta4();
    void statefulMacroArrayUsesRuntimeShape();
    void arrayMacroArgumentsUseCopyOnWrite();
    void macroArgumentsKeepTheirOwnDimensions();
    void macroScalarArgumentsBroadcastAfterEvaluation();
    void outputParameters();
    void outputParametersAreEvaluatedOnce();
    void outputTargetRoles();
    void arrayStockEulerAndResults();
    void arrayElementEquationsAndBroadcast();
    void arrayRungeKutta4AndConservation();
    void arrayDimensionReordering();
    void arrayStorageSemantics();
    void arrayDimensionFailures();
    void rungeKutta4();
    void rungeKutta4StageFailure();
    void unifiedRunMetadata();
    void scalarLiteralRunInputs();
    void seriesValueSemantics();
    void referenceBindingSemantics();
    void boundAstOwnershipAndMacroRecursion();
    void lookupDefinitions();
    void lookupSimulation();
    void lookupOperations();
    void stateNaBoundaries();
    void cachedValueNaBoundaries();
    void timeFunctionBoundaries();
    void randomFunctionsReproducibility();
    void randomFunctionDistributionsAndErrors();
    void extendedRandomContinuous();
    void extendedRandomDiscrete();
    void extendedRandomBetaTriangular();
    void randomLookupFunction();
    void initialFunctionState();
    void activeInitialFunction();
    void conditionalDependencies();
    void sampleIfTrueFunction();
    void previousAndReinitialFunction();
    void integralFunction();
    void missingValueFunction();
    void dataVariables();
    void npvFunction();
    void forecastAndTrendFunctions();
    void delayPFunction();
    void delayFunctionBoundaries();
    void delayIntegrationBenchmarks();
    void compilationDiagnostics();
    void cancellationAndRuntimeFailure();
};

void TestSimulation::initializationAndEvaluationOrder()
{
    Document document;
    const EntityId stock = document.createVariable(ElementKind::Stock);
    const EntityId auxiliary = document.createVariable(ElementKind::Variable);
    const EntityId offset = document.createVariable(ElementKind::Variable);
    const EntityId base = document.createVariable(ElementKind::Variable);
    document.rename(stock, "stock");
    document.rename(auxiliary, "twice");
    document.rename(offset, "offset");
    document.rename(base, "Base");
    document.setInitialEquation(stock, "Offset + Base");
    document.setEquation(auxiliary, "Stock * 2");
    document.setEquation(offset, "3");
    document.setEquation(base, "2");
    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.times(), QVector<double> {0.0});
    QCOMPARE(run.endTime(), std::optional<double>(0.0));
    const auto stockSeries = run.series("stock");
    const auto twiceSeries = run.series("twice");
    const auto offsetSeries = run.series("offset");
    QVERIFY(!stockSeries.isEmpty() && !twiceSeries.isEmpty() && !offsetSeries.isEmpty());
    QCOMPARE(stockSeries, QVector<double> {5.0});
    QCOMPARE(twiceSeries, QVector<double> {10.0});
    QCOMPARE(offsetSeries, QVector<double> {3.0});
    QVERIFY(run.series("missing").isEmpty());
}

void TestSimulation::stockFlowsAndConservation()
{
    Document document;
    const EntityId source = document.createVariable(ElementKind::Stock);
    const EntityId target = document.createVariable(ElementKind::Stock);
    const EntityId flow = document.createFlow(source, target);
    document.rename(source, "source");
    document.rename(target, "target");
    document.setInitialEquation(source, "10");
    document.setInitialEquation(target, "0");
    document.setEquation(flow, "2");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.times(), (QVector<double> {0.0, 1.0, 2.0}));
    QCOMPARE(run.series("source"), (QVector<double> {10.0, 8.0, 6.0}));
    QCOMPARE(run.series("target"), (QVector<double> {0.0, 2.0, 4.0}));
    QCOMPARE(run.series("flow1"), (QVector<double> {2.0, 2.0, 2.0}));
    for (int index = 0; index < run.times().size(); ++index)
        QCOMPARE(run.series("source").at(index) + run.series("target").at(index), 10.0);
}

void TestSimulation::exponentialEulerAndConvergence()
{
    const Document coarseDocument = exponentialDocument(0.1);
    const SimulationRun coarse = runModel(coarseDocument);
    QCOMPARE(coarse.status(), SimulationRunStatus::Completed);
    QCOMPARE(coarse.times().size(), 11);
    const auto stocks = coarseDocument.model().findByName("stock");
    QVERIFY(stocks);
    const double expected = std::pow(1.1, 10);
    expectNear(coarse.series("stock").back(), expected, 1e-12);

    const Document fineDocument = exponentialDocument(0.05);
    const SimulationRun fine = runModel(fineDocument);
    QCOMPARE(fine.times().size(), 21);
    const double analytic = std::exp(1.0);
    const double coarseError = std::abs(coarse.series("stock").back() - analytic);
    const double fineError = std::abs(fine.series("stock").back() - analytic);
    QVERIFY(coarseError > fineError * 1.8);
    QVERIFY(coarseError < fineError * 2.2);
}

void TestSimulation::logisticAndOscillatorBenchmarks()
{
    Document logistic;
    const EntityId logisticStock = logistic.createVariable(ElementKind::Stock);
    const EntityId logisticCloud = logistic.createCloud();
    const EntityId logisticFlow = logistic.createFlow(logisticCloud, logisticStock);
    logistic.rename(logisticStock, "stock");
    logistic.setInitialEquation(logisticStock, "1");
    logistic.setEquation(logisticFlow, "Stock * (1 - Stock / 10)");
    logistic.setSimulationSettings({0.0, 1.0, 0.01, 0.01});
    const SimulationRun logisticRun = runModel(logistic);
    QCOMPARE(logisticRun.status(), SimulationRunStatus::Completed);
    const double logisticExpected = 10.0 / (1.0 + 9.0 * std::exp(-1.0));
    expectNear(logisticRun.series("stock").back(), logisticExpected, 0.01);

    Document oscillator;
    const EntityId position = oscillator.createVariable(ElementKind::Stock);
    const EntityId velocity = oscillator.createVariable(ElementKind::Stock);
    const EntityId cloud = oscillator.createCloud();
    const EntityId positionFlow = oscillator.createFlow(cloud, position);
    const EntityId velocityFlow = oscillator.createFlow(cloud, velocity);
    oscillator.rename(position, "position");
    oscillator.rename(velocity, "velocity");
    oscillator.setInitialEquation(position, "1");
    oscillator.setInitialEquation(velocity, "0");
    oscillator.setEquation(positionFlow, "velocity");
    oscillator.setEquation(velocityFlow, "-Position - 0.2 * Velocity");
    oscillator.setSimulationSettings({0.0, 1.0, 0.01, 0.01});
    const SimulationRun oscillatorRun = runModel(oscillator);
    QCOMPARE(oscillatorRun.status(), SimulationRunStatus::Completed);
    const double omega = std::sqrt(0.99);
    const double positionExpected = std::exp(-0.1) * (std::cos(omega) + 0.1 / omega * std::sin(omega));
    const double velocityExpected = std::exp(-0.1)
        * (-0.1 * (std::cos(omega) + 0.1 / omega * std::sin(omega))
            - omega * std::sin(omega) + 0.1 * std::cos(omega));
    expectNear(oscillatorRun.series("position").back(), positionExpected, 0.006);
    expectNear(oscillatorRun.series("velocity").back(), velocityExpected, 0.006);
}

void TestSimulation::saveIntervalsAndTimeBounds()
{
    Document document;
    const EntityId stock = document.createVariable(ElementKind::Stock);
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.setInitialEquation(stock, "0");
    document.setEquation(flow, "1");
    QVERIFY(document.setSimulationSettings({0.0, 1.0, 0.3, 0.6}));
    SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.times(), (QVector<double> {0.0, 0.6, 1.0}));
    QVERIFY(!run.series("stock1").isEmpty());
    QCOMPARE(run.series("stock1"), (QVector<double> {0.0, 0.6, 1.0}));

    QVERIFY(document.setSimulationSettings({2.0, 2.0, 0.3, 0.6}));
    run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.times(), QVector<double> {2.0});
    QVERIFY(!run.series("stock1").isEmpty());
    QCOMPARE(run.series("stock1"), QVector<double> {0.0});
}

void TestSimulation::macrosAndResultAccess()
{
    Document document;
    MacroDefinitionData scale;
    scale.displayName = "Scale";
    scale.parameters = {{"x", {}}, {"factor", "offset"}};
    scale.equations = {{"Scale", "x * factor"}};
    QVERIFY(document.defineMacro(scale));
    const EntityId offset = document.createVariable(ElementKind::Variable);
    document.rename(offset, "offset");
    document.setEquation(offset, "2");
    const EntityId stock = document.createVariable(ElementKind::Stock);
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.rename(stock, "stock");
    document.setInitialEquation(stock, "1");
    document.setEquation(flow, "Scale(Stock)");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    expectMatchingAnalysisReferences(document, *compiled.plan);
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("flow1"), (QVector<double> {2.0, 6.0}));
    QCOMPARE(run.series("stock"), (QVector<double> {1.0, 3.0}));

    Document defaults;
    MacroDefinitionData square;
    square.displayName = "Square";
    square.parameters = {{"x", {}}, {"factor", "x"}};
    square.equations = {{"Square", "x * factor"}};
    QVERIFY(defaults.defineMacro(square));
    const EntityId result = defaults.createVariable(ElementKind::Variable);
    defaults.rename(result, "result");
    defaults.setEquation(result, "Square(3)");
    defaults.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    QCOMPARE(runModel(defaults).series("result"), QVector<double> {9.0});
}

void TestSimulation::powerModuloFunction()
{
    Document document;
    MacroDefinitionData power;
    power.displayName = "PowerFn";
    power.parameters = {{"base", {}}, {"exponent", {}}};
    power.equations = {{"PowerFn", "POWER(base, exponent)"}};
    QVERIFY(document.defineMacro(power));
    MacroDefinitionData logarithm;
    logarithm.displayName = "LogFn";
    logarithm.parameters = {{"value", {}}, {"base", {}}};
    logarithm.equations = {{logarithm.displayName, "LOG(value, base)"}};
    QVERIFY(document.defineMacro(logarithm));
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "PowerFn(2, 0.8) + MODULO(-5, 3)");
    const EntityId direct = document.createVariable(ElementKind::Variable);
    document.rename(direct, "direct");
    document.setEquation(direct, "2 ^ 0.8");
    const EntityId logOutput = document.createVariable(ElementKind::Variable);
    document.rename(logOutput, "logarithm");
    document.setEquation(logOutput, "LogFn(4, 2) + LOG(4, 16)");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        const QVector<double> outputValues = run.series("output");
        QCOMPARE(outputValues.size(), 3);
        for (const double value : outputValues)
            QVERIFY(qAbs(value + 0.2588988734077518) < 1e-12);
        QCOMPARE(run.series("direct"), (QVector<double> {1.7411011265922482, 1.7411011265922482, 1.7411011265922482}));
        QCOMPARE(run.series("logarithm"), (QVector<double> {2.5, 2.5, 2.5}));
    }
    Document invalid;
    const EntityId invalidOutput = invalid.createVariable(ElementKind::Variable);
    invalid.rename(invalidOutput, "output");
    invalid.setEquation(invalidOutput, "LOG(4, 1)");
    invalid.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    QCOMPARE(runModel(invalid).status(), SimulationRunStatus::Failed);
}

void TestSimulation::supplyAtPriceFunction()
{
    Document document;
    QVERIFY(document.defineDimension("Supplier", 3));
    QVERIFY(document.defineDimension("PProfile", 4));
    const EntityId capacity = document.createVariable(ElementKind::Variable);
    document.rename(capacity, "capacity");
    document.setDimensions(capacity, {"Supplier"});
    document.setEquation(capacity, "500, 300, 750");
    const EntityId profile = document.createVariable(ElementKind::Variable);
    document.rename(profile, "profile");
    document.setDimensions(profile, {"Supplier", "PProfile"});
    const EntityId supply = document.createVariable(ElementKind::Variable);
    document.rename(supply, "supply");
    document.setDimensions(supply, {"Supplier"});
    const QVector<double> multipliers {1.0, 0.25, 0.125, 0.5, 0.5, 0.0625};
    for (int type = 0; type <= 5; ++type) {
        const QStringList fields {
            QString::number(type), type == 5 ? "4" : "2", "2", type == 5 ? "2" : "0"
        };
        const QString row = fields.join(',');
        document.setEquation(profile, row + ',' + row + ',' + row);
        document.setEquation(supply, QStringLiteral("SUPPLY_AT_PRICE(capacity, profile, %1)")
            .arg(type == 5 ? 1.0 : (type == 3 || type == 4 ? 2.0 : 1.5)));
        for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
            document.setSimulationSettings({0.0, 1.0, 1.0, 1.0, method});
            const SimulationRun run = runModel(document);
            if (run.status() != SimulationRunStatus::Completed) {
                for (const ModelIssue &issue : run.issues())
                    qWarning() << issue.code << issue.message;
            }
            QCOMPARE(run.status(), SimulationRunStatus::Completed);
            const QVector<ArrayValue> actual = run.arraySeries("supply");
            QCOMPARE(actual.size(), 2);
            const QVector<double> expected {500 * multipliers[type], 300 * multipliers[type], 750 * multipliers[type]};
            for (const ArrayValue &values : actual) {
                QCOMPARE(values.values().size(), 3);
                for (int index = 0; index < 3; ++index) {
                    QVERIFY2(qAbs(values.values()[index] - expected[index]) < 1e-9,
                        qPrintable(QStringLiteral("type=%1 index=%2 actual=%3 expected=%4")
                            .arg(type).arg(index).arg(values.values()[index]).arg(expected[index])));
                }
            }
        }
    }
}

void TestSimulation::macroArgumentsAreEvaluatedOnce()
{
    Document document;
    MacroDefinitionData square;
    square.displayName = "Square";
    square.parameters = {{"x", {}}};
    square.equations = {{"Square", "x * x"}};
    QVERIFY(document.defineMacro(square));
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "Square(RANDOM(0, 1))");
    document.setSimulationSettings({0.0, 10.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QString parameterName;
    for (const RunVariableInfo &variable : run.variables()) {
        if (variable.nameKey().endsWith(">x")) {
            QVERIFY(parameterName.isEmpty());
            parameterName = variable.nameKey();
        }
    }
    QVERIFY(!parameterName.isEmpty());
    const QVector<double> argument = run.series(parameterName);
    const QVector<double> result = run.series("output");
    QCOMPARE(argument.size(), result.size());
    for (int index = 0; index < result.size(); ++index)
        expectNear(result[index], argument[index] * argument[index], 1e-12);
}

void TestSimulation::staticMacroRungeKutta4()
{
    Document document;
    MacroDefinitionData smooth;
    smooth.displayName = "VSMOOTH";
    smooth.parameters = {{"input", {}}, {"time", {}}};
    smooth.equations = {{"VSMOOTH", "INTEG((input - VSMOOTH) / time, input)"}};
    QVERIFY(document.defineMacro(smooth));
    const EntityId expanded = document.createVariable(ElementKind::Variable);
    document.rename(expanded, "expanded");
    document.setEquation(expanded, "VSMOOTH(STEP(3, 1), 2)");
    const EntityId direct = document.createVariable(ElementKind::Variable);
    document.rename(direct, "direct");
    document.setEquation(direct, "INTEG((STEP(3, 1) - direct) / 2, STEP(3, 1))");
    document.setSimulationSettings({0.0, 2.0, 0.25, 0.25, IntegrationMethod::RungeKutta4});

    const SimulationRun run = runModel(document);
    if (run.status() != SimulationRunStatus::Completed) {
        for (const ModelIssue &issue : run.issues())
            qInfo() << issue.code << issue.message << issue.span.begin << issue.span.end;
    }
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<double> expandedValues = run.series("expanded");
    const QVector<double> directValues = run.series("direct");
    QCOMPARE(expandedValues.size(), directValues.size());
    for (int index = 0; index < expandedValues.size(); ++index) {
        if (!(std::abs(expandedValues[index] - directValues[index]) <= 1e-12))
            qInfo() << "expanded" << expandedValues << "direct" << directValues;
        expectNear(expandedValues[index], directValues[index], 1e-12);
    }
}

void TestSimulation::statefulMacroArrayUsesRuntimeShape()
{
    Document document;
    QVERIFY(document.defineDimension("N", 64));
    MacroDefinitionData smooth;
    smooth.displayName = "VSMOOTH";
    smooth.parameters = {{"input", {}}, {"time", {}}};
    smooth.equations = {{"VSMOOTH", "INTEG((input - VSMOOTH) / time, input)"}};
    QVERIFY(document.defineMacro(smooth));
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setDimensions(input, {"N"});
    document.setEquation(input, "N + TIME");
    const EntityId expanded = document.createVariable(ElementKind::Variable);
    document.rename(expanded, "expanded");
    document.setDimensions(expanded, {"N"});
    document.setEquation(expanded, "VSMOOTH(input, 2)");
    const EntityId direct = document.createVariable(ElementKind::Variable);
    document.rename(direct, "direct");
    document.setDimensions(direct, {"N"});
    document.setEquation(direct, "INTEG((input - direct) / 2, input)");

    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 0.25, 0.25, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        const QVector<ArrayValue> expandedValues = run.arraySeries("expanded");
        const QVector<ArrayValue> directValues = run.arraySeries("direct");
        QCOMPARE(expandedValues.size(), directValues.size());
        for (int index = 0; index < expandedValues.size(); ++index)
            QCOMPARE(expandedValues[index].values(), directValues[index].values());
    }
}

void TestSimulation::arrayMacroArgumentsUseCopyOnWrite()
{
    Document document;
    QVERIFY(document.defineDimension("N", 3));
    MacroDefinitionData identity;
    identity.displayName = "Identity";
    identity.parameters = {{"input", {}}};
    identity.equations = {{"Identity", "input"}};
    QVERIFY(document.defineMacro(identity));
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setDimensions(input, {"N"});
    document.setEquation(input, "N + TIME");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setDimensions(output, {"N"});
    document.setEquation(output, "Identity(input)");
    const EntityId scalar = document.createVariable(ElementKind::Variable);
    document.rename(scalar, "scalar");
    document.setEquation(scalar, "7");
    const EntityId broadcast = document.createVariable(ElementKind::Variable);
    document.rename(broadcast, "broadcast");
    document.setDimensions(broadcast, {"N"});
    document.setEquation(broadcast, "scalar");

    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 1.0, 0.5, 0.5, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        const QVector<ArrayValue> inputs = run.arraySeries("input");
        const QVector<ArrayValue> outputs = run.arraySeries("output");
        QCOMPARE(inputs.size(), 3);
        QCOMPARE(outputs.size(), inputs.size());
        for (int index = 0; index < inputs.size(); ++index) {
            QCOMPARE(outputs[index].values(), inputs[index].values());
            QCOMPARE(outputs[index].values().data(), inputs[index].values().data());
        }
        QVector<ArrayValue> modifiedOutputs = outputs;
        modifiedOutputs[0].values()[0] = -100.0;
        QCOMPARE(modifiedOutputs[0].values()[0], -100.0);
        QCOMPARE(inputs[0].values()[0], 1.0);
        QCOMPARE(run.arraySeries("output")[0].values()[0], 1.0);
        const QVector<ArrayValue> broadcasts = run.arraySeries("broadcast");
        QCOMPARE(broadcasts.size(), 3);
        for (const ArrayValue &array : broadcasts)
            QCOMPARE(array.values(), (QVector<double> {7.0, 7.0, 7.0}));
    }

    Document reordered;
    QVERIFY(reordered.defineDimension("A", 2));
    QVERIFY(reordered.defineDimension("B", 2));
    QVERIFY(reordered.defineMacro(identity));
    const EntityId source = reordered.createVariable(ElementKind::Variable);
    reordered.rename(source, "source");
    reordered.setDimensions(source, {"A", "B"});
    reordered.setEquation(source, "A + 10 * B");
    const EntityId result = reordered.createVariable(ElementKind::Variable);
    reordered.rename(result, "result");
    reordered.setDimensions(result, {"B", "A"});
    reordered.setEquation(result, "Identity(source)");
    reordered.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun run = runModel(reordered);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> sources = run.arraySeries("source");
    QCOMPARE(sources.size(), 1);
    QCOMPARE(sources.front().dimensions(), (QVector<QString> {"a", "b"}));
    QCOMPARE(sources.front().values(), (QVector<double> {11.0, 21.0, 12.0, 22.0}));
    const QVector<ArrayValue> results = run.arraySeries("result");
    QCOMPARE(results.size(), 1);
    QCOMPARE(results.front().dimensions(), (QVector<QString> {"b", "a"}));
    QCOMPARE(results.front().values(), (QVector<double> {11.0, 12.0, 21.0, 22.0}));

    Document incompatible;
    QVERIFY(incompatible.defineDimension("N", 2));
    QVERIFY(incompatible.defineDimension("M", 3));
    const EntityId sourceValue = incompatible.createVariable(ElementKind::Variable);
    incompatible.rename(sourceValue, "source");
    incompatible.setDimensions(sourceValue, {"N"});
    incompatible.setEquation(sourceValue, "1");
    const EntityId incompatibleResult = incompatible.createVariable(ElementKind::Variable);
    incompatible.rename(incompatibleResult, "result");
    incompatible.setDimensions(incompatibleResult, {"M"});
    incompatible.setEquation(incompatibleResult, "source");
    incompatible.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun incompatibleRun = runModel(incompatible);
    QCOMPARE(incompatibleRun.status(), SimulationRunStatus::Failed);
    QVERIFY(!incompatibleRun.issues().isEmpty());
    QCOMPARE(incompatibleRun.issues().front().code, QStringLiteral("incompatible-array-value"));
}

void TestSimulation::macroArgumentsKeepTheirOwnDimensions()
{
    Document document;
    QVERIFY(document.defineDimension("N", 3));
    MacroDefinitionData total;
    total.displayName = "Total";
    total.parameters = {{"x", {}}};
    total.equations = {{"Total", "SUM(x)"}};
    QVERIFY(document.defineMacro(total));
    MacroDefinitionData identity {"Identity", {{"x", {}}}, "x"};
    QVERIFY(document.defineMacro(identity));
    MacroDefinitionData nested {"Nested", {{"x", {}}}, "Total(x)"};
    QVERIFY(document.defineMacro(nested));
    MacroDefinitionData scaled;
    scaled.displayName = "Scaled";
    scaled.parameters = {{"x", {}}, {"factor", "2"}};
    scaled.equations = {{"Scaled", "SUM(x) * factor"}};
    QVERIFY(document.defineMacro(scaled));
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setDimensions(id, {"N"});
        document.setEquation(id, equation);
    };
    add("result", "Total(2)");
    add("direct", "SUM(2)");
    add("complex", "Total(1 + 1)");
    add("input", "2");
    add("array_result", "Total(input)");
    add("nested_result", "Nested(2)");
    add("default_result", "Scaled(2)");
    add("dimension_result", "Identity(N)");
    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const auto expect = [&run](const QString &name, const QVector<double> &expected) {
        const QVector<ArrayValue> arrays = run.arraySeries(name);
        QCOMPARE(arrays.size(), 1);
        QCOMPARE(arrays.front().values(), expected);
    };
    const QVector<double> expected {2.0, 2.0, 2.0};
    for (const QString &name : {QStringLiteral("direct"), QStringLiteral("result"), QStringLiteral("complex"),
             QStringLiteral("nested_result")})
        expect(name, expected);
    expect("array_result", {6.0, 6.0, 6.0});
    expect("default_result", {4.0, 4.0, 4.0});
    expect("dimension_result", {1.0, 2.0, 3.0});
}

void TestSimulation::macroScalarArgumentsBroadcastAfterEvaluation()
{
    Document document;
    QVERIFY(document.defineDimension("N", 3));
    MacroDefinitionData square {"Square", {{"x", {}}}, "x * x"};
    QVERIFY(document.defineMacro(square));
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setDimensions(output, {"N"});
    document.setEquation(output, "Square(RANDOM(0, 1))");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QString parameterName;
    for (const RunVariableInfo &variable : run.variables()) {
        if (variable.nameKey().endsWith(">x"))
            parameterName = variable.nameKey();
    }
    QVERIFY(!parameterName.isEmpty());
    const QVector<double> arguments = run.series(parameterName);
    const QVector<ArrayValue> outputs = run.arraySeries("output");
    QCOMPARE(arguments.size(), 3);
    QCOMPARE(outputs.size(), 3);
    for (int index = 0; index < outputs.size(); ++index) {
        for (const double value : outputs[index].values())
            expectNear(value, arguments[index] * arguments[index], 1e-12);
    }
}

void TestSimulation::outputParameters()
{
    Document document;
    MacroDefinitionData scale;
    scale.displayName = "Scale";
    scale.parameters = {{"x", {}}};
    scale.equations = {{"Scale", "x * 2"}, {"low", "x - 1"}, {"high", "x + 1"}};
    scale.outputs = {{"high"}, {"low"}};
    QVERIFY(document.defineMacro(scale));
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setEquation(input, "4");
    const EntityId main = document.createVariable(ElementKind::Variable);
    document.rename(main, "main");
    document.setEquation(main, "Scale(input:high_value, low_value)");
    const EntityId low = document.createVariable(ElementKind::Variable);
    document.rename(low, "low_value");
    const EntityId high = document.createVariable(ElementKind::Variable);
    document.rename(high, "high_value");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("main"), (QVector<double> {8.0, 8.0}));
    QCOMPARE(run.series("low_value"), (QVector<double> {3.0, 3.0}));
    QCOMPARE(run.series("high_value"), (QVector<double> {5.0, 5.0}));

    Document nested;
    MacroDefinitionData inner;
    inner.displayName = "Inner";
    inner.parameters = {{"x", {}}};
    inner.equations = {{"Inner", "x"}, {"result", "x + 1"}};
    inner.outputs = {{"result"}};
    QVERIFY(nested.defineMacro(inner));
    MacroDefinitionData outer;
    outer.displayName = "Outer";
    outer.parameters = {{"x", {}}};
    outer.equations = {{"Outer", "Inner(x:result)"}, {"result", "result"}};
    outer.outputs = {{"result"}};
    QVERIFY(nested.defineMacro(outer));
    const EntityId nestedMain = nested.createVariable(ElementKind::Variable);
    nested.rename(nestedMain, "main");
    nested.setEquation(nestedMain, "Outer(3:forwarded)");
    const EntityId forwarded = nested.createVariable(ElementKind::Variable);
    nested.rename(forwarded, "forwarded");
    nested.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    QVERIFY(hasIssue(compileSimulation(nested), "duplicate-output-write"));

    Document forwardedNested;
    QVERIFY(forwardedNested.defineMacro(inner));
    MacroDefinitionData forwarding;
    forwarding.displayName = "Forwarding";
    forwarding.parameters = {{"x", {}}};
    forwarding.equations = {{"temp", "0"}, {"Forwarding", "Inner(x:temp) + 0 * temp"}, {"result", "temp"}};
    forwarding.outputs = {{"result"}};
    QVERIFY(forwardedNested.defineMacro(forwarding));
    const EntityId forwardingMain = forwardedNested.createVariable(ElementKind::Variable);
    forwardedNested.rename(forwardingMain, "main");
    forwardedNested.setEquation(forwardingMain, "Forwarding(3:forwarded)");
    const EntityId forwardedResult = forwardedNested.createVariable(ElementKind::Variable);
    forwardedNested.rename(forwardedResult, "forwarded");
    forwardedNested.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun forwardedRun = runModel(forwardedNested);
    QCOMPARE(forwardedRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(forwardedRun.series("main"), QVector<double> {3.0});
    QCOMPARE(forwardedRun.series("forwarded").value(0, -1.0), 4.0);

    Document arrays;
    arrays.defineDimension("N", 2);
    MacroDefinitionData local;
    local.displayName = "LocalArray";
    local.parameters = {{"x", {}}};
    local.equations = {{"LocalArray", "shared + 1"}, {"extra", "shared - 1"}, {"shared", "x * 2"}};
    local.outputs = {{"extra"}};
    QVERIFY(arrays.defineMacro(local));
    const EntityId arrayInput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayInput, "input");
    arrays.setDimensions(arrayInput, {"N"});
    arrays.setEquation(arrayInput, "N");
    const EntityId arrayMain = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayMain, "main");
    arrays.setDimensions(arrayMain, {"N"});
    arrays.setEquation(arrayMain, "LocalArray(input:extra_value)");
    const EntityId extra = arrays.createVariable(ElementKind::Variable);
    arrays.rename(extra, "extra_value");
    arrays.setDimensions(extra, {"N"});
    arrays.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun arrayRun = runModel(arrays);
    QVERIFY2(arrayRun.status() == SimulationRunStatus::Completed,
        arrayRun.issues().isEmpty() ? "No issue" : qPrintable(arrayRun.issues().front().message));
    QCOMPARE(arrayRun.arraySeries("main").front().values(), (QVector<double> {3.0, 5.0}));
    QCOMPARE(arrayRun.arraySeries("extra_value").front().values(), (QVector<double> {1.0, 3.0}));

    Document stateful;
    MacroDefinitionData smooth;
    smooth.displayName = "SmoothOut";
    smooth.parameters = {{"input", {}}, {"time", {}}};
    smooth.equations = {{"SmoothOut", "INTEG((input - SmoothOut) / time, input)"},
        {"delta", "input - SmoothOut"}};
    smooth.outputs = {{"delta"}};
    QVERIFY(stateful.defineMacro(smooth));
    const EntityId smoothMain = stateful.createVariable(ElementKind::Variable);
    stateful.rename(smoothMain, "smooth_main");
    stateful.setEquation(smoothMain, "SmoothOut(STEP(3, 1), 2:smooth_delta)");
    const EntityId smoothDelta = stateful.createVariable(ElementKind::Variable);
    stateful.rename(smoothDelta, "smooth_delta");
    stateful.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun statefulRun = runModel(stateful);
    QCOMPARE(statefulRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(statefulRun.series("smooth_main"), (QVector<double> {0.0, 0.0, 1.5}));
    QCOMPARE(statefulRun.series("smooth_delta"), (QVector<double> {0.0, 3.0, 1.5}));
}

void TestSimulation::outputParametersAreEvaluatedOnce()
{
    Document randomDocument;
    MacroDefinitionData randomMacro;
    randomMacro.displayName = "RandomOut";
    randomMacro.parameters = {{"x", {}}};
    randomMacro.equations = {{"RandomOut", "x"}, {"sample", "RANDOM(0, 1)"}};
    randomMacro.outputs = {{"sample"}};
    QVERIFY(randomDocument.defineMacro(randomMacro));
    const EntityId randomMain = randomDocument.createVariable(ElementKind::Variable);
    randomDocument.rename(randomMain, "random_main");
    randomDocument.setEquation(randomMain, "RandomOut(1:random_output)");
    const EntityId randomOutput = randomDocument.createVariable(ElementKind::Variable);
    randomDocument.rename(randomOutput, "random_output");
    randomDocument.setSimulationSettings({0.0, 20.0, 1.0, 1.0});
    const SimulationRun randomRun = runModel(randomDocument);
    QCOMPARE(randomRun.status(), SimulationRunStatus::Completed);
    QString randomProducer;
    for (const RunVariableInfo &variable : randomRun.variables()) {
        if (variable.nameKey().endsWith(">sample"))
            randomProducer = variable.nameKey();
    }
    QVERIFY(!randomProducer.isEmpty());
    QCOMPARE(randomRun.series(randomProducer), randomRun.series("random_output"));

    Document stateDocument;
    MacroDefinitionData stateMacro;
    stateMacro.displayName = "StateOut";
    stateMacro.parameters = {{"x", {}}};
    stateMacro.equations = {{"StateOut", "x"}, {"state", "INTEG(x, x)"}};
    stateMacro.outputs = {{"state"}};
    QVERIFY(stateDocument.defineMacro(stateMacro));
    const EntityId stateMain = stateDocument.createVariable(ElementKind::Variable);
    stateDocument.rename(stateMain, "state_main");
    stateDocument.setEquation(stateMain, "StateOut(STEP(1, 1):state_output)");
    const EntityId stateOutput = stateDocument.createVariable(ElementKind::Variable);
    stateDocument.rename(stateOutput, "state_output");
    QString stateProducer;
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        stateDocument.setSimulationSettings({0.0, 2.0, 0.25, 0.25, method});
        const SimulationRun stateRun = runModel(stateDocument);
        QCOMPARE(stateRun.status(), SimulationRunStatus::Completed);
        if (stateProducer.isEmpty()) {
            for (const RunVariableInfo &variable : stateRun.variables()) {
                if (variable.nameKey().endsWith(">state"))
                    stateProducer = variable.nameKey();
            }
        }
        QVERIFY(!stateProducer.isEmpty());
        QCOMPARE(stateRun.series(stateProducer), stateRun.series("state_output"));
    }
}

void TestSimulation::outputTargetRoles()
{
    Document document;
    MacroDefinitionData macro;
    macro.displayName = "Scale";
    macro.parameters = {{"x", {}}};
    macro.equations = {{"Scale", "x * 2"}, {"extra", "x"}};
    macro.outputs = {{"extra"}};
    QVERIFY(document.defineMacro(macro));
    const EntityId main = document.createVariable(ElementKind::Variable);
    document.rename(main, "main");

    document.setEquation(main, "Scale(2:x)");
    QVERIFY(hasIssue(compileSimulation(document), "invalid-output-target"));

    document.setEquation(main, "Scale(2:Scale)");
    QVERIFY(hasIssue(compileSimulation(document), "invalid-output-target"));

    document.setEquation(main, "Scale");
    QVERIFY(hasIssue(compileSimulation(document), "undefined-variable"));
}

void TestSimulation::arrayStockEulerAndResults()
{
    Document document;
    QVERIFY(document.defineDimension("N", 2));
    const EntityId stock = document.createVariable(ElementKind::Stock);
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.rename(stock, "stock");
    document.rename(flow, "rate");
    document.setDimensions(stock, {"N"});
    document.setDimensions(flow, {"N"});
    document.setInitialEquation(stock, "1");
    document.setEquation(flow, "Stock * N");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QVERIFY(run.series("stock").isEmpty());
    const QVector<ArrayValue> stocks = run.arraySeries("stock");
    const QVector<ArrayValue> rates = run.arraySeries("rate");
    QVERIFY(!stocks.isEmpty() && !rates.isEmpty());
    QCOMPARE(stocks.size(), 2);
    QCOMPARE(rates.size(), 2);
    QCOMPARE(stocks.at(0).dimensions(), QVector<QString> {"n"});
    QCOMPARE(stocks.at(0).shape(), QVector<std::size_t> {2});
    QCOMPARE(stocks.at(0).values(), (QVector<double> {1.0, 1.0}));
    QCOMPARE(stocks.at(1).values(), (QVector<double> {2.0, 3.0}));
    QCOMPARE(rates.at(0).values(), (QVector<double> {1.0, 2.0}));
    QCOMPARE(rates.at(1).values(), (QVector<double> {2.0, 6.0}));
    QVERIFY(run.arraySeries("missing").isEmpty());
}

void TestSimulation::arrayElementEquationsAndBroadcast()
{
    Document document;
    QVERIFY(document.defineDimension("N", 2));
    const EntityId rate = document.createVariable(ElementKind::Variable);
    document.rename(rate, "rate");
    document.setDimensions(rate, {"N"});
    document.setElementEquation(rate, {0}, "0.01");
    document.setElementEquation(rate, {1}, "0.2");
    const EntityId stock = document.createVariable(ElementKind::Stock);
    document.rename(stock, "stock");
    document.setDimensions(stock, {"N"});
    document.setElementEquation(stock, {0}, "1");
    document.setElementEquation(stock, {1}, "2");
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.setDimensions(flow, {"N"});
    document.setEquation(flow, "Rate[N] + 1");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> stocks = run.arraySeries("stock");
    const QVector<ArrayValue> flows = run.arraySeries("flow1");
    QVERIFY(!stocks.isEmpty() && !flows.isEmpty());
    QCOMPARE(stocks.at(0).values(), (QVector<double> {1.0, 2.0}));
    QCOMPARE(stocks.at(1).values(), (QVector<double> {2.01, 3.2}));
    QCOMPARE(flows.at(0).values(), (QVector<double> {1.01, 1.2}));
    QCOMPARE(flows.at(1).values(), (QVector<double> {1.01, 1.2}));
}

void TestSimulation::arrayRungeKutta4AndConservation()
{
    Document document;
    QVERIFY(document.defineDimension("N", 2));
    const EntityId source = document.createVariable(ElementKind::Stock);
    const EntityId target = document.createVariable(ElementKind::Stock);
    const EntityId flow = document.createFlow(source, target);
    document.rename(source, "source");
    document.rename(target, "target");
    document.setDimensions(source, {"N"});
    document.setDimensions(target, {"N"});
    document.setDimensions(flow, {"N"});
    document.setElementEquation(source, {0}, "10");
    document.setElementEquation(source, {1}, "20");
    document.setInitialEquation(target, "0");
    document.setEquation(flow, "2");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> sources = run.arraySeries("source");
    const QVector<ArrayValue> targets = run.arraySeries("target");
    QVERIFY(!sources.isEmpty() && !targets.isEmpty());
    QCOMPARE(sources.at(0).values(), (QVector<double> {10.0, 20.0}));
    QCOMPARE(sources.at(1).values(), (QVector<double> {8.0, 18.0}));
    QCOMPARE(targets.at(0).values(), (QVector<double> {0.0, 0.0}));
    QCOMPARE(targets.at(1).values(), (QVector<double> {2.0, 2.0}));
    for (int index = 0; index < sources.size(); ++index) {
        QCOMPARE(sources.at(index).values()[0] + targets.at(index).values()[0], 10.0);
        QCOMPARE(sources.at(index).values()[1] + targets.at(index).values()[1], 20.0);
    }
}

void TestSimulation::arrayDimensionReordering()
{
    Document document;
    QVERIFY(document.defineDimension("A", 2));
    QVERIFY(document.defineDimension("B", 2));
    const EntityId matrix = document.createVariable(ElementKind::Variable);
    document.rename(matrix, "Matrix");
    document.setDimensions(matrix, {"A", "B"});
    document.setElementEquation(matrix, {0, 0}, "1");
    document.setElementEquation(matrix, {0, 1}, "2");
    document.setElementEquation(matrix, {1, 0}, "3");
    document.setElementEquation(matrix, {1, 1}, "4");
    const EntityId stock = document.createVariable(ElementKind::Stock);
    document.setDimensions(stock, {"B", "A"});
    document.setInitialEquation(stock, "0");
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.setDimensions(flow, {"A", "B"});
    document.setEquation(flow, "Matrix");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> stocks = run.arraySeries("stock1");
    const QVector<ArrayValue> flows = run.arraySeries("flow1");
    QVERIFY(!stocks.isEmpty() && !flows.isEmpty());
    QCOMPARE(stocks.at(0).dimensions(), (QVector<QString> {"b", "a"}));
    QCOMPARE(stocks.at(0).shape(), (QVector<std::size_t> {2, 2}));
    QCOMPARE(stocks.at(0).values(), (QVector<double> {0.0, 0.0, 0.0, 0.0}));
    QCOMPARE(stocks.at(1).values(), (QVector<double> {1.0, 3.0, 2.0, 4.0}));
    QCOMPARE(flows.at(0).dimensions(), (QVector<QString> {"a", "b"}));
    QCOMPARE(flows.at(0).values(), (QVector<double> {1.0, 2.0, 3.0, 4.0}));
}

void TestSimulation::arrayStorageSemantics()
{
    Document document;
    document.defineDimension("A", 2);
    document.defineDimension("B", 2);
    const auto add = [&document](const QString &name, const QVector<QString> &dimensions, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setDimensions(id, dimensions);
        document.setEquation(id, equation);
    };
    add("matrix", {"A", "B"}, "A + 10 * B");
    add("reversed", {"B", "A"}, "matrix");
    add("sum_output", {"A", "B"}, "matrix + reversed");
    add("positional", {}, "reversed[1, 2]");
    add("at_output", {"B", "A"}, "matrix[@2, @1]");
    add("named_output", {"B", "A"}, "matrix[A, B]");
    add("transposed", {"A", "B"}, "reversed'");
    add("sliced", {"A"}, "reversed[1, *]");
    add("ranged", {"B"}, "reversed[1:2, 1]");
    const EntityId explicitOutput = document.createVariable(ElementKind::Variable);
    document.rename(explicitOutput, "explicit_output");
    document.setDimensions(explicitOutput, {"B", "A"});
    for (std::size_t b = 0; b < 2; ++b) {
        for (std::size_t a = 0; a < 2; ++a)
            document.setElementEquation(explicitOutput, {b, a}, "10 * B + A");
    }
    add("literal", {"B", "A"}, "1, 2, 3, 4");
    add("ranked", {"B", "A"}, "20, 10, 20, 10");
    add("secondary", {"A", "B"}, "2, 2, 3, 1");
    add("rank_output", {}, "RANK(ranked, 1)");
    add("rank_secondary", {}, "RANK(ranked, 1, secondary)");
    add("reduced", {"B", "A"}, "1e16, 1, -1e16, 1");
    add("reduction", {}, "SUM(reduced)");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const auto expectArrays = [&run](const QString &name, const QVector<QString> &dimensions,
        const QVector<double> &expected) {
        const QVector<ArrayValue> series = run.arraySeries(name);
        QCOMPARE(series.size(), 2);
        for (const ArrayValue &array : series) {
            QCOMPARE(array.dimensions(), dimensions);
            if (array.values() != expected)
                qInfo() << name << "actual" << array.values() << "expected" << expected;
            QVERIFY2(array.values() == expected, qPrintable(name));
        }
    };
    expectArrays("matrix", {"a", "b"}, {11.0, 21.0, 12.0, 22.0});
    expectArrays("reversed", {"b", "a"}, {11.0, 12.0, 21.0, 22.0});
    expectArrays("sum_output", {"a", "b"}, {22.0, 42.0, 24.0, 44.0});
    expectArrays("at_output", {"b", "a"}, {11.0, 12.0, 21.0, 22.0});
    expectArrays("named_output", {"b", "a"}, {11.0, 12.0, 21.0, 22.0});
    expectArrays("transposed", {"a", "b"}, {11.0, 21.0, 12.0, 22.0});
    expectArrays("sliced", {"a"}, {11.0, 12.0});
    expectArrays("ranged", {"b"}, {11.0, 21.0});
    expectArrays("explicit_output", {"b", "a"}, {11.0, 12.0, 21.0, 22.0});
    expectArrays("literal", {"b", "a"}, {1.0, 2.0, 3.0, 4.0});
    QCOMPARE(run.series("positional"), (QVector<double> {12.0, 12.0}));
    QCOMPARE(run.series("rank_output"), (QVector<double> {2.0, 2.0}));
    QCOMPARE(run.series("rank_secondary"), (QVector<double> {4.0, 4.0}));
    QCOMPARE(run.series("reduction"), (QVector<double> {1.0, 1.0}));

    Document linear;
    linear.defineDimension("N", 4);
    const EntityId linearRandom = linear.createVariable(ElementKind::Variable);
    linear.rename(linearRandom, "random_output");
    linear.setDimensions(linearRandom, {"N"});
    linear.setEquation(linearRandom, "RANDOM(0, 1)");
    linear.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    Document matrix;
    matrix.defineDimension("A", 2);
    matrix.defineDimension("B", 2);
    const EntityId matrixRandom = matrix.createVariable(ElementKind::Variable);
    matrix.rename(matrixRandom, "random_output");
    matrix.setDimensions(matrixRandom, {"B", "A"});
    matrix.setEquation(matrixRandom, "RANDOM(0, 1)");
    matrix.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun linearRun = runModel(linear);
    const SimulationRun matrixRun = runModel(matrix);
    QCOMPARE(matrixRun.arraySeries("random_output").front().dimensions(), (QVector<QString> {"b", "a"}));
    QCOMPARE(matrixRun.arraySeries("random_output").front().values(),
        linearRun.arraySeries("random_output").front().values());
}

void TestSimulation::arrayDimensionFailures()
{
    Document document;
    QVERIFY(document.defineDimension("N", 2));
    QVERIFY(document.defineDimension("M", 3));
    const EntityId stock = document.createVariable(ElementKind::Stock);
    document.setDimensions(stock, {"N"});
    document.setInitialEquation(stock, "1");
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.setDimensions(flow, {"M"});
    document.setEquation(flow, "1");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});

    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Failed);
    QVERIFY(!run.issues().isEmpty());
    QCOMPARE(run.issues().front().code, QStringLiteral("incompatible-stock-flow"));
    const QVector<ArrayValue> stocks = run.arraySeries("stock1");
    QVERIFY(!stocks.isEmpty());
    QCOMPARE(stocks.size(), 1);
    QCOMPARE(stocks.front().values(), (QVector<double> {1.0, 1.0}));

    Document scalarStock;
    scalarStock.defineDimension("N", 2);
    const EntityId scalar = scalarStock.createVariable(ElementKind::Stock);
    scalarStock.setInitialEquation(scalar, "1");
    const EntityId scalarCloud = scalarStock.createCloud();
    const EntityId arrayFlow = scalarStock.createFlow(scalarCloud, scalar);
    scalarStock.setDimensions(arrayFlow, {"N"});
    scalarStock.setEquation(arrayFlow, "1");
    scalarStock.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun incompatible = runModel(scalarStock);
    QCOMPARE(incompatible.status(), SimulationRunStatus::Failed);
    QVERIFY(!incompatible.issues().isEmpty());
    QCOMPARE(incompatible.issues().front().code, QStringLiteral("incompatible-stock-flow"));
}

void TestSimulation::rungeKutta4()
{
    Document coarseDocument = exponentialDocument(0.25);
    QVERIFY(coarseDocument.setSimulationSettings({0.0, 1.0, 0.25, 0.25, IntegrationMethod::RungeKutta4}));
    const SimulationRun coarse = runModel(coarseDocument);
    QCOMPARE(coarse.status(), SimulationRunStatus::Completed);
    QCOMPARE(coarse.settings().integrationMethod(), IntegrationMethod::RungeKutta4);
    QCOMPARE(coarse.times().size(), 5);
    const EntityId stock = coarseDocument.findByName("stock")->id();
    const double analytic = std::exp(1.0);
    expectNear(coarse.series("stock").back(), analytic, 0.001);

    Document fineDocument = exponentialDocument(0.125);
    QVERIFY(fineDocument.setSimulationSettings({0.0, 1.0, 0.125, 0.125, IntegrationMethod::RungeKutta4}));
    const SimulationRun fine = runModel(fineDocument);
    QCOMPARE(fine.times().size(), 9);
    const double coarseError = std::abs(coarse.series("stock").back() - analytic);
    const double fineError = std::abs(fine.series("stock").back() - analytic);
    QVERIFY(coarseError > fineError * 14.0);
    QVERIFY(coarseError < fineError * 18.0);

    Document timeDocument;
    const EntityId timeStock = timeDocument.createVariable(ElementKind::Stock);
    const EntityId cloud = timeDocument.createCloud();
    const EntityId timeFlow = timeDocument.createFlow(cloud, timeStock);
    timeDocument.setInitialEquation(timeStock, "0");
    timeDocument.setEquation(timeFlow, "TIME");
    QVERIFY(timeDocument.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4}));
    const SimulationRun timeRun = runModel(timeDocument);
    QCOMPARE(timeRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(timeRun.series("stock1"), (QVector<double> {0.0, 0.5}));
}

void TestSimulation::rungeKutta4StageFailure()
{
    Document document;
    const EntityId stock = document.createVariable(ElementKind::Stock);
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.setInitialEquation(stock, "1");
    document.setEquation(flow, "1 / (TIME - 0.5)");
    QVERIFY(document.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4}));
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Failed);
    QCOMPARE(run.times(), (QVector<double> {0.0}));
    QCOMPARE(run.series("stock1"), (QVector<double> {1.0}));
    QCOMPARE(run.endTime(), std::optional<double>(0.5));
    QVERIFY(!run.issues().isEmpty());
    QCOMPARE(run.issues().front().code, QStringLiteral("non-finite-simulation-value"));
}

void TestSimulation::unifiedRunMetadata()
{
    const Document document = exponentialDocument(1.0);
    const SimulationRun numerical = runModel(document);
    const EntityId stock = document.findByName("stock")->id();
    const EntityId flow = document.findByName("flow1")->id();
    SimulationRunMetadata metadata;
    metadata.id = 42;
    metadata.name = "experiment";
    metadata.modelRevision = 7;
    metadata.variables = {RunVariableInfo(stock, "stock", "stock", "unit", ElementKind::Stock, false),
        RunVariableInfo(flow, "Flow1", "flow1", "unit", ElementKind::Flow, false)};
    metadata.causes.insert(stock, {flow});
    const SimulationRun identified = numerical.withMetadata(std::move(metadata));

    QCOMPARE(identified.id(), RunId(42));
    QCOMPARE(identified.name(), QString("experiment"));
    QCOMPARE(identified.modelRevision(), quint64(7));
    QCOMPARE(identified.variables().size(), 2);
    QCOMPARE(identified.variables().front().nameKey(), QString("stock"));
    QCOMPARE(identified.causes("stock"), QVector<QString> {"flow1"});
    QCOMPARE(identified.status(), numerical.status());
    QCOMPARE(identified.times(), numerical.times());
    QCOMPARE(identified.series("stock"), numerical.series("stock"));
    QCOMPARE(numerical.id(), RunId(0));
    QVERIFY(numerical.name().isEmpty());
    QCOMPARE(numerical.modelRevision(), quint64(0));
    QVERIFY(!numerical.variables().isEmpty());
    QVERIFY(numerical.causes("stock").isEmpty());
}

void TestSimulation::scalarLiteralRunInputs()
{
    Document document;
    const EntityId initial = document.createVariable(ElementKind::Variable);
    const EntityId rate = document.createVariable(ElementKind::Variable);
    const EntityId cached = document.createVariable(ElementKind::Variable);
    const EntityId stock = document.createVariable(ElementKind::Stock);
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.rename(initial, "start_value");
    document.rename(rate, "rate");
    document.rename(cached, "initial_rate");
    document.rename(stock, "stock");
    document.setEquation(initial, "2");
    document.setEquation(rate, "+3");
    document.setEquation(cached, "INITIAL(rate)");
    document.setInitialEquation(stock, "start_value");
    document.setEquation(flow, "rate");
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    QVERIFY(compiled.plan->isLiteralVariable(initial));
    QVERIFY(compiled.plan->isScalarLiteralVariable(initial));
    QVERIFY(!compiled.plan->isScalarLiteralVariable(cached));
    const int rateSlot = compiled.plan->outputOrder().indexOf(rate);
    QVERIFY(rateSlot >= 0);
    for (const SimulationTask &task : compiled.plan->evaluationTasks())
        QVERIFY(task.kind != SimulationTaskKind::EvaluateVariable || task.variable != static_cast<StateSlot>(rateSlot));

    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, method});
        const SimulationCompileResult methodCompiled = compileSimulation(document);
        QVERIFY(methodCompiled.plan);
        const SimulationRun original = SimulationRunner(*methodCompiled.plan).run();
        QCOMPARE(original.status(), SimulationRunStatus::Completed);
        QCOMPARE(original.series("stock"), (QVector<double> {2.0, 5.0, 8.0}));
        QCOMPARE(original.series("initial_rate"), (QVector<double> {3.0, 3.0, 3.0}));
        QCOMPARE(original.scalarLiteralValue("rate").value_or(0.0), 3.0);

        const SimulationLiteralValues updated {{initial, -1.0}, {rate, 0.5}};
        const SimulationRun changed = SimulationRunner(*methodCompiled.plan, updated).run();
        QCOMPARE(changed.status(), SimulationRunStatus::Completed);
        QCOMPARE(changed.series("stock"), (QVector<double> {-1.0, -0.5, 0.0}));
        QCOMPARE(changed.series("initial_rate"), (QVector<double> {0.5, 0.5, 0.5}));
        QCOMPARE(changed.scalarLiteralValue("start_value").value_or(0.0), -1.0);
        QCOMPARE(changed.scalarLiteralValue("rate").value_or(0.0), 0.5);
        QVERIFY(!changed.scalarLiteralValue("initial_rate"));
        QCOMPARE(original.series("stock"), (QVector<double> {2.0, 5.0, 8.0}));
        QCOMPARE(original.scalarLiteralValue("rate").value_or(0.0), 3.0);

        const SimulationRun missing = SimulationRunner(*methodCompiled.plan, {{rate, 1.0}}).run();
        QCOMPARE(missing.status(), SimulationRunStatus::Failed);
        QVERIFY(!missing.issues().isEmpty());
        QCOMPARE(missing.issues().front().code, QStringLiteral("invalid-scalar-literal"));
        SimulationLiteralValues nonFinite = updated;
        nonFinite[rate] = std::numeric_limits<double>::infinity();
        const SimulationRun invalid = SimulationRunner(*methodCompiled.plan, nonFinite).run();
        QCOMPARE(invalid.status(), SimulationRunStatus::Failed);
        QCOMPARE(invalid.issues().front().code, QStringLiteral("invalid-scalar-literal"));
    }
}

void TestSimulation::seriesValueSemantics()
{
    QVector<double> scalar;
    {
        const Document document = exponentialDocument(0.5);
        const SimulationRun run = runModel(document);
        scalar = run.series("stock");
        QCOMPARE(scalar.size(), 3);
        QVector<double> detached = scalar;
        detached[0] = 99.0;
        QCOMPARE(run.series("stock").front(), 1.0);
        QCOMPARE(scalar.front(), 1.0);
        QVERIFY(run.series("missing").isEmpty());
    }
    QCOMPARE(scalar.size(), 3);
    QCOMPARE(scalar.front(), 1.0);

    QVector<ArrayValue> arrays;
    {
        Document document;
        document.defineDimension("N", 2);
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, "stock");
        document.setDimensions(id, {"N"});
        document.setEquation(id, "1");
        document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
        const SimulationRun run = runModel(document);
        arrays = run.arraySeries("stock");
        QCOMPARE(arrays.size(), 1);
        arrays[0].values()[0] = 9.0;
        QCOMPARE(run.arraySeries("stock").front().values().front(), 1.0);
    }
    QCOMPARE(arrays.size(), 1);
    QCOMPARE(arrays.front().values(), (QVector<double> {9.0, 1.0}));
}

void TestSimulation::referenceBindingSemantics()
{
    Document special;
    const EntityId stock = special.createVariable(ElementKind::Stock);
    const EntityId cloud = special.createCloud();
    const EntityId flow = special.createFlow(cloud, stock);
    const EntityId namedTime = special.createVariable(ElementKind::Variable);
    QVERIFY(!special.rename(namedTime, "time"));
    special.setEquation(namedTime, "100");
    const EntityId observed = special.createVariable(ElementKind::Variable);
    special.rename(observed, "observed");
    special.setEquation(observed, "time");
    special.setInitialEquation(stock, "0");
    special.setEquation(flow, "1");
    special.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun specialRun = runModel(special);
    QCOMPARE(specialRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(specialRun.series("observed"), (QVector<double> {0.0, 1.0}));

    Document dimensions;
    dimensions.defineDimension("Kind", {"First", "Second"});
    const EntityId selected = dimensions.createVariable(ElementKind::Variable);
    dimensions.rename(selected, "selected");
    dimensions.setEquation(selected, "Kind.Second");
    const EntityId current = dimensions.createVariable(ElementKind::Variable);
    dimensions.rename(current, "current");
    dimensions.setDimensions(current, {"Kind"});
    dimensions.setEquation(current, "Kind");
    dimensions.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun dimensionRun = runModel(dimensions);
    QCOMPARE(dimensionRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(dimensionRun.series("selected"), (QVector<double> {2.0}));
    const QVector<ArrayValue> currentValues = dimensionRun.arraySeries("current");
    QCOMPARE(currentValues.size(), 1);
    QCOMPARE(currentValues.front().values(), (QVector<double> {1.0, 2.0}));
}

void TestSimulation::boundAstOwnershipAndMacroRecursion()
{
    Document document;
    MacroDefinitionData twice;
    twice.displayName = "Twice";
    twice.parameters = {{"x", {}}};
    twice.equations = {{"Twice", "x * 2"}};
    QVERIFY(document.defineMacro(twice));
    const EntityId output = document.createVariable(ElementKind::Variable);
    QVERIFY(document.rename(output, "output"));
    QVERIFY(document.setEquation(output, "Twice(5)"));
    QVERIFY(document.setSimulationSettings({0.0, 0.0, 1.0, 1.0}));

    const ModelElement *model = static_cast<const ModelElement *>(document.find(output));
    const FormulaNode *sourceRoot = model->formula().root();
    const std::size_t sourceNodes = formulaNodeCount(sourceRoot);
    const MacroDefinition *sourceMacro = document.findMacro("Twice", 1);
    const FormulaNode *sourceMacroRoot = sourceMacro->equations().front().formula().root();
    const std::size_t sourceMacroNodes = formulaNodeCount(sourceMacroRoot);
    SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY2(compiled.plan, "Compilation failed");
    expectMatchingAnalysisReferences(document, *compiled.plan);
    QVERIFY(model->formula().root() == sourceRoot);
    QCOMPARE(formulaNodeCount(sourceRoot), sourceNodes);
    QCOMPARE(model->equation(), QString("Twice(5)"));
    QVERIFY(sourceMacro->equations().front().formula().root() == sourceMacroRoot);
    QCOMPARE(formulaNodeCount(sourceMacroRoot), sourceMacroNodes);
    QCOMPARE(sourceMacro->equations().front().formula().source(), twice.equations.front().equation);

    SimulationPlan moved = std::move(*compiled.plan);
    const SimulationRun run = SimulationRunner(moved).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("output"), QVector<double> {10.0});
    QCOMPARE(model->formula().root(), sourceRoot);
    QCOMPARE(sourceMacro->equations().front().formula().root(), sourceMacroRoot);

    Document recursive;
    MacroDefinitionData fact;
    fact.displayName = "Fact";
    fact.parameters = {{"x", {}}};
    fact.equations = {{"Fact", "IF x <= 1 THEN 1 ELSE x * Fact(x - 1)"}};
    QVERIFY(recursive.defineMacro(fact));
    const EntityId recursiveOutput = recursive.createVariable(ElementKind::Variable);
    recursive.setEquation(recursiveOutput, "Fact(5)");
    const SimulationCompileResult rejected = compileSimulation(recursive);
    QVERIFY(!rejected.plan);
    QVERIFY(hasIssue(rejected, "recursive-macro"));
}

void TestSimulation::lookupDefinitions()
{
    const auto continuous = LookupDefinition::create({0.0, 1.0, 2.0}, {0.0, 2.0, 4.0}, LookupKind::Continuous);
    QVERIFY(continuous);
    expectNear(continuous->evaluate(-1.0), 0.0, 1e-12);
    expectNear(continuous->evaluate(0.5), 1.0, 1e-12);
    expectNear(continuous->evaluate(2.5), 4.0, 1e-12);

    const auto extrapolate = LookupDefinition::create({0.0, 1.0, 2.0}, {0.0, 2.0, 4.0}, LookupKind::Extrapolate);
    QVERIFY(extrapolate);
    expectNear(extrapolate->evaluate(-1.0), -2.0, 1e-12);
    expectNear(extrapolate->evaluate(2.5), 5.0, 1e-12);

    const auto discrete = LookupDefinition::create({0.0, 1.0, 2.0}, {0.0, 2.0, 2.0}, LookupKind::Discrete);
    QVERIFY(discrete);
    QCOMPARE(discrete->evaluate(0.5), 0.0);
    QCOMPARE(discrete->evaluate(1.5), 2.0);
    QCOMPARE(discrete->evaluate(-1.0), 0.0);
    QCOMPARE(discrete->evaluate(3.0), 2.0);

    QVERIFY(!LookupDefinition::create({}, {}, LookupKind::Continuous));
    QVERIFY(!LookupDefinition::create({0.0}, {1.0, 2.0}, LookupKind::Continuous));
    QVERIFY(!LookupDefinition::create({0.0, 0.0}, {1.0, 2.0}, LookupKind::Continuous));
    QVERIFY(!LookupDefinition::create({0.0, 1.0}, {1.0, 2.0}, LookupKind::Discrete));
    QVERIFY(!LookupDefinition::create({0.0, 1.0}, {1.0, std::numeric_limits<double>::infinity()}, LookupKind::Continuous));
    QVERIFY(std::isnan(continuous->evaluate(std::numeric_limits<double>::quiet_NaN())));

    const auto inverse = LookupDefinition::create({0.0, 1.0, 3.0}, {0.0, 1.0, 2.0}, LookupKind::Continuous);
    QVERIFY(inverse);
    expectNear(inverse->invert(0.5), 0.5, 1e-12);
    expectNear(inverse->invert(1.5), 2.0, 1e-12);
    QVERIFY(isMissingValue(inverse->invert(-1.0)));
    QVERIFY(isMissingValue(inverse->invert(3.0)));
    QVERIFY(isMissingValue(inverse->invert(missingValue())));
    expectNear(inverse->invertExtrapolate(3.0), 5.0, 1e-12);
    expectNear(inverse->invertExtrapolate(-1.0), -1.0, 1e-12);
    QVERIFY(isMissingValue(inverse->invertExtrapolate(missingValue())));

    const auto nonMonotonic = LookupDefinition::create({0.0, 1.0, 2.0, 3.0}, {0.0, 1.0, 0.0, 1.0},
        LookupKind::Continuous);
    QVERIFY(nonMonotonic);
    expectNear(nonMonotonic->invert(0.5), 0.5, 1e-12);
    const auto discreteInverse = LookupDefinition::create({0.0, 1.0, 2.0}, {0.0, 2.0, 2.0}, LookupKind::Discrete);
    QVERIFY(discreteInverse);
    expectNear(discreteInverse->invert(2.0), 1.0, 1e-12);
    QVERIFY(isMissingValue(discreteInverse->invert(1.0)));

    const auto slopes = LookupDefinition::create({0.0, 1.0, 2.0}, {1.0, 1.0, 3.0}, LookupKind::Continuous);
    QVERIFY(slopes);
    expectNear(slopes->slope(0.5, 0), 0.0, 1e-12);
    expectNear(slopes->slope(1.0, 0), 1.0, 1e-12);
    expectNear(slopes->slope(1.5, 0), 2.0, 1e-12);
    expectNear(slopes->slope(-1.0, 0), 0.0, 1e-12);
    expectNear(slopes->slope(-1.0, 1), 0.0, 1e-12);
    expectNear(slopes->slope(3.0, 1), 2.0, 1e-12);
    QVERIFY(isMissingValue(slopes->slope(-1.0, -1)));
    QVERIFY(isMissingValue(slopes->slope(missingValue(), 0)));
}

void TestSimulation::lookupSimulation()
{
    Document document;
    const EntityId stock = document.createVariable(ElementKind::Stock);
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.setInitialEquation(stock, "0");
    const EntityId lookup = document.createLookup();
    QVERIFY(document.rename(lookup, "Rate Table"));
    QVERIFY(document.setLookup(lookup, LookupDefinition::create({0.0, 2.0}, {0.0, 4.0}, LookupKind::Continuous)));
    document.setEquation(flow, "\"Rate Table\"(TIME)");
    document.setSimulationSettings({0.0, 2.0, 0.5, 0.5});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("flow1"), (QVector<double> {0.0, 1.0, 2.0, 3.0, 4.0}));
    for (const RunVariableInfo &variable : run.variables())
        QVERIFY(variable.kind() != ElementKind::Lookup);

    Document inlineDocument;
    const EntityId input = inlineDocument.createVariable(ElementKind::Variable);
    inlineDocument.rename(input, "input");
    inlineDocument.setEquation(input, "TIME");
    const EntityId output = inlineDocument.createVariable(ElementKind::Variable);
    inlineDocument.rename(output, "output");
    inlineDocument.setEquation(output, "input");
    QVERIFY(inlineDocument.setLookup(output,
        LookupDefinition::create({0.0, 2.0}, {0.0, 4.0}, LookupKind::Continuous)));
    inlineDocument.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun inlineRun = runModel(inlineDocument);
    QCOMPARE(inlineRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(inlineRun.series("output"), (QVector<double> {0.0, 2.0, 4.0}));

    Document arrayDocument;
    arrayDocument.defineDimension("N", 2);
    const EntityId arrayInput = arrayDocument.createVariable(ElementKind::Variable);
    arrayDocument.rename(arrayInput, "input");
    arrayDocument.setDimensions(arrayInput, {"N"});
    arrayDocument.setEquation(arrayInput, "1");
    const EntityId arrayLookup = arrayDocument.createLookup();
    arrayDocument.rename(arrayLookup, "Rate Table");
    arrayDocument.setLookup(arrayLookup,
        LookupDefinition::create({0.0, 1.0}, {0.0, 2.0}, LookupKind::Continuous));
    const EntityId called = arrayDocument.createVariable(ElementKind::Variable);
    arrayDocument.rename(called, "called");
    arrayDocument.setDimensions(called, {"N"});
    arrayDocument.setEquation(called, "\"Rate Table\"(input)");
    const EntityId inlined = arrayDocument.createVariable(ElementKind::Variable);
    arrayDocument.rename(inlined, "inlined");
    arrayDocument.setDimensions(inlined, {"N"});
    arrayDocument.setEquation(inlined, "input");
    arrayDocument.setLookup(inlined,
        LookupDefinition::create({0.0, 1.0}, {0.0, 3.0}, LookupKind::Continuous));
    arrayDocument.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun arrayRun = runModel(arrayDocument);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("called").front().values(), (QVector<double> {2.0, 2.0}));
    QCOMPARE(arrayRun.arraySeries("inlined").front().values(), (QVector<double> {3.0, 3.0}));
    QCOMPARE(arrayRun.arraySeries("input").front().values(), (QVector<double> {1.0, 1.0}));
}

void TestSimulation::lookupOperations()
{
    Document document;
    const EntityId lookup = document.createLookup();
    document.rename(lookup, "Table");
    document.setLookup(lookup, LookupDefinition::create({0.0, 1.0, 2.0}, {1.0, 1.0, 2.0}, LookupKind::Continuous));
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("forward", "lookup_forward(Table, 1.5)");
    add("backward", "lookup_backward(Table, 1.5)");
    add("extrapolate", "lookup_extrapolate(Table, 2.5)");
    add("area", "lookup_area(Table, 0.5, 2.5)");
    add("outside", "lookup_area(Table, 2, 4)");
    add("invert", "lookup_invert(Table, 1)");
    add("invert_missing", "lookup_invert(Table, 3)");
    add("slope_mid", "lookup_slope(Table, 1.5, 0)");
    add("slope_vertex", "lookup_slope(Table, 1, 0)");
    add("slope_outside", "lookup_slope(Table, 2.5, 1)");
    add("slope_missing", "lookup_slope(Table, 2.5, -1)");
    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("forward"), QVector<double> {2.0});
    QCOMPARE(run.series("backward"), QVector<double> {1.0});
    QCOMPARE(run.series("extrapolate"), QVector<double> {2.5});
    QCOMPARE(run.series("area"), QVector<double> {3.0});
    QCOMPARE(run.series("outside"), QVector<double> {4.0});
    QCOMPARE(run.series("invert"), QVector<double> {0.0});
    QVERIFY(isMissingValue(run.series("invert_missing").front()));
    QCOMPARE(run.series("slope_mid"), QVector<double> {1.0});
    QCOMPARE(run.series("slope_vertex"), QVector<double> {0.5});
    QCOMPARE(run.series("slope_outside"), QVector<double> {1.0});
    QVERIFY(isMissingValue(run.series("slope_missing").front()));

    Document array;
    array.defineDimension("N", 2);
    const EntityId arrayLookup = array.createLookup();
    array.setLookup(arrayLookup, LookupDefinition::create({0.0, 1.0, 2.0}, {1.0, 1.0, 2.0}, LookupKind::Continuous));
    const EntityId input = array.createVariable(ElementKind::Variable);
    array.rename(input, "input");
    array.setDimensions(input, {"N"});
    array.setEquation(input, "0.5,1.5");
    const EntityId output = array.createVariable(ElementKind::Variable);
    array.rename(output, "output");
    array.setDimensions(output, {"N"});
    array.setEquation(output, "lookup_forward(Lookup1, input)");
    const EntityId slopeOutput = array.createVariable(ElementKind::Variable);
    array.rename(slopeOutput, "slope_output");
    array.setDimensions(slopeOutput, {"N"});
    array.setEquation(slopeOutput, "lookup_slope(Lookup1, input, 0)");
    array.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun arrayRun = runModel(array);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("output").front().values(), (QVector<double> {1.0, 2.0}));
    QCOMPARE(arrayRun.arraySeries("slope_output").front().values(), (QVector<double> {0.0, 1.0}));

    Document invalid;
    const EntityId ordinary = invalid.createVariable(ElementKind::Variable);
    invalid.rename(ordinary, "ordinary");
    invalid.setEquation(ordinary, "1");
    const EntityId invalidOutput = invalid.createVariable(ElementKind::Variable);
    invalid.setEquation(invalidOutput, "lookup_area(ordinary, 0, 1)");
    QVERIFY(hasIssue(compileSimulation(invalid), "invalid-lookup-operand"));

    Document invalidMode;
    const EntityId modeLookup = invalidMode.createLookup();
    invalidMode.setLookup(modeLookup, LookupDefinition::create({0.0, 1.0}, {0.0, 1.0}, LookupKind::Continuous));
    const EntityId modeOutput = invalidMode.createVariable(ElementKind::Variable);
    invalidMode.setEquation(modeOutput, "lookup_slope(Lookup1, 0.5, 2)");
    QCOMPARE(runModel(invalidMode).status(), SimulationRunStatus::Failed);
}

void TestSimulation::stateNaBoundaries()
{
    const QVector<QString> equations {
        QStringLiteral("DELAY1(:NA:,1)"), QStringLiteral("DELAY1(1,:NA:)"), QStringLiteral("DELAY1(1,1,:NA:)"),
        QStringLiteral("INTEG(:NA:,0)"), QStringLiteral("INTEG(1,:NA:)"),
        QStringLiteral("FORECAST(:NA:,1,1)"), QStringLiteral("FORECAST(1,:NA:,1)"),
        QStringLiteral("FORECAST(1,1,:NA:)"), QStringLiteral("TREND(:NA:,1,0)"),
        QStringLiteral("TREND(1,:NA:,0)"), QStringLiteral("TREND(1,1,:NA:)"),
        QStringLiteral("NPV(:NA:,0.1,0,1)"), QStringLiteral("NPV(1,:NA:,0,1)"),
        QStringLiteral("NPV(1,0.1,:NA:,1)"), QStringLiteral("NPV(1,0.1,0,:NA:)"),
        QStringLiteral("NPVE(1,:NA:,0,1)")
    };
    for (const QString &equation : equations) {
        Document document;
        const EntityId output = document.createVariable(ElementKind::Variable);
        document.rename(output, "output");
        document.setEquation(output, equation);
        document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
        const SimulationCompileResult compiled = compileSimulation(document);
        QVERIFY2(compiled.plan, qPrintable(equation));
        QCOMPARE(SimulationRunner(*compiled.plan).run().status(), SimulationRunStatus::Failed);
    }

    Document order;
    const EntityId orderInput = order.createVariable(ElementKind::Variable);
    order.rename(orderInput, "order_input");
    order.setEquation(orderInput, ":NA:");
    const EntityId orderOutput = order.createVariable(ElementKind::Variable);
    order.rename(orderOutput, "output");
    order.setEquation(orderOutput, "DELAY_N(1,1,0,order_input)");
    order.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationCompileResult orderCompiled = compileSimulation(order);
    QVERIFY(!orderCompiled.plan);
    QVERIFY(!orderCompiled.issues.isEmpty());

    Document array;
    array.defineDimension("N", 2);
    const EntityId input = array.createVariable(ElementKind::Variable);
    array.rename(input, "input");
    array.setDimensions(input, {"N"});
    array.setEquation(input, "1,:NA:");
    const EntityId output = array.createVariable(ElementKind::Variable);
    array.rename(output, "output");
    array.setDimensions(output, {"N"});
    array.setEquation(output, "DELAY1(input,1)");
    array.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationCompileResult arrayCompiled = compileSimulation(array);
    QVERIFY(arrayCompiled.plan);
    QCOMPARE(SimulationRunner(*arrayCompiled.plan).run().status(), SimulationRunStatus::Failed);

    Document cached;
    const EntityId initial = cached.createVariable(ElementKind::Variable);
    cached.rename(initial, "cached_initial");
    cached.setEquation(initial, "INITIAL(:NA:)");
    const EntityId cachedInput = cached.createVariable(ElementKind::Variable);
    cached.rename(cachedInput, "input");
    cached.setEquation(cachedInput, "IF TIME = 0 THEN :NA: ELSE 1");
    const EntityId previous = cached.createVariable(ElementKind::Variable);
    cached.rename(previous, "previous_value");
    cached.setEquation(previous, "PREVIOUS(input,0)");
    cached.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun cachedRun = runModel(cached);
    QCOMPARE(cachedRun.status(), SimulationRunStatus::Completed);
    QVERIFY(isMissingValue(cachedRun.series("cached_initial").back()));
    QVERIFY(isMissingValue(cachedRun.series("previous_value").back()));
}

void TestSimulation::cachedValueNaBoundaries()
{
    Document cached;
    const auto add = [&cached](const QString &name, const QString &equation) {
        const EntityId id = cached.createVariable(ElementKind::Variable);
        cached.rename(id, name);
        cached.setEquation(id, equation);
    };
    add("cached_initial", "INITIAL(:NA:)");
    add("cached_reinitial", "REINITIAL(:NA:)");
    add("input", "IF TIME = 0 THEN :NA: ELSE 2");
    add("sampled_input", "sample_if_true(1,input,0)");
    add("sampled_initial", "sample_if_true(0,1,:NA:)");
    add("previous_input", "PREVIOUS(input,:NA:)");
    cached.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun cachedRun = runModel(cached);
    QCOMPARE(cachedRun.status(), SimulationRunStatus::Completed);
    for (const QString &name : {QStringLiteral("cached_initial"), QStringLiteral("cached_reinitial"),
             QStringLiteral("sampled_initial")}) {
        const QVector<double> values = cachedRun.series(name);
        QCOMPARE(values.size(), 3);
        for (const double value : values)
            QVERIFY(isMissingValue(value));
    }
    const QVector<double> sampled = cachedRun.series("sampled_input");
    QCOMPARE(sampled.size(), 3);
    QVERIFY(isMissingValue(sampled[0]));
    QCOMPARE(sampled[1], 2.0);
    QCOMPARE(sampled[2], 2.0);
    const QVector<double> previous = cachedRun.series("previous_input");
    QCOMPARE(previous.size(), 3);
    QVERIFY(isMissingValue(previous[0]));
    QVERIFY(isMissingValue(previous[1]));
    QCOMPARE(previous[2], 2.0);

    Document arrays;
    arrays.defineDimension("N", 2);
    const auto addArray = [&arrays](const QString &name, const QString &equation) {
        const EntityId id = arrays.createVariable(ElementKind::Variable);
        arrays.rename(id, name);
        arrays.setDimensions(id, {"N"});
        arrays.setEquation(id, equation);
    };
    addArray("input", "2,:NA:");
    addArray("initial_values", "3,:NA:");
    addArray("sampled", "sample_if_true(1,input,0)");
    addArray("initialized", "sample_if_true(0,1,initial_values)");
    arrays.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> sampledArrays = arrayRun.arraySeries("sampled");
    const QVector<ArrayValue> initializedArrays = arrayRun.arraySeries("initialized");
    QCOMPARE(sampledArrays.size(), 1);
    QCOMPARE(initializedArrays.size(), 1);
    QCOMPARE(sampledArrays.front().values()[0], 2.0);
    QVERIFY(isMissingValue(sampledArrays.front().values()[1]));
    QCOMPARE(initializedArrays.front().values()[0], 3.0);
    QVERIFY(isMissingValue(initializedArrays.front().values()[1]));

    const QString conditionError = QStringLiteral("NA is not supported as a SAMPLE IF TRUE condition");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        Document scalar;
        const EntityId condition = scalar.createVariable(ElementKind::Variable);
        scalar.rename(condition, "condition");
        scalar.setEquation(condition, "IF TIME = 0 THEN 0 ELSE :NA:");
        const EntityId output = scalar.createVariable(ElementKind::Variable);
        scalar.rename(output, "output");
        scalar.setEquation(output, "sample_if_true(condition,TIME + 1,7)");
        scalar.setSimulationSettings({0.0, 2.0, 1.0, 1.0, method});
        const SimulationRun scalarRun = runModel(scalar);
        QCOMPARE(scalarRun.status(), SimulationRunStatus::Failed);
        QCOMPARE(scalarRun.times(), (QVector<double> {0.0}));
        QCOMPARE(scalarRun.series("output"), (QVector<double> {7.0}));
        QVERIFY(!scalarRun.issues().isEmpty());
        QVERIFY(scalarRun.issues().back().message.contains(conditionError));

        Document array;
        array.defineDimension("N", 2);
        const EntityId arrayCondition = array.createVariable(ElementKind::Variable);
        array.rename(arrayCondition, "condition");
        array.setDimensions(arrayCondition, {"N"});
        array.setEquation(arrayCondition, "0,:NA:");
        const EntityId arrayOutput = array.createVariable(ElementKind::Variable);
        array.rename(arrayOutput, "output");
        array.setDimensions(arrayOutput, {"N"});
        array.setEquation(arrayOutput, "sample_if_true(condition,1,7)");
        array.setSimulationSettings({0.0, 1.0, 1.0, 1.0, method});
        const SimulationRun failedArrayRun = runModel(array);
        QCOMPARE(failedArrayRun.status(), SimulationRunStatus::Failed);
        QVERIFY(failedArrayRun.times().isEmpty());
        QVERIFY(!failedArrayRun.issues().isEmpty());
        QVERIFY(failedArrayRun.issues().back().message.contains(conditionError));
    }
}

void TestSimulation::timeFunctionBoundaries()
{
    Document document;
    const auto addVariable = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        QVERIFY(document.rename(id, name));
        document.setEquation(id, equation);
    };
    addVariable("step_output", "STEP(2, 1)");
    addVariable("pulse_output", "vensim_pulse(1, 1)");
    addVariable("zero_width_output", "vensim_pulse(1, 0)");
    addVariable("xmile_single", "PULSE(2, 1)");
    addVariable("xmile_repeating", "PULSE(3, 1, 2)");
    addVariable("xmile_zero_interval", "PULSE(4, 2, 0)");
    addVariable("train_output", "pulse_train(1, 1, 2, 3)");
    addVariable("single_output", "pulse_train(1, 1, 0, 4)");
    addVariable("ramp_output", "RAMP(2, 1, 3)");
    document.setSimulationSettings({0.0, 4.0, 0.5, 0.5});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("step_output"), (QVector<double> {0.0, 0.0, 2.0, 2.0, 2.0, 2.0, 2.0, 2.0, 2.0}));
    QCOMPARE(run.series("pulse_output"), (QVector<double> {0.0, 0.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0}));
    QCOMPARE(run.series("zero_width_output"), (QVector<double> {0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}));
    QCOMPARE(run.series("xmile_single"), (QVector<double> {0.0, 0.0, 4.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}));
    QCOMPARE(run.series("xmile_repeating"), (QVector<double> {0.0, 0.0, 6.0, 0.0, 0.0, 0.0, 6.0, 0.0, 0.0}));
    QCOMPARE(run.series("xmile_zero_interval"), (QVector<double> {0.0, 0.0, 0.0, 0.0, 8.0, 0.0, 0.0, 0.0, 0.0}));
    QCOMPARE(run.series("train_output"), (QVector<double> {0.0, 0.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0}));
    QCOMPARE(run.series("single_output"), (QVector<double> {0.0, 0.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0}));
    QCOMPARE(run.series("ramp_output"), (QVector<double> {0.0, 0.0, 0.0, 1.0, 2.0, 3.0, 4.0, 4.0, 4.0}));

    document.setSimulationSettings({0.0, 4.0, 0.5, 0.5, IntegrationMethod::RungeKutta4});
    const SimulationRun rk4 = runModel(document);
    QCOMPARE(rk4.status(), SimulationRunStatus::Completed);
    for (const QString &name : {QStringLiteral("step_output"), QStringLiteral("pulse_output"), QStringLiteral("zero_width_output"),
             QStringLiteral("xmile_single"), QStringLiteral("xmile_repeating"), QStringLiteral("xmile_zero_interval"),
             QStringLiteral("train_output"), QStringLiteral("single_output"), QStringLiteral("ramp_output")})
        QCOMPARE(rk4.series(name), run.series(name));

    Document array;
    array.defineDimension("N", 2);
    const EntityId height = array.createVariable(ElementKind::Variable);
    array.rename(height, "height");
    array.setDimensions(height, {"N"});
    array.setEquation(height, "2,3");
    const EntityId start = array.createVariable(ElementKind::Variable);
    array.rename(start, "start");
    array.setDimensions(start, {"N"});
    array.setEquation(start, "0,1");
    const EntityId output = array.createVariable(ElementKind::Variable);
    array.rename(output, "output");
    array.setDimensions(output, {"N"});
    array.setEquation(output, "STEP(height, start)");
    const EntityId pulse = array.createVariable(ElementKind::Variable);
    array.rename(pulse, "array_pulse");
    array.setDimensions(pulse, {"N"});
    array.setEquation(pulse, "PULSE(height, start)");
    array.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun arrayRun = runModel(array);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("output").at(0).values(), (QVector<double> {2.0, 0.0}));
    QCOMPARE(arrayRun.arraySeries("output").at(1).values(), (QVector<double> {2.0, 3.0}));
    QCOMPARE(arrayRun.arraySeries("array_pulse").at(0).values(), (QVector<double> {2.0, 0.0}));
    QCOMPARE(arrayRun.arraySeries("array_pulse").at(1).values(), (QVector<double> {0.0, 3.0}));
}

void TestSimulation::randomFunctionsReproducibility()
{
    Document document = randomDocument(100);
    const SimulationRun first = runModel(document);
    const SimulationRun second = runModel(document);
    for (const QString &name : {QStringLiteral("uniform"), QStringLiteral("normal_output"), QStringLiteral("lognormal_output"),
             QStringLiteral("poisson_output"), QStringLiteral("exponential_output")}) {
        QCOMPARE(first.status(), SimulationRunStatus::Completed);
        QCOMPARE(second.status(), SimulationRunStatus::Completed);
        QCOMPARE(first.series(name), second.series(name));
    }

    const EntityId noise = document.createVariable(ElementKind::Variable);
    QVERIFY(document.rename(noise, "NOISE SEED"));
    QVERIFY(document.setEquation(noise, "123456"));
    const SimulationRun changed = runModel(document);
    QVERIFY(changed.series("uniform") != first.series("uniform"));

    document.setSimulationSettings({0.0, 99.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun rk4 = runModel(document);
    QCOMPARE(rk4.status(), SimulationRunStatus::Completed);
    QVERIFY(rk4.series("uniform") != first.series("uniform"));

    Document independent;
    const auto add = [&independent](const QString &name, const QString &equation) {
        const EntityId id = independent.createVariable(ElementKind::Variable);
        independent.rename(id, name);
        independent.setEquation(id, equation);
    };
    add("first", "RANDOM(0, 1, 7)");
    add("second", "NORMAL(0, 1, 8)");
    independent.setSimulationSettings({0.0, 10.0, 1.0, 1.0});
    const SimulationRun base = runModel(independent);
    add("third", "EXPRND(1, 9)");
    const SimulationRun extended = runModel(independent);
    QCOMPARE(extended.series("first"), base.series("first"));
    QCOMPARE(extended.series("second"), base.series("second"));

    Document arrays;
    arrays.defineDimension("N", 4);
    const EntityId values = arrays.createVariable(ElementKind::Variable);
    arrays.rename(values, "values");
    arrays.setDimensions(values, {"N"});
    arrays.setEquation(values, "RANDOM(0, 1)");
    arrays.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    const QVector<double> samples = arrayRun.arraySeries("values").front().values();
    QCOMPARE(samples.size(), 4);
    if (samples[0] == samples[1] && samples[1] == samples[2] && samples[2] == samples[3])
        qInfo() << "array random samples" << samples;
    QVERIFY(samples[0] != samples[1] || samples[1] != samples[2] || samples[2] != samples[3]);

    Document macros;
    MacroDefinitionData noiseMacro;
    noiseMacro.displayName = "Noise";
    noiseMacro.parameters = {{"x", {}}};
    noiseMacro.equations = {{noiseMacro.displayName, "x + RANDOM(0, 1)"}};
    QVERIFY(macros.defineMacro(noiseMacro));
    const EntityId output = macros.createVariable(ElementKind::Variable);
    macros.rename(output, "output");
    macros.setEquation(output, "Noise(0) + Noise(0)");
    macros.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun macroFirst = runModel(macros);
    const SimulationRun macroSecond = runModel(macros);
    QCOMPARE(macroFirst.series("output"), macroSecond.series("output"));
    QVERIFY(macroFirst.series("output").front() != 0.0);
}

void TestSimulation::randomFunctionDistributionsAndErrors()
{
    const SimulationRun run = runModel(randomDocument());
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const auto uniform = meanVariance(run.series("uniform"));
    expectNear(uniform.first, 5.0, 0.15);
    expectNear(uniform.second, 100.0 / 12.0, 0.5);
    for (const double value : run.series("uniform"))
        QVERIFY(value > 0.0 && value < 10.0);
    const auto normal = meanVariance(run.series("normal_output"));
    expectNear(normal.first, 2.0, 0.05);
    expectNear(normal.second, 1.0, 0.08);
    const auto lognormal = meanVariance(run.series("lognormal_output"));
    expectNear(lognormal.first, 10.0, 0.15);
    expectNear(lognormal.second, 1.0, 0.2);
    const auto poisson = meanVariance(run.series("poisson_output"));
    expectNear(poisson.first, 3.0, 0.08);
    expectNear(poisson.second, 3.0, 0.25);
    for (const double value : run.series("poisson_output"))
        QVERIFY(value == std::floor(value));
    const auto exponential = meanVariance(run.series("exponential_output"));
    expectNear(exponential.first, 1.0, 0.08);
    expectNear(exponential.second, 1.0, 0.2);

    const auto checkKs = [](const QString &name, double statistic) {
        QVERIFY2(statistic < 0.02, qPrintable(name + ":" + QString::number(statistic)));
    };
    checkKs("uniform", ksStatistic(run.series("uniform"), [](double value) { return value / 10.0; }));
    checkKs("normal", ksStatistic(run.series("normal_output"), [](double value) { return normalCdf(value, 2.0, 1.0); }));
    const double sigmaSquared = std::log1p(0.01);
    const double mu = std::log(10.0) - sigmaSquared / 2.0;
    checkKs("lognormal", ksStatistic(run.series("lognormal_output"), [sigmaSquared, mu](double value) {
        return value <= 0.0 ? 0.0 : normalCdf(std::log(value), mu, std::sqrt(sigmaSquared));
    }));
    checkKs("poisson", ksStatistic(run.series("poisson_output"), [](double value) { return poissonCdf(value, 3.0); }, true));
    checkKs("exponential", ksStatistic(run.series("exponential_output"), [](double value) { return 1.0 - std::exp(-value); }));

    const QVector<QString> invalid {
        "RANDOM(1, 1)", "RANDOM(2, 1)", "NORMAL(0, -1)", "LOGNORMAL(0, 1)",
        "LOGNORMAL(-1, 0)", "POISSON(-1)", "EXPRND(0)", "RANDOM(0, 1, -1)",
        "RANDOM(0, 1, 0.5)", "RANDOM(0, 1, 1e20)", "RANDOM(0, 1, 1 / 0)"
    };
    for (const QString &equation : invalid) {
        Document document;
        const EntityId output = document.createVariable(ElementKind::Variable);
        document.rename(output, "output");
        document.setEquation(output, equation);
        document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
        SimulationCompileResult compiled = compileSimulation(document);
        if (compiled.plan) {
            const SimulationRun failed = SimulationRunner(*compiled.plan).run();
            QCOMPARE(failed.status(), SimulationRunStatus::Failed);
        } else {
            QVERIFY(!compiled.issues.isEmpty());
        }
    }

    Document dynamicSeed;
    const EntityId seed = dynamicSeed.createVariable(ElementKind::Variable);
    dynamicSeed.rename(seed, "NOISE SEED");
    dynamicSeed.setEquation(seed, "1 + 1");
    dynamicSeed.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    QVERIFY(hasIssue(compileSimulation(dynamicSeed), "invalid-noise-seed"));

    Document rng;
    const EntityId engine = rng.createVariable(ElementKind::Variable);
    rng.rename(engine, "NOISE RNG");
    rng.setEquation(engine, "1");
    rng.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    QVERIFY(hasIssue(compileSimulation(rng), "unsupported-noise-rng"));
}

void TestSimulation::extendedRandomContinuous()
{
    Document document;
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("uniform_alias", "RANDOM_UNIFORM(0, 10, 0)");
    add("zero_one", "RANDOM_01()");
    add("exponential", "RANDOM_EXPONENTIAL(0, 100, 0, 1, 0)");
    add("gamma", "RANDOM_GAMMA(0, 100, 2, 0, 1, 0)");
    add("weibull", "RANDOM_WEIBULL(0, 100, 2, 0, 1, 0)");
    document.setSimulationSettings({0.0, 9999.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(runModel(document).series("gamma"), run.series("gamma"));
    expectNear(meanVariance(run.series("uniform_alias")).first, 5.0, 0.15);
    expectNear(meanVariance(run.series("zero_one")).first, 0.5, 0.03);
    expectNear(meanVariance(run.series("exponential")).first, 1.0, 0.05);
    expectNear(meanVariance(run.series("gamma")).first, 2.0, 0.05);
    expectNear(meanVariance(run.series("gamma")).second, 2.0, 0.15);
    expectNear(meanVariance(run.series("weibull")).first, 1.0, 0.05);
    const double weibullScale = 1.0 / std::tgamma(1.5);
    const double weibullVariance = (std::tgamma(2.0) - std::tgamma(1.5) * std::tgamma(1.5))
        / (std::tgamma(1.5) * std::tgamma(1.5));
    expectNear(meanVariance(run.series("weibull")).second, weibullVariance, 0.2);
    QVERIFY(ksStatistic(run.series("exponential"), [](double value) {
        return 1.0 - std::exp(-value);
    }) < 0.02);
    QVERIFY(ksStatistic(run.series("weibull"), [weibullScale](double value) {
        return value <= 0.0 ? 0.0 : 1.0 - std::exp(-std::pow(value / weibullScale, 2.0));
    }) < 0.02);

    Document edges;
    const EntityId constant = edges.createVariable(ElementKind::Variable);
    edges.rename(constant, "constant");
    edges.setEquation(constant, "RANDOM_EXPONENTIAL(0, 10, 5, 0, 0)");
    const EntityId truncated = edges.createVariable(ElementKind::Variable);
    edges.rename(truncated, "truncated");
    edges.setEquation(truncated, "RANDOM_GAMMA(0, 1, 2, 5, 1, 0)");
    edges.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun edgeRun = runModel(edges);
    QCOMPARE(edgeRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(edgeRun.series("constant"), (QVector<double> {5.0, 5.0}));
    for (const double value : edgeRun.series("truncated"))
        QVERIFY(isMissingValue(value));

    for (const QString &equation : {QStringLiteral("RANDOM_EXPONENTIAL(1, 1, 0, 1, 0)"),
             QStringLiteral("RANDOM_WEIBULL(0, 1, 0, 0, 1, 0)"),
             QStringLiteral("RANDOM_GAMMA(0, 1, 2, 0, 1, -1)")}) {
        Document invalid;
        const EntityId output = invalid.createVariable(ElementKind::Variable);
        invalid.rename(output, "output");
        invalid.setEquation(output, equation);
        invalid.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
        QCOMPARE(runModel(invalid).status(), SimulationRunStatus::Failed);
    }

    Document arrays;
    arrays.defineDimension("N", 4);
    const EntityId values = arrays.createVariable(ElementKind::Variable);
    arrays.rename(values, "values");
    arrays.setDimensions(values, {"N"});
    arrays.setEquation(values, "RANDOM_WEIBULL(0, 100, 2, 0, 1, 0)");
    arrays.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("values").front().values(), runModel(arrays).arraySeries("values").front().values());
    QVERIFY(arrayRun.arraySeries("values").front().values().size() == 4);
}

void TestSimulation::extendedRandomDiscrete()
{
    Document document;
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("normal_extended", "RANDOM_NORMAL(-100, 100, 2, 1, 0)");
    add("binomial", "RANDOM_BINOMIAL(0, 100, 0.3, 10, 0, 1, 0)");
    add("negative", "RANDOM_NEGATIVE_BINOMIAL(0, 100, 0.3, 4, 0)");
    add("poisson_extended", "RANDOM_POISSON(0, 100, 3, 0, 1, 0)");
    add("transformed", "RANDOM_BINOMIAL(0, 100, 0.3, 2, 10, 2, 0)");
    document.setSimulationSettings({0.0, 9999.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(runModel(document).series("negative"), run.series("negative"));
    expectNear(meanVariance(run.series("normal_extended")).first, 2.0, 0.05);
    expectNear(meanVariance(run.series("normal_extended")).second, 1.0, 0.08);
    QVERIFY(ksStatistic(run.series("normal_extended"), [](double value) { return normalCdf(value, 2.0, 1.0); }) < 0.02);
    expectNear(meanVariance(run.series("binomial")).first, 3.0, 0.05);
    expectNear(meanVariance(run.series("binomial")).second, 2.1, 0.15);
    expectNear(meanVariance(run.series("negative")).first, 4.0 / 0.3, 0.25);
    expectNear(meanVariance(run.series("negative")).second, 4.0 * 0.7 / 0.09, 1.5);
    expectNear(meanVariance(run.series("poisson_extended")).first, 3.0, 0.08);
    expectNear(meanVariance(run.series("poisson_extended")).second, 3.0, 0.25);
    expectNear(meanVariance(run.series("transformed")).first, 11.2, 0.08);
    expectNear(meanVariance(run.series("transformed")).second, 1.68, 0.2);
    for (const QString &name : {QStringLiteral("binomial"), QStringLiteral("negative"), QStringLiteral("poisson")}) {
        for (const double value : run.series(name))
            QVERIFY(value == std::floor(value));
    }

    Document edges;
    const EntityId constantNormal = edges.createVariable(ElementKind::Variable);
    edges.rename(constantNormal, "constant_normal");
    edges.setEquation(constantNormal, "RANDOM_NORMAL(0, 10, 5, 0, 0)");
    const EntityId constantNegative = edges.createVariable(ElementKind::Variable);
    edges.rename(constantNegative, "constant_negative");
    edges.setEquation(constantNegative, "RANDOM_NEGATIVE_BINOMIAL(0, 10, 1, 4, 0)");
    const EntityId missing = edges.createVariable(ElementKind::Variable);
    edges.rename(missing, "missing");
    edges.setEquation(missing, "RANDOM_NORMAL(0, 1, 2, 0, 0)");
    edges.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun edgeRun = runModel(edges);
    QCOMPARE(edgeRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(edgeRun.series("constant_normal"), (QVector<double> {5.0, 5.0}));
    QCOMPARE(edgeRun.series("constant_negative"), (QVector<double> {4.0, 4.0}));
    for (const double value : edgeRun.series("missing"))
        QVERIFY(isMissingValue(value));

    for (const QString &equation : {QStringLiteral("RANDOM_NORMAL(0, 1, 0, -1, 0)"),
             QStringLiteral("RANDOM_BINOMIAL(0, 1, -0.1, 2, 0, 1, 0)"),
             QStringLiteral("RANDOM_NEGATIVE_BINOMIAL(0, 100, 0, 2, 0)"),
             QStringLiteral("RANDOM_POISSON(0, 100, -1, 0, 1, 0)")}) {
        Document invalid;
        const EntityId output = invalid.createVariable(ElementKind::Variable);
        invalid.rename(output, "output");
        invalid.setEquation(output, equation);
        invalid.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
        QCOMPARE(runModel(invalid).status(), SimulationRunStatus::Failed);
    }

    Document arrays;
    arrays.defineDimension("N", 4);
    const EntityId values = arrays.createVariable(ElementKind::Variable);
    arrays.rename(values, "values");
    arrays.setDimensions(values, {"N"});
    arrays.setEquation(values, "RANDOM_NEGATIVE_BINOMIAL(0, 100, 0.3, 4, 0)");
    arrays.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("values").front().values(), runModel(arrays).arraySeries("values").front().values());
}

void TestSimulation::extendedRandomBetaTriangular()
{
    Document document;
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("beta", "RANDOM_BETA(0, 100, 2, 3, 10, 2, 0)");
    add("triangular", "RANDOM_TRIANGULAR(0, 10, 0, 2, 10, 0)");
    document.setSimulationSettings({0.0, 9999.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(runModel(document).series("beta"), run.series("beta"));
    expectNear(meanVariance(run.series("beta")).first, 10.8, 0.05);
    expectNear(meanVariance(run.series("beta")).second, 0.16, 0.03);
    expectNear(meanVariance(run.series("triangular")).first, 4.0, 0.08);
    expectNear(meanVariance(run.series("triangular")).second, 84.0 / 18.0, 0.25);
    QVERIFY(ksStatistic(run.series("triangular"), [](double value) {
        if (value <= 0.0)
            return 0.0;
        if (value >= 10.0)
            return 1.0;
        return value <= 2.0 ? value * value / 20.0 : 1.0 - (10.0 - value) * (10.0 - value) / 80.0;
    }) < 0.02);

    Document edges;
    const EntityId constant = edges.createVariable(ElementKind::Variable);
    edges.rename(constant, "constant");
    edges.setEquation(constant, "RANDOM_BETA(0, 10, 2, 3, 5, 0, 0)");
    const EntityId missing = edges.createVariable(ElementKind::Variable);
    edges.rename(missing, "missing");
    edges.setEquation(missing, "RANDOM_BETA(2, 3, 2, 3, 0, 1, 0)");
    edges.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun edgeRun = runModel(edges);
    QCOMPARE(edgeRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(edgeRun.series("constant"), (QVector<double> {5.0, 5.0}));
    for (const double value : edgeRun.series("missing"))
        QVERIFY(isMissingValue(value));

    for (const QString &equation : {QStringLiteral("RANDOM_BETA(0, 1, 0, 2, 0, 1, 0)"),
             QStringLiteral("RANDOM_TRIANGULAR(0, 10, 1, 2, 1, 0)"),
             QStringLiteral("RANDOM_TRIANGULAR(0, 10, 0, -1, 10, 0)")}) {
        Document invalid;
        const EntityId output = invalid.createVariable(ElementKind::Variable);
        invalid.rename(output, "output");
        invalid.setEquation(output, equation);
        invalid.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
        QCOMPARE(runModel(invalid).status(), SimulationRunStatus::Failed);
    }

    Document arrays;
    arrays.defineDimension("N", 4);
    const EntityId values = arrays.createVariable(ElementKind::Variable);
    arrays.rename(values, "values");
    arrays.setDimensions(values, {"N"});
    arrays.setEquation(values, "RANDOM_BETA(0, 100, 2, 3, 10, 2, 0)");
    arrays.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("values").front().values(), runModel(arrays).arraySeries("values").front().values());
}

void TestSimulation::randomLookupFunction()
{
    Document document;
    const EntityId pdf = document.createLookup();
    document.rename(pdf, "pdf");
    const auto definition = LookupDefinition::create({0.0, 1.0, 2.0}, {0.0, 1.0, 0.0}, LookupKind::Continuous);
    QVERIFY(definition);
    QVERIFY(document.setLookup(pdf, definition));
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "RANDOM_LOOKUP(pdf, 0, 2, 0, 1, 0)");
    document.setSimulationSettings({0.0, 9999.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(runModel(document).series("output"), run.series("output"));
    expectNear(meanVariance(run.series("output")).first, 1.0, 0.03);
    expectNear(meanVariance(run.series("output")).second, 1.0 / 6.0, 0.02);
    QVERIFY(ksStatistic(run.series("output"), [](double value) {
        if (value <= 0.0)
            return 0.0;
        if (value >= 2.0)
            return 1.0;
        return value <= 1.0 ? value * value / 2.0 : 1.0 - (2.0 - value) * (2.0 - value) / 2.0;
    }) < 0.02);

    Document edges;
    const EntityId edgePdf = edges.createLookup();
    edges.rename(edgePdf, "pdf");
    QVERIFY(edges.setLookup(edgePdf, definition));
    const EntityId constant = edges.createVariable(ElementKind::Variable);
    edges.rename(constant, "constant");
    edges.setEquation(constant, "RANDOM_LOOKUP(pdf, 0, 10, 5, 0, 0)");
    const EntityId missing = edges.createVariable(ElementKind::Variable);
    edges.rename(missing, "missing");
    edges.setEquation(missing, "RANDOM_LOOKUP(pdf, 3, 4, 0, 1, 0)");
    edges.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun edgeRun = runModel(edges);
    QCOMPARE(edgeRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(edgeRun.series("constant"), (QVector<double> {5.0, 5.0}));
    for (const double value : edgeRun.series("missing"))
        QVERIFY(isMissingValue(value));

    for (const QVector<double> densities : {QVector<double> {0.0, 0.0, 0.0}, QVector<double> {-1.0, 1.0, 0.0}}) {
        Document invalid;
        const EntityId invalidPdf = invalid.createLookup();
        invalid.rename(invalidPdf, "pdf");
        const auto invalidDefinition = LookupDefinition::create({0.0, 1.0, 2.0}, densities, LookupKind::Continuous);
        QVERIFY(invalidDefinition);
        invalid.setLookup(invalidPdf, invalidDefinition);
        const EntityId invalidOutput = invalid.createVariable(ElementKind::Variable);
        invalid.rename(invalidOutput, "output");
        invalid.setEquation(invalidOutput, "RANDOM_LOOKUP(pdf, 0, 2, 0, 1, 0)");
        invalid.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
        QCOMPARE(runModel(invalid).status(), SimulationRunStatus::Failed);
    }

    Document invalidInput;
    const EntityId ordinary = invalidInput.createVariable(ElementKind::Variable);
    invalidInput.rename(ordinary, "ordinary");
    invalidInput.setEquation(ordinary, "1");
    const EntityId invalidOutput = invalidInput.createVariable(ElementKind::Variable);
    invalidInput.rename(invalidOutput, "output");
    invalidInput.setEquation(invalidOutput, "RANDOM_LOOKUP(ordinary, 0, 2, 0, 1, 0)");
    QVERIFY(hasIssue(compileSimulation(invalidInput), "invalid-lookup-operand"));

    Document arrays;
    const EntityId arrayPdf = arrays.createLookup();
    arrays.rename(arrayPdf, "pdf");
    arrays.setLookup(arrayPdf, definition);
    arrays.defineDimension("N", 4);
    const EntityId values = arrays.createVariable(ElementKind::Variable);
    arrays.rename(values, "values");
    arrays.setDimensions(values, {"N"});
    arrays.setEquation(values, "RANDOM_LOOKUP(pdf, 0, 2, 0, 1, 0)");
    arrays.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("values").front().values(), runModel(arrays).arraySeries("values").front().values());
}

void TestSimulation::initialFunctionState()
{
    Document document;
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("input", "-1 + STEP(5, 1)");
    add("output", "INITIAL(input)");
    add("derived", "INITIAL(input * 2)");
    add("conditional", "if_then_else(TIME >= 1, INITIAL(input), 0)");
    add("xmile_alias", "INIT(input)");
    document.setSimulationSettings({0.0, 2.0, 0.5, 0.5});
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 0.5, 0.5, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(run.series("output"), (QVector<double> {-1.0, -1.0, -1.0, -1.0, -1.0}));
        QCOMPARE(run.series("derived"), (QVector<double> {-2.0, -2.0, -2.0, -2.0, -2.0}));
        QCOMPARE(run.series("conditional"), (QVector<double> {0.0, 0.0, -1.0, -1.0, -1.0}));
        QCOMPARE(run.series("xmile_alias"), (QVector<double> {-1.0, -1.0, -1.0, -1.0, -1.0}));
    }

    Document arrays;
    arrays.defineDimension("N", 3);
    const EntityId arrayInput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayInput, "input");
    arrays.setDimensions(arrayInput, {"N"});
    arrays.setEquation(arrayInput, "N + STEP(5, 1)");
    const EntityId arrayOutput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayOutput, "output");
    arrays.setDimensions(arrayOutput, {"N"});
    arrays.setEquation(arrayOutput, "INITIAL(input)");
    const EntityId randomOutput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(randomOutput, "random_output");
    arrays.setDimensions(randomOutput, {"N"});
    arrays.setEquation(randomOutput, "INITIAL(RANDOM(0, 1))");
    const EntityId conditionalOutput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(conditionalOutput, "conditional_output");
    arrays.setDimensions(conditionalOutput, {"N"});
    arrays.setEquation(conditionalOutput, "if_then_else(TIME >= 1, INITIAL(input), 0)");
    const EntityId explicitOutput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(explicitOutput, "explicit_output");
    arrays.setDimensions(explicitOutput, {"N"});
    for (std::size_t index = 0; index < 3; ++index)
        arrays.setElementEquation(explicitOutput, {index}, "if_then_else(TIME >= 1, INITIAL(input), 0)");
    arrays.setSimulationSettings({0.0, 2.0, 0.5, 0.5, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    if (arrayRun.status() != SimulationRunStatus::Completed) {
        for (const ModelIssue &issue : arrayRun.issues())
            qInfo() << issue.code << issue.message << issue.span.begin << issue.span.end;
    }
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> initialArrays = arrayRun.arraySeries("output");
    QCOMPARE(initialArrays.size(), 5);
    for (const ArrayValue &value : initialArrays)
        QCOMPARE(value.values(), (QVector<double> {1.0, 2.0, 3.0}));
    for (const QString &name : {QStringLiteral("conditional_output"), QStringLiteral("explicit_output")}) {
        const QVector<ArrayValue> values = arrayRun.arraySeries(name);
        QCOMPARE(values.size(), 5);
        QCOMPARE(values[0].values(), (QVector<double> {0.0, 0.0, 0.0}));
        QCOMPARE(values[1].values(), (QVector<double> {0.0, 0.0, 0.0}));
        for (int index = 2; index < values.size(); ++index)
            QCOMPARE(values[index].values(), (QVector<double> {1.0, 2.0, 3.0}));
    }
    const QVector<ArrayValue> randomArrays = arrayRun.arraySeries("random_output");
    QCOMPARE(randomArrays.size(), 5);
    const QVector<double> randomInitial = randomArrays.front().values();
    QCOMPARE(randomInitial.size(), 3);
    for (const double value : randomInitial) {
        QVERIFY(value >= 0.0);
        QVERIFY(value < 1.0);
    }
    for (const ArrayValue &value : randomArrays)
        QCOMPARE(value.values(), randomInitial);

    Document macro;
    MacroDefinitionData definition;
    definition.displayName = "StatefulInitial";
    definition.parameters = {{"x", {}}};
    definition.equations = {{definition.displayName, "INITIAL(x)"}};
    macro.defineMacro(definition);
    const EntityId macroOutput = macro.createVariable(ElementKind::Variable);
    macro.rename(macroOutput, "macro_output");
    macro.setEquation(macroOutput, "StatefulInitial(TIME)");
    macro.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun macroRun = runModel(macro);
    QCOMPARE(macroRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(macroRun.series("macro_output"), (QVector<double> {0.0, 0.0, 0.0}));

    Document macroArray;
    QVERIFY(macroArray.defineMacro(definition));
    macroArray.defineDimension("N", 3);
    const EntityId macroArrayOutput = macroArray.createVariable(ElementKind::Variable);
    macroArray.rename(macroArrayOutput, "output");
    macroArray.setDimensions(macroArrayOutput, {"N"});
    macroArray.setEquation(macroArrayOutput, "StatefulInitial(N)");
    macroArray.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun macroArrayRun = runModel(macroArray);
    QCOMPARE(macroArrayRun.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> values = macroArrayRun.arraySeries("output");
    QCOMPARE(values.size(), 2);
    for (const ArrayValue &value : values)
        QCOMPARE(value.values(), (QVector<double> {1.0, 2.0, 3.0}));
}

void TestSimulation::activeInitialFunction()
{
    Document document;
    const auto add = [&document](const QString &name, const QString &equation, ElementKind kind = ElementKind::Variable) {
        const EntityId id = document.createVariable(kind);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("stock_a", "value_a", ElementKind::Stock);
    add("value_a", "ACTIVE_INITIAL(Time, 45)");
    const EntityId stock = document.findByName("stock_a")->id();
    document.setInitialEquation(stock, "value_a");
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.rename(flow, "flow_a");
    document.setEquation(flow, "1");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(run.series("value_a"), (QVector<double> {0.0, 1.0, 2.0}));
        QCOMPARE(run.series("stock_a"), (QVector<double> {45.0, 46.0, 47.0}));
    }

    Document arrays;
    arrays.defineDimension("N", 3);
    const auto addArray = [&arrays](const QString &name, const QString &equation) {
        const EntityId id = arrays.createVariable(ElementKind::Variable);
        arrays.rename(id, name);
        arrays.setDimensions(id, {"N"});
        arrays.setEquation(id, equation);
    };
    addArray("input", "N + TIME");
    addArray("initial_value", "10 * N");
    addArray("output", "ACTIVE_INITIAL(input, initial_value)");
    arrays.setSimulationSettings({0.0, 1.0, 0.5, 0.5, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("output").size(), 3);
    QCOMPARE(arrayRun.arraySeries("output")[0].values(), (QVector<double> {1.0, 2.0, 3.0}));
    QCOMPARE(arrayRun.arraySeries("output")[1].values(), (QVector<double> {1.5, 2.5, 3.5}));
    QCOMPARE(arrayRun.arraySeries("output")[2].values(), (QVector<double> {2.0, 3.0, 4.0}));

    Document macro;
    MacroDefinitionData definition;
    definition.displayName = "WithInitial";
    definition.parameters = {{"x", {}}};
    definition.equations = {{definition.displayName, "ACTIVE_INITIAL(x, 10)"}};
    macro.defineMacro(definition);
    const EntityId macroOutput = macro.createVariable(ElementKind::Variable);
    macro.rename(macroOutput, "output");
    macro.setEquation(macroOutput, "WithInitial(TIME)");
    macro.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun macroRun = runModel(macro);
    QCOMPARE(macroRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(macroRun.series("output"), (QVector<double> {0.0, 1.0}));

    Document validDelay;
    const EntityId delayOutput = validDelay.createVariable(ElementKind::Variable);
    validDelay.rename(delayOutput, "output");
    validDelay.setEquation(delayOutput, "ACTIVE_INITIAL(SMOOTH(TIME, 1), 0)");
    validDelay.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    QCOMPARE(runModel(validDelay).status(), SimulationRunStatus::Completed);

    Document invalid;
    const EntityId invalidOutput = invalid.createVariable(ElementKind::Variable);
    invalid.setEquation(invalidOutput, "ACTIVE_INITIAL(TIME, 1) + 1");
    QVERIFY(hasIssue(compileSimulation(invalid), "invalid-active-initial-placement"));
}

void TestSimulation::conditionalDependencies()
{
    Document accepted;
    const EntityId input = accepted.createVariable(ElementKind::Variable);
    accepted.rename(input, "input");
    accepted.setEquation(input, "TIME");
    const EntityId output = accepted.createVariable(ElementKind::Variable);
    accepted.rename(output, "output");
    accepted.setEquation(output, "IF 1 THEN ABS(input) ELSE input");
    accepted.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun run = runModel(accepted);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("output"), (QVector<double> {0.0, 1.0}));

    Document literal;
    const EntityId literalInput = literal.createVariable(ElementKind::Variable);
    literal.rename(literalInput, "input");
    literal.setEquation(literalInput, "TIME");
    const EntityId literalOutput = literal.createVariable(ElementKind::Variable);
    literal.rename(literalOutput, "output");
    literal.setEquation(literalOutput, "IF 1 THEN input ELSE 0");
    QVERIFY(hasIssue(compileSimulation(literal), "unsupported-conditional-dependencies"));

    Document different;
    const EntityId differentInput = different.createVariable(ElementKind::Variable);
    different.rename(differentInput, "input");
    different.setEquation(differentInput, "TIME");
    const EntityId differentOutput = different.createVariable(ElementKind::Variable);
    different.setEquation(differentOutput, "IF input THEN input ELSE 0");
    QVERIFY(hasIssue(compileSimulation(different), "unsupported-conditional-dependencies"));

    Document cyclic;
    const EntityId first = cyclic.createVariable(ElementKind::Variable);
    cyclic.rename(first, "first");
    const EntityId second = cyclic.createVariable(ElementKind::Variable);
    cyclic.rename(second, "second");
    cyclic.setEquation(first, "IF 1 THEN second ELSE 0");
    cyclic.setEquation(second, "first + 1");
    QVERIFY(hasIssue(compileSimulation(cyclic), "unsupported-conditional-dependencies"));

    Document skippedCycle;
    const EntityId skippedFirst = skippedCycle.createVariable(ElementKind::Variable);
    skippedCycle.rename(skippedFirst, "first");
    const EntityId skippedSecond = skippedCycle.createVariable(ElementKind::Variable);
    skippedCycle.rename(skippedSecond, "second");
    skippedCycle.setEquation(skippedFirst, "IF 0 THEN second ELSE 0");
    skippedCycle.setEquation(skippedSecond, "first + 1");
    QVERIFY(hasIssue(compileSimulation(skippedCycle), "unsupported-conditional-dependencies"));

    Document ordinaryCycle;
    const EntityId left = ordinaryCycle.createVariable(ElementKind::Variable);
    ordinaryCycle.rename(left, "left");
    const EntityId right = ordinaryCycle.createVariable(ElementKind::Variable);
    ordinaryCycle.rename(right, "right");
    ordinaryCycle.setEquation(left, "right + 1");
    ordinaryCycle.setEquation(right, "left + 1");
    QVERIFY(hasIssue(compileSimulation(ordinaryCycle), "simultaneous-equations"));
}

void TestSimulation::sampleIfTrueFunction()
{
    Document document;
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setEquation(input, "STEP(5, 1) - 1");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "1 + sample_if_true(input > 0, input, 99)");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    QVERIFY(hasIssue(compileSimulation(document), "invalid-sample-if-true-placement"));
    document.setEquation(output, "ABS(sample_if_true(input > 0, input, 99))");
    QVERIFY(hasIssue(compileSimulation(document), "invalid-sample-if-true-placement"));

    Document macro;
    MacroDefinitionData definition;
    definition.displayName = "StatefulSample";
    definition.parameters = {{"x", {}}};
    definition.equations = {{definition.displayName, "sample_if_true(x > 0, x, 0)"}};
    macro.defineMacro(definition);
    const EntityId macroOutput = macro.createVariable(ElementKind::Variable);
    macro.rename(macroOutput, "macro_output");
    macro.setEquation(macroOutput, "StatefulSample(TIME)");
    macro.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun macroRun = runModel(macro);
    QCOMPARE(macroRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(macroRun.series("macro_output"), (QVector<double> {0.0, 1.0, 2.0}));

    Document arrays;
    arrays.defineDimension("A", 2);
    arrays.defineDimension("B", 2);
    const auto add = [&arrays](const QString &name, const QVector<QString> &dimensions, const QString &equation) {
        const EntityId id = arrays.createVariable(ElementKind::Variable);
        arrays.rename(id, name);
        arrays.setDimensions(id, dimensions);
        arrays.setEquation(id, equation);
    };
    add("input_a", {"A"}, "A");
    add("input_b", {"B"}, "10 * B");
    add("input_output", {"A", "B"}, "sample_if_true(1, input_a[A], input_b[B])");
    add("initial_output", {"A", "B"}, "sample_if_true(0, input_a[A], input_b[B])");
    add("direct_output", {"A", "B"}, "input_a");
    arrays.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun run = runModel(arrays);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.arraySeries("input_output").front().values(), (QVector<double> {1.0, 1.0, 2.0, 2.0}));
    QCOMPARE(run.arraySeries("initial_output").front().values(), (QVector<double> {10.0, 20.0, 10.0, 20.0}));
    QCOMPARE(run.arraySeries("direct_output").front().values(), (QVector<double> {1.0, 1.0, 2.0, 2.0}));
}

void TestSimulation::previousAndReinitialFunction()
{
    Document document;
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("input", "TIME");
    add("output", "PREVIOUS(input, -1)");
    add("conditional", "if_then_else(TIME >= 1, PREVIOUS(input, 88), 0)");
    add("reinitialized", "REINITIAL(input + 1)");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 3.0, 1.0, 1.0, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(run.series("output"), (QVector<double> {-1.0, 0.0, 1.0, 2.0}));
        QCOMPARE(run.series("conditional"), (QVector<double> {0.0, 0.0, 1.0, 2.0}));
        QCOMPARE(run.series("reinitialized"), (QVector<double> {1.0, 1.0, 1.0, 1.0}));
    }

    Document arrays;
    arrays.defineDimension("N", 3);
    const EntityId input = arrays.createVariable(ElementKind::Variable);
    arrays.rename(input, "input");
    arrays.setDimensions(input, {"N"});
    arrays.setEquation(input, "N + TIME");
    const EntityId output = arrays.createVariable(ElementKind::Variable);
    arrays.rename(output, "output");
    arrays.setDimensions(output, {"N"});
    arrays.setEquation(output, "PREVIOUS(input, -N)");
    const EntityId scalarInitial = arrays.createVariable(ElementKind::Variable);
    arrays.rename(scalarInitial, "scalar_initial");
    arrays.setDimensions(scalarInitial, {"N"});
    arrays.setEquation(scalarInitial, "PREVIOUS(input, -1)");
    const EntityId explicitOutput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(explicitOutput, "explicit_output");
    arrays.setDimensions(explicitOutput, {"N"});
    for (std::size_t index = 0; index < 3; ++index)
        arrays.setElementEquation(explicitOutput, {index}, "PREVIOUS(input, -N)");
    arrays.setSimulationSettings({0.0, 2.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun run = runModel(arrays);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<QVector<double>> expected {{-1.0, -2.0, -3.0}, {1.0, 2.0, 3.0}, {2.0, 3.0, 4.0}};
    for (const QString &name : {QStringLiteral("output"), QStringLiteral("explicit_output")}) {
        const QVector<ArrayValue> values = run.arraySeries(name);
        QCOMPARE(values.size(), expected.size());
        for (int index = 0; index < values.size(); ++index)
            QCOMPARE(values.at(index).values(), expected.at(index));
    }
    const QVector<ArrayValue> scalarInitialValues = run.arraySeries("scalar_initial");
    QCOMPARE(scalarInitialValues.size(), expected.size());
    QCOMPARE(scalarInitialValues[0].values(), (QVector<double> {-1.0, -1.0, -1.0}));
    QCOMPARE(scalarInitialValues[1].values(), expected[1]);
    QCOMPARE(scalarInitialValues[2].values(), expected[2]);

    Document invalid;
    const EntityId invalidInput = invalid.createVariable(ElementKind::Variable);
    invalid.rename(invalidInput, "input");
    invalid.setEquation(invalidInput, "1");
    const EntityId invalidOutput = invalid.createVariable(ElementKind::Variable);
    invalid.setEquation(invalidOutput, "PREVIOUS(input + 1, 0)");
    invalid.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    QVERIFY(hasIssue(compileSimulation(invalid), "invalid-previous-variable"));
    invalid.setEquation(invalidOutput, "PREVIOUS(TIME, 0)");
    QVERIFY(hasIssue(compileSimulation(invalid), "invalid-previous-variable"));
}

void TestSimulation::integralFunction()
{
    Document document;
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "INTEG(2, 10)");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(run.series("output"), (QVector<double> {10.0, 12.0, 14.0}));
    }

    document.setEquation(output, "INTEG(TIME, 1)");
    document.setSimulationSettings({0.0, 2.0, 0.125, 0.125, IntegrationMethod::RungeKutta4});
    const SimulationRun linear = runModel(document);
    QCOMPARE(linear.status(), SimulationRunStatus::Completed);
    expectNear(linear.series("output").back(), 3.0, 1e-11);
    document.setEquation(output, "INTEGR(TIME, 1)");
    expectNear(runModel(document).series("output").back(), 3.0, 1e-11);

    Document dependencies;
    const EntityId rate = dependencies.createVariable(ElementKind::Variable);
    dependencies.rename(rate, "rate");
    dependencies.setEquation(rate, "TIME");
    const EntityId initial = dependencies.createVariable(ElementKind::Variable);
    dependencies.rename(initial, "initial_value");
    dependencies.setEquation(initial, "1");
    const EntityId integrated = dependencies.createVariable(ElementKind::Variable);
    dependencies.rename(integrated, "integrated");
    dependencies.setEquation(integrated, "INTEG(rate, initial_value)");
    const SimulationCompileResult dependencyPlan = compileSimulation(dependencies);
    QVERIFY(dependencyPlan.plan);
    QVERIFY(dependencyPlan.plan->references(integrated).contains(rate));
    QVERIFY(!dependencyPlan.plan->references(integrated).contains(initial));

    document.setEquation(output, "1 + INTEG(2, 10)");
    QVERIFY(hasIssue(compileSimulation(document), "invalid-integ-placement"));

    Document feedback;
    const EntityId level = feedback.createVariable(ElementKind::Variable);
    feedback.rename(level, "level");
    feedback.setEquation(level, "INTEG(level * 0.1, 1)");
    feedback.setSimulationSettings({0.0, 1.0, 0.125, 0.125, IntegrationMethod::RungeKutta4});
    const SimulationRun feedbackRun = runModel(feedback);
    QCOMPARE(feedbackRun.status(), SimulationRunStatus::Completed);
    expectNear(feedbackRun.series("level").back(), std::exp(0.1), 1e-8);

    Document arrays;
    arrays.defineDimension("N", 3);
    const EntityId arrayOutput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayOutput, "output");
    arrays.setDimensions(arrayOutput, {"N"});
    arrays.setEquation(arrayOutput, "INTEG(N, 10)");
    arrays.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    if (arrayRun.status() != SimulationRunStatus::Completed) {
        for (const ModelIssue &issue : arrayRun.issues())
            qInfo() << issue.code << issue.message << issue.span.begin << issue.span.end;
    }
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("output").front().values(), (QVector<double> {10.0, 10.0, 10.0}));
    QCOMPARE(arrayRun.arraySeries("output").back().values(), (QVector<double> {11.0, 12.0, 13.0}));

    Document changed;
    changed.defineDimension("N", 3);
    changed.defineDimension("M", 2);
    const EntityId changedInput = changed.createVariable(ElementKind::Variable);
    changed.rename(changedInput, "input");
    changed.setDimensions(changedInput, {"N"});
    changed.setEquation(changedInput, "IF TIME < 1 THEN N ELSE M");
    const EntityId changedOutput = changed.createVariable(ElementKind::Variable);
    changed.rename(changedOutput, "output");
    changed.setDimensions(changedOutput, {"N"});
    changed.setEquation(changedOutput, "INTEG(input, 0)");
    changed.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationCompileResult changedCompiled = compileSimulation(changed);
    QVERIFY(!changedCompiled.plan);
    QVERIFY(std::any_of(changedCompiled.issues.begin(), changedCompiled.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "unsupported-conditional-dependencies";
    }));
}

void TestSimulation::missingValueFunction()
{
    Document document;
    const EntityId scalar = document.createVariable(ElementKind::Variable);
    document.rename(scalar, "variable");
    document.setEquation(scalar, "if_then_else(Time > 5, :NA:, Time)");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 10.0, 1.0, 1.0, method});
        const SimulationRun run = runModel(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(run.times().size(), 11);
        for (int index = 0; index < run.times().size(); ++index) {
            const double expected = index <= 5 ? static_cast<double>(index) : missingValue();
            QCOMPARE(run.series("variable")[index], expected);
        }
    }

    Document arrayDocument;
    QVERIFY(arrayDocument.defineDimension("N", 2));
    const EntityId array = arrayDocument.createVariable(ElementKind::Variable);
    arrayDocument.rename(array, "array_result");
    arrayDocument.setDimensions(array, {"N"});
    arrayDocument.setEquation(array, "if_then_else(N = 2, :NA:, N)");
    arrayDocument.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun arrayRun = runModel(arrayDocument);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Failed);
    QVERIFY(std::any_of(arrayRun.issues().begin(), arrayRun.issues().end(), [](const ModelIssue &issue) {
        return issue.message == "NA cannot be broadcast to an array";
    }));
}

void TestSimulation::dataVariables()
{
    const auto series = DataSeries::create({0.0, 1.0, 2.0}, {10.0, 20.0, 40.0});
    QVERIFY(series);
    QVERIFY(!series->hasMissingArrayElements());
    QVERIFY(!DataSeries::create({0.0, 0.0}, {1.0, 2.0}));
    QVERIFY(!DataSeries::create({0.0}, {}));
    QVERIFY(!DataSeries::create({std::numeric_limits<double>::infinity()}, {1.0}));
    QVERIFY(!DataSeries::create({0.0, 1.0}, {1.0, Value(ArrayValue {{"n"}, {1}, {2.0}})}));
    const DataSeries empty;
    for (const DataInterpolationMode mode : {DataInterpolationMode::Interpolate, DataInterpolationMode::HoldBackward,
             DataInterpolationMode::LookForward, DataInterpolationMode::Raw})
        QCOMPARE(sampleData(empty, mode, 1.0), Value(missingValue()));
    QCOMPARE(sampleData(*series, DataInterpolationMode::Interpolate, -1.0), Value(10.0));
    QCOMPARE(sampleData(*series, DataInterpolationMode::Interpolate, 3.0), Value(40.0));
    QCOMPARE(sampleData(*series, DataInterpolationMode::HoldBackward, -1.0), Value(10.0));
    QCOMPARE(sampleData(*series, DataInterpolationMode::LookForward, 3.0), Value(40.0));
    QCOMPARE(sampleData(*series, DataInterpolationMode::Raw, -1.0), Value(missingValue()));

    const auto partialArrays = DataSeries::create({0.0, 1.0, 2.0}, {
        Value(ArrayValue {{"n"}, {2}, {missingValue(), 10.0}}),
        Value(ArrayValue {{"n"}, {2}, {2.0, missingValue()}}),
        Value(ArrayValue {{"n"}, {2}, {4.0, 40.0}})});
    QVERIFY(partialArrays);
    QVERIFY(partialArrays->hasMissingArrayElements());
    QCOMPARE(sampleData(*partialArrays, DataInterpolationMode::Interpolate, 0.5),
        Value(ArrayValue {{"n"}, {2}, {2.0, 17.5}}));
    QCOMPARE(sampleData(*partialArrays, DataInterpolationMode::HoldBackward, 0.5),
        Value(ArrayValue {{"n"}, {2}, {2.0, 10.0}}));
    QCOMPARE(sampleData(*partialArrays, DataInterpolationMode::LookForward, 0.5),
        Value(ArrayValue {{"n"}, {2}, {2.0, 40.0}}));
    QCOMPARE(sampleData(*partialArrays, DataInterpolationMode::Interpolate, 1.0),
        Value(ArrayValue {{"n"}, {2}, {2.0, missingValue()}}));
    QCOMPARE(sampleData(*partialArrays, DataInterpolationMode::Raw, 0.5), Value(missingValue()));

    Document emptyDocument;
    const EntityId emptyInput = emptyDocument.createVariable(ElementKind::Data);
    emptyDocument.rename(emptyInput, "empty");
    emptyDocument.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationRun emptyRun = runModel(emptyDocument);
    QCOMPARE(emptyRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(emptyRun.series("empty"), QVector<double> {missingValue()});

    Document document;
    const EntityId input = document.createVariable(ElementKind::Data);
    QVERIFY(input);
    document.rename(input, "input");
    QVERIFY(document.setRawSeries(input, *series));
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "input");
    document.setSimulationSettings({0.0, 2.0, 0.5, 0.5});
    const QVector<QVector<double>> expected {
        {10.0, 15.0, 20.0, 30.0, 40.0},
        {10.0, 10.0, 20.0, 20.0, 40.0},
        {10.0, 20.0, 20.0, 40.0, 40.0},
        {10.0, missingValue(), 20.0, missingValue(), 40.0}
    };
    const DataInterpolationMode modes[] = {DataInterpolationMode::Interpolate, DataInterpolationMode::HoldBackward,
        DataInterpolationMode::LookForward, DataInterpolationMode::Raw};
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 0.5, 0.5, method});
        for (int index = 0; index < 4; ++index) {
            QVERIFY(document.setDataInterpolationMode(input, modes[index]));
            const SimulationCompileResult compiled = compileSimulation(document);
            QVERIFY(compiled.plan);
            QCOMPARE(compiled.plan->references(output), QVector<EntityId> {input});
            const SimulationRun run = SimulationRunner(*compiled.plan).run();
            if (run.status() != SimulationRunStatus::Completed) {
                for (const ModelIssue &issue : run.issues())
                    qWarning() << issue.code << issue.message;
            }
            QCOMPARE(run.status(), SimulationRunStatus::Completed);
            QCOMPARE(run.series("output"), expected[index]);
            QCOMPARE(run.series("input"), expected[index]);
        }
    }

    const auto captured = document.capture(input);
    QVERIFY(captured);
    Document restored;
    QVERIFY(restored.restore(*captured));
    const auto *restoredData = dynamic_cast<const DataVariable *>(restored.find(input));
    QVERIFY(restoredData);
    QCOMPARE(restoredData->rawSeries(), *series);
    QCOMPARE(restoredData->interpolationMode(), DataInterpolationMode::Raw);

    QVERIFY(document.setDataInterpolationMode(input, DataInterpolationMode::HoldBackward));
    const SimulationRun firstRun = runModel(document);
    QCOMPARE(firstRun.status(), SimulationRunStatus::Completed);
    const auto doubled = DataSeries::create({0.0, 1.0, 2.0}, {20.0, 40.0, 80.0});
    QVERIFY(doubled);
    QVERIFY(document.setRawSeries(input, *doubled));
    const SimulationRun secondRun = runModel(document);
    QCOMPARE(secondRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(firstRun.series("input"), expected[1]);
    QCOMPARE(secondRun.series("input"), (QVector<double> {20.0, 20.0, 40.0, 40.0, 80.0}));

    Document invalid;
    const EntityId derived = invalid.createVariable(ElementKind::Data);
    invalid.rename(derived, "derived");
    QVERIFY(invalid.setEquation(derived, "1"));
    const SimulationCompileResult derivedCompile = compileSimulation(invalid);
    QVERIFY(derivedCompile.plan);
    const SimulationRun derivedRun = SimulationRunner(*derivedCompile.plan).run();
    QCOMPARE(derivedRun.status(), SimulationRunStatus::Completed);
    const QVector<double> derivedValues = derivedRun.series("derived");
    QVERIFY(!derivedValues.isEmpty());
    for (const double value : derivedValues)
        QCOMPARE(value, missingValue());
    QVERIFY(invalid.setEquation(derived, ""));
    QVERIFY(invalid.setRawSeries(derived, *series));
    QVERIFY(!invalid.setEquation(derived, "1"));
}

void TestSimulation::npvFunction()
{
    Document document;
    MacroDefinitionData npvMacro;
    npvMacro.displayName = "NPVMacro";
    npvMacro.parameters = {{"stream", {}}, {"rate", {}}, {"initial", {}}, {"factor", {}}};
    npvMacro.equations = {{"NPVMacro", "NPV(stream, rate, initial, factor)"}};
    QVERIFY(document.defineMacro(npvMacro));
    const EntityId stream = document.createVariable(ElementKind::Variable);
    document.rename(stream, "stream");
    document.setEquation(stream, "STEP(100, 1) + STEP(-40, 3)");
    const EntityId rate = document.createVariable(ElementKind::Variable);
    document.rename(rate, "rate");
    document.setEquation(rate, "0.1 + STEP(0.1, 2)");
    const EntityId npv = document.createVariable(ElementKind::Variable);
    document.rename(npv, "npv_result");
    document.setEquation(npv, "NPVMacro(stream, rate, 7, TIME + 1)");
    const EntityId npve = document.createVariable(ElementKind::Variable);
    document.rename(npve, "npve_result");
    document.setEquation(npve, "NPVE(stream, rate, 7, TIME + 1)");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 3.75, 0.5, 0.5, method});
        const SimulationRun run = runModel(document);
        if (run.status() != SimulationRunStatus::Completed) {
            for (const ModelIssue &issue : run.issues())
                qWarning() << issue.code << issue.message;
        }
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        double accumNpv = 7.0;
        double accumNpve = 7.0;
        double dfNpv = 1.0;
        double dfNpve = 1.0 / 1.05;
        for (int index = 0; index < run.times().size(); ++index) {
            const double time = run.times()[index];
            const double nextTime = index + 1 < run.times().size() ? run.times()[index + 1] : time;
            const double dt = index + 1 < run.times().size() ? nextTime - time : run.settings().dt();
            const double streamValue = (time >= 1.0 ? 100.0 : 0.0) + (time >= 3.0 ? -40.0 : 0.0);
            const double rateValue = time >= 2.0 ? 0.2 : 0.1;
            const double factor = time + 1.0;
            const double expectedNpv = (accumNpv + streamValue * dfNpv * dt) * factor;
            const double expectedNpve = (accumNpve + streamValue * dfNpve * dt) * factor;
            QVERIFY2(qAbs(run.series("npv_result")[index] - expectedNpv) < 1e-9,
                qPrintable(QStringLiteral("NPV time=%1 actual=%2 expected=%3")
                    .arg(time).arg(run.series("npv_result")[index]).arg(expectedNpv)));
            QVERIFY2(qAbs(run.series("npve_result")[index] - expectedNpve) < 1e-9,
                qPrintable(QStringLiteral("NPVE time=%1 actual=%2 expected=%3")
                    .arg(time).arg(run.series("npve_result")[index]).arg(expectedNpve)));
            accumNpv += streamValue * dfNpv * dt;
            accumNpve += streamValue * dfNpve * dt;
            dfNpv /= 1.0 + rateValue * dt;
            dfNpve /= 1.0 + rateValue * dt;
        }
    }
    Document invalidRate;
    const EntityId invalidNpv = invalidRate.createVariable(ElementKind::Variable);
    invalidRate.rename(invalidNpv, "npv_result");
    invalidRate.setEquation(invalidNpv, "NPV(1, -1, 0, 1)");
    invalidRate.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun invalidRateRun = runModel(invalidRate);
    QCOMPARE(invalidRateRun.status(), SimulationRunStatus::Failed);
    QVERIFY(!invalidRateRun.issues().isEmpty());
    Document invalidFactor;
    const EntityId invalidFactorNpv = invalidFactor.createVariable(ElementKind::Variable);
    invalidFactor.rename(invalidFactorNpv, "npv_result");
    invalidFactor.setEquation(invalidFactorNpv, "NPV(1, 0.1, 0, INF)");
    invalidFactor.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun invalidFactorRun = runModel(invalidFactor);
    QCOMPARE(invalidFactorRun.status(), SimulationRunStatus::Failed);
    QVERIFY(!invalidFactorRun.issues().isEmpty());
}

void TestSimulation::forecastAndTrendFunctions()
{
    Document document;
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    add("input", "10");
    add("forecast_output", "FORECAST(input, 5, 10)");
    add("forecast_alias", "FORCST(input, 5, 10)");
    add("trend_output", "TREND(input, 5, 0.2)");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 1.0, 1.0, method});
        const SimulationRun run = runModel(document);
        if (run.status() != SimulationRunStatus::Completed) {
            for (const ModelIssue &issue : run.issues())
                qInfo() << issue.code << issue.message << issue.entityId;
        }
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        QCOMPARE(run.series("forecast_output"), (QVector<double> {10.0, 10.0, 10.0}));
        QCOMPARE(run.series("forecast_alias"), (QVector<double> {10.0, 10.0, 10.0}));
        QCOMPARE(run.series("trend_output").front(), 0.2);
        for (const double value : run.series("trend_output"))
            QVERIFY(std::isfinite(value));
    }

    Document zero;
    const EntityId zeroInput = zero.createVariable(ElementKind::Variable);
    zero.rename(zeroInput, "input");
    zero.setEquation(zeroInput, "STEP(10, 1)");
    const EntityId zeroOutput = zero.createVariable(ElementKind::Variable);
    zero.rename(zeroOutput, "output");
    zero.setEquation(zeroOutput, "FORECAST(input, 5, 10)");
    zero.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun zeroRun = runModel(zero);
    QCOMPARE(zeroRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(zeroRun.series("output"), (QVector<double> {0.0, 10.0, 90.0}));

    Document arrays;
    arrays.defineDimension("N", 2);
    const EntityId arrayInput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayInput, "input");
    arrays.setDimensions(arrayInput, {"N"});
    arrays.setEquation(arrayInput, "N * 10");
    const EntityId arrayForecast = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayForecast, "forecast_output");
    arrays.setDimensions(arrayForecast, {"N"});
    arrays.setEquation(arrayForecast, "FORECAST(input, 5, 10)");
    const EntityId arrayTrend = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayTrend, "trend_output");
    arrays.setDimensions(arrayTrend, {"N"});
    arrays.setEquation(arrayTrend, "TREND(input, 5, 0.1)");
    arrays.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("forecast_output").front().values(), (QVector<double> {10.0, 20.0}));
    QCOMPARE(arrayRun.arraySeries("forecast_output").back().values(), (QVector<double> {10.0, 20.0}));
    for (const double value : arrayRun.arraySeries("trend_output").front().values())
        expectNear(value, 0.1, 1e-12);

    Document lowDimensional;
    lowDimensional.defineDimension("N", 2);
    lowDimensional.defineDimension("M", 2);
    const auto addLow = [&lowDimensional](const QString &name, const QVector<QString> &dimensions, const QString &equation) {
        const EntityId id = lowDimensional.createVariable(ElementKind::Variable);
        lowDimensional.rename(id, name);
        lowDimensional.setDimensions(id, dimensions);
        lowDimensional.setEquation(id, equation);
    };
    addLow("input", {"N", "M"}, "1");
    addLow("initial_trend", {"M"}, "0");
    addLow("output", {"N", "M"}, "TREND(input, 1, initial_trend[M])");
    lowDimensional.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun lowDimensionalRun = runModel(lowDimensional);
    QCOMPARE(lowDimensionalRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(lowDimensionalRun.arraySeries("output").front().values(), (QVector<double> {0.0, 0.0, 0.0, 0.0}));

    Document invalid;
    const EntityId invalidOutput = invalid.createVariable(ElementKind::Variable);
    invalid.setEquation(invalidOutput, "TREND(1, 5)");
    QVERIFY(hasIssue(compileSimulation(invalid), "invalid-arity"));

    Document failing;
    const EntityId failingOutput = failing.createVariable(ElementKind::Variable);
    failing.setEquation(failingOutput, "TREND(1, 0, 0)");
    failing.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    QCOMPARE(runModel(failing).status(), SimulationRunStatus::Failed);
}

void TestSimulation::delayPFunction()
{
    Document document;
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setEquation(input, "-1 + STEP(5, 1)");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "delayp(input, 3:pipeline)");
    const EntityId pipeline = document.createVariable(ElementKind::Variable);
    document.rename(pipeline, "pipeline");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("output"), (QVector<double> {-1.0, -1.0, -1.0}));
    QCOMPARE(run.series("pipeline"), (QVector<double> {-3.0, -3.0, 2.0}));

    Document arrays;
    arrays.defineDimension("N", 2);
    const EntityId arrayInput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayInput, "input");
    arrays.setDimensions(arrayInput, {"N"});
    arrays.setEquation(arrayInput, "N + 1");
    const EntityId arrayOutput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayOutput, "output");
    arrays.setDimensions(arrayOutput, {"N"});
    arrays.setEquation(arrayOutput, "delayp(input, 6:pipeline)");
    const EntityId arrayPipeline = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayPipeline, "pipeline");
    arrays.setDimensions(arrayPipeline, {"N"});
    arrays.setSimulationSettings({0.0, 1.0, 1.0, 1.0, IntegrationMethod::RungeKutta4});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("output").front().values(), (QVector<double> {2.0, 3.0}));
    QCOMPARE(arrayRun.arraySeries("pipeline").front().values(), (QVector<double> {12.0, 18.0}));
    QCOMPARE(arrayRun.arraySeries("pipeline").back().values(), (QVector<double> {12.0, 18.0}));

    document.setEquation(output, "delayp(input, 3)");
    QVERIFY(hasIssue(compileSimulation(document), "invalid-output-count"));
}

void TestSimulation::delayFunctionBoundaries()
{
    Document document;
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setEquation(input, "STEP(1, 1)");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "delayn(input, 2, 5, 3)");
    document.setSimulationSettings({0.0, 0.25, 0.25, 0.25});
    SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    SimulationPlan moved = std::move(*compiled.plan);
    const SimulationRun initial = SimulationRunner(moved).run();
    QCOMPARE(initial.status(), SimulationRunStatus::Completed);
    QCOMPARE(initial.series("output"), (QVector<double> {5.0, 5.0}));

    document.setEquation(output, "delayn(input, 2, input, 2.9)");
    const SimulationRun truncated = runModel(document);
    QCOMPARE(truncated.status(), SimulationRunStatus::Completed);
    QCOMPARE(truncated.series("output").front(), 0.0);

    document.setEquation(output, "delayn(input, 0.5, input, 3)");
    const SimulationRun reduced = runModel(document);
    QCOMPARE(reduced.status(), SimulationRunStatus::Completed);
    document.setEquation(output, "delayn(input, 2, input, 0)");
    QCOMPARE(runModel(document).status(), SimulationRunStatus::Failed);
    document.setEquation(output, "delayn(input, 2, input, 65)");
    QCOMPARE(runModel(document).status(), SimulationRunStatus::Failed);
    document.setEquation(output, "delayn(input, 0, input, 2)");
    QCOMPARE(runModel(document).status(), SimulationRunStatus::Failed);

    Document arrays;
    arrays.defineDimension("N", 3);
    const EntityId arrayInput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayInput, "input");
    arrays.setDimensions(arrayInput, {"N"});
    arrays.setEquation(arrayInput, "N + STEP(1, 0.25)");
    const EntityId arrayOutput = arrays.createVariable(ElementKind::Variable);
    arrays.rename(arrayOutput, "output");
    arrays.setDimensions(arrayOutput, {"N"});
    arrays.setEquation(arrayOutput, "delayn(input, 4, N, N)");
    arrays.setSimulationSettings({0.0, 1.0, 0.25, 0.25});
    const SimulationRun arrayRun = runModel(arrays);
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("output").front().values(), (QVector<double> {1.0, 2.0, 3.0}));
    QCOMPARE(arrayRun.arraySeries("output").at(1).values(), (QVector<double> {1.0, 2.0, 3.0}));
    QCOMPARE(arrayRun.arraySeries("output").at(2).values(), (QVector<double> {1.0625, 2.0, 3.0}));
    arrays.setSimulationSettings({0.0, 1.0, 0.25, 0.25, IntegrationMethod::RungeKutta4});
    const SimulationRun rk4 = runModel(arrays);
    QCOMPARE(rk4.arraySeries("output").front().values(), (QVector<double> {1.0, 2.0, 3.0}));
    QCOMPARE(rk4.arraySeries("output").at(2).values(), (QVector<double> {1.0625, 2.0, 3.0}));

    arrays.setSimulationSettings({0.0, 2.25, 0.25, 0.25});
    arrays.setEquation(arrayOutput, "delay(input, N, N)");
    const SimulationRun fixed = runModel(arrays);
    QCOMPARE(fixed.status(), SimulationRunStatus::Completed);
    QCOMPARE(fixed.arraySeries("output").at(4).values(), (QVector<double> {1.0, 2.0, 3.0}));
    QCOMPARE(fixed.arraySeries("output").at(5).values(), (QVector<double> {2.0, 2.0, 3.0}));
    QCOMPARE(fixed.arraySeries("output").at(8).values(), (QVector<double> {2.0, 2.0, 3.0}));
    QCOMPARE(fixed.arraySeries("output").at(9).values(), (QVector<double> {2.0, 3.0, 3.0}));
    arrays.setSimulationSettings({0.0, 2.25, 0.25, 0.25, IntegrationMethod::RungeKutta4});
    const SimulationRun fixedRk4 = runModel(arrays);
    QCOMPARE(fixedRk4.status(), SimulationRunStatus::Completed);
    QCOMPARE(fixedRk4.arraySeries("output").at(5).values(), (QVector<double> {2.0, 2.0, 3.0}));
    QCOMPARE(fixedRk4.arraySeries("output").at(9).values(), (QVector<double> {2.0, 3.0, 3.0}));
    arrays.setEquation(arrayOutput, "delay(input, 16.25, N)");
    QCOMPARE(runModel(arrays).status(), SimulationRunStatus::Failed);

    Document reordered;
    reordered.defineDimension("A", 2);
    reordered.defineDimension("B", 2);
    const EntityId reorderedInput = reordered.createVariable(ElementKind::Variable);
    reordered.rename(reorderedInput, "input");
    reordered.setDimensions(reorderedInput, {"A", "B"});
    reordered.setEquation(reorderedInput, "A + 10 * B");
    const EntityId reorderedOutput = reordered.createVariable(ElementKind::Variable);
    reordered.rename(reorderedOutput, "output");
    reordered.setDimensions(reorderedOutput, {"B", "A"});
    reordered.setEquation(reorderedOutput, "delayn(input, 4, input, 1)");
    reordered.setSimulationSettings({0.0, 0.25, 0.25, 0.25});
    const SimulationRun reorderedRun = runModel(reordered);
    QCOMPARE(reorderedRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(reorderedRun.arraySeries("output").front().values(), (QVector<double> {11.0, 12.0, 21.0, 22.0}));
    reordered.setSimulationSettings({0.0, 0.25, 0.25, 0.25, IntegrationMethod::RungeKutta4});
    const SimulationRun reorderedRk4 = runModel(reordered);
    QCOMPARE(reorderedRk4.arraySeries("output").front().values(), (QVector<double> {11.0, 12.0, 21.0, 22.0}));

    Document conditional;
    const EntityId conditionalOutput = conditional.createVariable(ElementKind::Variable);
    conditional.rename(conditionalOutput, "output");
    conditional.setEquation(conditionalOutput, "if_then_else(0, delay(1, 1, 0), 5)");
    conditional.setSimulationSettings({0.0, 1.0, 0.25, 0.25});
    const SimulationRun skipped = runModel(conditional);
    QCOMPARE(skipped.status(), SimulationRunStatus::Completed);
    QCOMPARE(skipped.series("output"), (QVector<double> {5.0, 5.0, 5.0, 5.0, 5.0}));

    Document mixed;
    const EntityId fixedOutput = mixed.createVariable(ElementKind::Variable);
    mixed.rename(fixedOutput, "fixed");
    mixed.setEquation(fixedOutput, "delay(1, 1, 0)");
    const EntityId discreteOutput = mixed.createVariable(ElementKind::Variable);
    mixed.rename(discreteOutput, "discrete");
    mixed.setEquation(discreteOutput, "delayn(1, 2, 0, 2)");
    const EntityId continuousOutput = mixed.createVariable(ElementKind::Variable);
    mixed.rename(continuousOutput, "continuous");
    mixed.setEquation(continuousOutput, "delay1(1, 2, 0)");
    mixed.setSimulationSettings({0.0, 0.5, 0.25, 0.25, IntegrationMethod::RungeKutta4});
    const SimulationRun mixedRun = runModel(mixed);
    QCOMPARE(mixedRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(mixedRun.series("fixed"), (QVector<double> {0.0, 0.0, 0.0}));
    QCOMPARE(mixedRun.series("discrete"), (QVector<double> {0.0, 0.0, 0.0625}));
    QVERIFY(mixedRun.series("continuous").back() > 0.2);
    QVERIFY(mixedRun.series("continuous").back() < 0.23);

    Document macro;
    MacroDefinitionData definition;
    definition.displayName = "Stateful";
    definition.parameters = {{"x", {}}};
    definition.equations = {{definition.displayName, "DELAY1(x, 2)"}};
    macro.defineMacro(definition);
    const EntityId macroOutput = macro.createVariable(ElementKind::Variable);
    macro.rename(macroOutput, "macro_output");
    macro.setEquation(macroOutput, "Stateful(1)");
    macro.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun macroRun = runModel(macro);
    QCOMPARE(macroRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(macroRun.series("macro_output"), (QVector<double> {1.0, 1.0, 1.0}));

    Document nested;
    const EntityId nestedOutput = nested.createVariable(ElementKind::Variable);
    nested.setEquation(nestedOutput, "1 + delayn(1, 2, 1, 2)");
    nested.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    QVERIFY(hasIssue(compileSimulation(nested), "invalid-delayn-placement"));
    nested.setEquation(nestedOutput, "ABS(delayn(1, 2, 1, 2))");
    QVERIFY(hasIssue(compileSimulation(nested), "invalid-delayn-placement"));

    Document fixedPlacement;
    const EntityId fixedPlacementOutput = fixedPlacement.createVariable(ElementKind::Variable);
    fixedPlacement.setEquation(fixedPlacementOutput, "ABS(delay_fixed(1, 1, 0))");
    QVERIFY(hasIssue(compileSimulation(fixedPlacement), "invalid-delay-fixed-placement"));
}

void TestSimulation::delayIntegrationBenchmarks()
{
    const struct {
        QString function;
        double euler;
        double exact;
    } cases[] = {
        {"delay1", 0.125, 1.0 - std::exp(-0.125)},
        {"delay3", 0.0, 1.0 - std::exp(-0.375) * (1.0 + 0.375 + 0.375 * 0.375 / 2.0)}
    };
    for (const auto &entry : cases) {
        Document document;
        const EntityId output = document.createVariable(ElementKind::Variable);
        document.rename(output, "output");
        document.setEquation(output, entry.function + "(1, 2, 0)");
        document.setSimulationSettings({0.0, 0.25, 0.25, 0.25});
        const SimulationRun euler = runModel(document);
        QCOMPARE(euler.status(), SimulationRunStatus::Completed);
        expectNear(euler.series("output").back(), entry.euler, 1e-12);

        double previousError = 0.0;
        for (int refinement = 0; refinement < 4; ++refinement) {
            const double dt = 0.25 / std::pow(2.0, refinement);
            document.setSimulationSettings({0.0, 0.25, dt, dt, IntegrationMethod::RungeKutta4});
            const SimulationRun rk4 = runModel(document);
            QCOMPARE(rk4.status(), SimulationRunStatus::Completed);
            const double error = std::abs(rk4.series("output").back() - entry.exact);
            if (previousError > 0.0)
                QVERIFY2(previousError / error > 12.0, qPrintable(entry.function + " did not converge at fourth order"));
            previousError = error;
        }
        QVERIFY(previousError < 1e-7);
    }
}

void TestSimulation::compilationDiagnostics()
{
    Document missing;
    const EntityId missingStock = missing.createVariable(ElementKind::Stock);
    const SimulationCompileResult missingResult = compileSimulation(missing);
    QVERIFY(hasIssue(missingResult, "missing-stock-initial-formula"));
    QCOMPARE(missingResult.issues.front().entityId, missingStock);
    QCOMPARE(missingResult.issues.front().message, QStringLiteral("Stock has no initial value formula."));

    Document missingVariable;
    const EntityId variable = missingVariable.createVariable(ElementKind::Variable);
    const SimulationCompileResult variableResult = compileSimulation(missingVariable);
    QVERIFY(hasIssue(variableResult, "missing-simulation-equation"));
    QCOMPARE(variableResult.issues.front().entityId, variable);
    QCOMPARE(variableResult.issues.front().message, QStringLiteral("Variable has no simulation equation."));

    Document unsupported;
    const EntityId unsupportedOutput = unsupported.createVariable(ElementKind::Variable);
    unsupported.setEquation(unsupportedOutput, "LOOKUP(1)");
    QVERIFY(hasIssue(compileSimulation(unsupported), "unsupported-simulation-function"));

    Document data;
    const EntityId dataElement = data.createVariable(ElementKind::Variable);
    data.setEquation(dataElement, "1");
    QVERIFY(compileSimulation(data).plan);

    Document array;
    array.defineDimension("N", 2);
    const EntityId arrayElement = array.createVariable(ElementKind::Variable);
    array.setDimensions(arrayElement, {"N"});
    array.setElementEquation(arrayElement, {0}, "1");
    array.setElementEquation(arrayElement, {1}, "2");
    QVERIFY(compileSimulation(array).plan);

    Document initialCycle;
    const EntityId firstStock = initialCycle.createVariable(ElementKind::Stock);
    const EntityId secondStock = initialCycle.createVariable(ElementKind::Stock);
    initialCycle.rename(firstStock, "First");
    initialCycle.rename(secondStock, "Second");
    initialCycle.setInitialEquation(firstStock, "Second");
    initialCycle.setInitialEquation(secondStock, "First");
    QVERIFY(hasIssue(compileSimulation(initialCycle), "simultaneous-initial-equations"));

    Document runtimeCycle;
    const EntityId first = runtimeCycle.createVariable(ElementKind::Variable);
    const EntityId second = runtimeCycle.createVariable(ElementKind::Variable);
    runtimeCycle.rename(first, "First");
    runtimeCycle.rename(second, "Second");
    runtimeCycle.setEquation(first, "Second");
    runtimeCycle.setEquation(second, "First");
    QVERIFY(hasIssue(compileSimulation(runtimeCycle), "simultaneous-equations"));

}

void TestSimulation::cancellationAndRuntimeFailure()
{
    const Document document = exponentialDocument(1.0);
    int checks = 0;
    const SimulationRun cancelled = runModel(document, [&checks]() { return ++checks >= 3; });
    QCOMPARE(cancelled.status(), SimulationRunStatus::Cancelled);
    QVERIFY(!cancelled.times().isEmpty());
    QVERIFY(cancelled.times().size() < 2);
    QVERIFY(hasIssue(SimulationCompileResult {{}, cancelled.issues()}, "simulation-cancelled"));

    Document failure;
    const EntityId stock = failure.createVariable(ElementKind::Stock);
    const EntityId cloud = failure.createCloud();
    const EntityId flow = failure.createFlow(cloud, stock);
    failure.rename(stock, "stock");
    failure.setInitialEquation(stock, "1");
    failure.setEquation(flow, "1 / (Stock - 1)");
    const SimulationRun failed = runModel(failure);
    QCOMPARE(failed.status(), SimulationRunStatus::Failed);
    QVERIFY(failed.times().isEmpty());
    QVERIFY(failed.series("stock").isEmpty());
    QVERIFY(failed.arraySeries("stock").isEmpty());
    QVERIFY(failed.series("missing").isEmpty());
    QVERIFY(!failed.issues().isEmpty());
    QCOMPARE(failed.issues().front().code, QStringLiteral("non-finite-simulation-value"));
}

} // namespace

QObject *createTestSimulation()
{
    return new TestSimulation;
}
#include "TestSimulation.moc"
