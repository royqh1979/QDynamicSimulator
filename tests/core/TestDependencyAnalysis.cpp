#include <core/Document.h>
#include <core/Macro.h>
#include <core/formula/Function.h>
#include <core/simulation/Simulation.h>
#include <simulation/DependencyAnalysis.h>

#include <QtTest>

#include <cmath>

using namespace qds::core;

namespace {

std::unique_ptr<FormulaNode> reference(EntityId id)
{
    return std::make_unique<BoundReferenceNode>(ReferenceTargetKind::ModelVariable, QStringLiteral("input"), 0, 0,
        SourceSpan {}, id);
}

std::unique_ptr<FormulaNode> call(const QString &name, std::vector<std::unique_ptr<FormulaNode>> arguments)
{
    const FunctionSignature *signature = findFunctionSignature(name);
    return std::make_unique<BuiltinCallNode>(name, *signature, std::move(arguments), SourceSpan {});
}

void setFormula(std::unordered_map<EntityId, CompiledElementFormula> &formulas, EntityId owner,
    std::unique_ptr<FormulaNode> root)
{
    CompiledElementFormula compiled;
    compiled.formula = CompiledFormula(std::move(root));
    formulas.emplace(owner, std::move(compiled));
}

bool hasIssue(const SimulationCompileResult &compiled, const QString &code)
{
    return std::any_of(compiled.issues.begin(), compiled.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

} // namespace

class TestDependencyAnalysis : public QObject
{
    Q_OBJECT

private slots:
    void functionDependencyRegistry();
    void activeInitialPhases();
    void integratedStatePhases();
    void cachedValuePhases();
    void boundIdentityAndOutputProducers();
    void arrayElementFormulas();
    void splitSchedulingDetection();
    void cachedValueFeedbackModels();
    void delayAnalysisTasks();
    void delayFeedbackModels();
    void adjacentDelayFusion();
};

void TestDependencyAnalysis::functionDependencyRegistry()
{
    const FunctionSignature *ordinary = findFunctionSignature(QStringLiteral("abs"));
    QVERIFY(ordinary);
    QCOMPARE(ordinary->dependency.output, FunctionOutputDependency::Algebraic);
    QVERIFY(!ordinary->dependency.requiresSplitScheduling);
    QVERIFY(!ordinary->dependency.arguments);

    const FunctionSignature *active = findFunctionSignature(QStringLiteral("active_initial"));
    QVERIFY(active && active->dependency.arguments);
    QCOMPARE(active->dependency.output, FunctionOutputDependency::Algebraic);
    QCOMPARE(active->dependency.arguments[0].phase, FunctionArgumentPhase::RuntimeCaller);
    QCOMPARE(active->dependency.arguments[1].phase, FunctionArgumentPhase::Initialization);

    const FunctionSignature *integ = findFunctionSignature(QStringLiteral("integ"));
    const FunctionSignature *integr = findFunctionSignature(QStringLiteral("integr"));
    QVERIFY(integ && integr);
    QCOMPARE(integ->dependency.output, FunctionOutputDependency::StoredState);
    QCOMPARE(integ->dependency.arguments[0].phase, FunctionArgumentPhase::Rate);
    QCOMPARE(integ->dependency.arguments[1].phase, FunctionArgumentPhase::Initialization);
    QCOMPARE(integ->dependency.arguments, integr->dependency.arguments);

    const FunctionSignature *forecast = findFunctionSignature(QStringLiteral("forecast"));
    const FunctionSignature *forcst = findFunctionSignature(QStringLiteral("forcst"));
    QVERIFY(forecast && forcst);
    QVERIFY(forecast->dependency.arguments[0].alsoRate);
    QVERIFY(forecast->dependency.arguments[1].alsoRate);
    QCOMPARE(forecast->dependency.arguments[2].phase, FunctionArgumentPhase::RuntimeCaller);
    QCOMPARE(forecast->dependency.arguments, forcst->dependency.arguments);

    const FunctionSignature *trend = findFunctionSignature(QStringLiteral("trend"));
    QVERIFY(trend);
    QCOMPARE(trend->dependency.arguments[2].phase, FunctionArgumentPhase::Initialization);

    const FunctionSignature *initial = findFunctionSignature(QStringLiteral("initial"));
    const FunctionSignature *previous = findFunctionSignature(QStringLiteral("previous"));
    const FunctionSignature *sample = findFunctionSignature(QStringLiteral("sample_if_true"));
    QVERIFY(initial && previous && sample);
    QCOMPARE(initial->dependency.arguments[0].phase, FunctionArgumentPhase::Initialization);
    QCOMPARE(previous->dependency.arguments[0].phase, FunctionArgumentPhase::Commit);
    QCOMPARE(previous->dependency.arguments[1].phase, FunctionArgumentPhase::Initialization);
    QCOMPARE(sample->dependency.arguments[0].phase, FunctionArgumentPhase::Caller);
    QCOMPARE(sample->dependency.arguments[1].phase, FunctionArgumentPhase::Caller);
    QCOMPARE(sample->dependency.arguments[2].phase, FunctionArgumentPhase::Initialization);

    for (const QString &name : {QStringLiteral("delay1"), QStringLiteral("smooth"), QStringLiteral("delayn"),
             QStringLiteral("smthn"), QStringLiteral("delay_fixed"), QStringLiteral("delayp")}) {
        const FunctionSignature *delay = findFunctionSignature(name);
        QVERIFY2(delay, qPrintable(name));
        QCOMPARE(delay->dependency.output, FunctionOutputDependency::StoredState);
        QVERIFY(delay->dependency.requiresSplitScheduling);
    }
}

void TestDependencyAnalysis::activeInitialPhases()
{
    std::vector<std::unique_ptr<FormulaNode>> nestedArguments;
    nestedArguments.push_back(reference(2));
    std::vector<std::unique_ptr<FormulaNode>> activeArguments;
    activeArguments.push_back(call(QStringLiteral("abs"), std::move(nestedArguments)));
    activeArguments.push_back(reference(3));
    auto root = call(QStringLiteral("active_initial"), std::move(activeArguments));

    std::unordered_map<EntityId, CompiledElementFormula> formulas;
    setFormula(formulas, 1, std::move(root));
    const SimulationBindingView binding {&formulas};
    const SimulationDependencyAnalysis analysis = analyzeSimulationDependencies(binding);

    QCOMPARE(analysis.initialization.value(1), (QSet<EntityId> {3}));
    QCOMPARE(analysis.evaluation.value(1), (QSet<EntityId> {2}));
    QVERIFY(analysis.rate.isEmpty());
    QVERIFY(analysis.commit.isEmpty());
    QCOMPARE(analysis.runtime.value(1), (QSet<EntityId> {2}));
}

void TestDependencyAnalysis::integratedStatePhases()
{
    std::unordered_map<EntityId, CompiledElementFormula> formulas;
    std::vector<std::unique_ptr<FormulaNode>> integArguments;
    integArguments.push_back(reference(10));
    integArguments.push_back(reference(11));
    setFormula(formulas, 1, call(QStringLiteral("integ"), std::move(integArguments)));

    std::vector<std::unique_ptr<FormulaNode>> forecastArguments;
    forecastArguments.push_back(reference(10));
    forecastArguments.push_back(reference(11));
    forecastArguments.push_back(reference(12));
    setFormula(formulas, 2, call(QStringLiteral("forecast"), std::move(forecastArguments)));

    std::vector<std::unique_ptr<FormulaNode>> trendArguments;
    trendArguments.push_back(reference(10));
    trendArguments.push_back(reference(11));
    trendArguments.push_back(reference(12));
    setFormula(formulas, 3, call(QStringLiteral("trend"), std::move(trendArguments)));

    const SimulationBindingView binding {&formulas};
    const SimulationDependencyAnalysis analysis = analyzeSimulationDependencies(binding);

    QCOMPARE(analysis.initialization.value(1), (QSet<EntityId> {11}));
    QVERIFY(!analysis.evaluation.contains(1));
    QCOMPARE(analysis.rate.value(1), (QSet<EntityId> {10}));
    QCOMPARE(analysis.runtime.value(1), (QSet<EntityId> {10}));

    QCOMPARE(analysis.initialization.value(2), (QSet<EntityId> {10, 11}));
    QCOMPARE(analysis.evaluation.value(2), (QSet<EntityId> {10, 11, 12}));
    QCOMPARE(analysis.rate.value(2), (QSet<EntityId> {10, 11}));
    QCOMPARE(analysis.runtime.value(2), (QSet<EntityId> {10, 11, 12}));

    QCOMPARE(analysis.initialization.value(3), (QSet<EntityId> {10, 11, 12}));
    QCOMPARE(analysis.evaluation.value(3), (QSet<EntityId> {10, 11}));
    QCOMPARE(analysis.rate.value(3), (QSet<EntityId> {10, 11}));
}

void TestDependencyAnalysis::cachedValuePhases()
{
    std::unordered_map<EntityId, CompiledElementFormula> formulas;
    std::vector<std::unique_ptr<FormulaNode>> initialArguments;
    initialArguments.push_back(reference(10));
    setFormula(formulas, 1, call(QStringLiteral("initial"), std::move(initialArguments)));

    std::vector<std::unique_ptr<FormulaNode>> previousArguments;
    previousArguments.push_back(reference(10));
    previousArguments.push_back(reference(11));
    setFormula(formulas, 2, call(QStringLiteral("previous"), std::move(previousArguments)));

    std::vector<std::unique_ptr<FormulaNode>> sampleArguments;
    sampleArguments.push_back(reference(10));
    sampleArguments.push_back(reference(11));
    sampleArguments.push_back(reference(12));
    setFormula(formulas, 3, call(QStringLiteral("sample_if_true"), std::move(sampleArguments)));

    const SimulationBindingView binding {&formulas};
    const SimulationDependencyAnalysis analysis = analyzeSimulationDependencies(binding);

    QCOMPARE(analysis.initialization.value(1), (QSet<EntityId> {10}));
    QVERIFY(!analysis.scheduling.contains(1));
    QVERIFY(!analysis.runtime.contains(1));

    QCOMPARE(analysis.initialization.value(2), (QSet<EntityId> {11}));
    QCOMPARE(analysis.commit.value(2), (QSet<EntityId> {10}));
    QVERIFY(!analysis.scheduling.contains(2));
    QCOMPARE(analysis.runtime.value(2), (QSet<EntityId> {10}));

    QCOMPARE(analysis.initialization.value(3), (QSet<EntityId> {10, 11, 12}));
    QCOMPARE(analysis.scheduling.value(3), (QSet<EntityId> {10, 11}));
    QCOMPARE(analysis.runtime.value(3), (QSet<EntityId> {10, 11}));
}

void TestDependencyAnalysis::boundIdentityAndOutputProducers()
{
    std::unordered_map<EntityId, CompiledElementFormula> formulas;
    setFormula(formulas, 1, reference(8));

    std::vector<std::unique_ptr<FormulaNode>> lookupArguments;
    lookupArguments.push_back(reference(9));
    lookupArguments.push_back(std::make_unique<NumberNode>(1.5, SourceSpan {}));
    setFormula(formulas, 2, call(QStringLiteral("lookup_forward"), std::move(lookupArguments)));

    QHash<EntityId, EntityId> outputProducers;
    outputProducers.insert(8, 20);
    const SimulationBindingView binding {&formulas, &outputProducers};
    const SimulationDependencyAnalysis analysis = analyzeSimulationDependencies(binding);

    QCOMPARE(analysis.initialization.value(1), (QSet<EntityId> {20}));
    QCOMPARE(analysis.evaluation.value(1), (QSet<EntityId> {20}));
    QCOMPARE(analysis.initialization.value(2), (QSet<EntityId> {9}));
    QCOMPARE(analysis.evaluation.value(2), (QSet<EntityId> {9}));
    QVERIFY(!analysis.initialization.value(2).contains(2));
}

void TestDependencyAnalysis::arrayElementFormulas()
{
    CompiledElementFormula compiled;
    compiled.formula = CompiledFormula(reference(10));
    CompiledArrayElementFormula element;
    element.indices = {0};
    element.formula = CompiledFormula(reference(11));
    compiled.elements.push_back(std::move(element));

    std::unordered_map<EntityId, CompiledElementFormula> formulas;
    formulas.emplace(1, std::move(compiled));
    const SimulationBindingView binding {&formulas};
    const SimulationDependencyAnalysis analysis = analyzeSimulationDependencies(binding);

    QCOMPARE(analysis.initialization.value(1), (QSet<EntityId> {10, 11}));
    QCOMPARE(analysis.evaluation.value(1), (QSet<EntityId> {10, 11}));
}

void TestDependencyAnalysis::splitSchedulingDetection()
{
    Document plain;
    const EntityId plainOutput = plain.createVariable(ElementKind::Variable);
    plain.setEquation(plainOutput, "active_initial(TIME, 0)");
    const SimulationCompileResult plainCompiled = compileSimulation(plain);
    QVERIFY2(plainCompiled.plan.has_value(),
        qPrintable(plainCompiled.issues.isEmpty() ? QStringLiteral("unknown") : plainCompiled.issues.first().code));
    QVERIFY(!plainCompiled.plan->requiresSplitScheduling());

    Document delay;
    const EntityId delayOutput = delay.createVariable(ElementKind::Variable);
    delay.setEquation(delayOutput, "SMOOTH(TIME, 1)");
    const SimulationCompileResult delayCompiled = compileSimulation(delay);
    QVERIFY(delayCompiled.plan);
    QVERIFY(delayCompiled.plan->requiresSplitScheduling());

    Document macro;
    MacroDefinitionData definition;
    definition.displayName = "MySmooth";
    definition.parameters = {{"x", {}}};
    definition.equations = {{definition.displayName, "SMOOTH(x, 1)"}};
    QVERIFY(macro.defineMacro(definition));
    const EntityId macroOutput = macro.createVariable(ElementKind::Variable);
    macro.setEquation(macroOutput, "MySmooth(TIME)");
    const SimulationCompileResult macroCompiled = compileSimulation(macro);
    QVERIFY(macroCompiled.plan);
    QVERIFY(macroCompiled.plan->requiresSplitScheduling());
}

void TestDependencyAnalysis::cachedValueFeedbackModels()
{
    const auto add = [](Document &document, const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
        return id;
    };

    for (bool indirect : {false, true}) {
        Document document;
        const EntityId previous = add(document, "a", "PREVIOUS(b, 0)");
        if (indirect)
            add(document, "c", "a + 1");
        const EntityId driver = add(document, "b", indirect ? "c" : "a + 1");
        document.setSimulationSettings({0.0, 3.0, 1.0, 1.0});
        const SimulationCompileResult compiled = compileSimulation(document);
        QVERIFY2(compiled.plan.has_value(), qPrintable(compiled.issues.isEmpty()
            ? QStringLiteral("unknown") : compiled.issues.first().code));
        QVERIFY(compiled.plan->references(previous).contains(driver));
        for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
            document.setSimulationSettings({0.0, 3.0, 1.0, 1.0, method});
            const SimulationCompileResult methodCompiled = compileSimulation(document);
            QVERIFY(methodCompiled.plan);
            const SimulationRun run = SimulationRunner(*methodCompiled.plan).run();
            QCOMPARE(run.status(), SimulationRunStatus::Completed);
            QCOMPARE(run.series("a"), (QVector<double> {0.0, 1.0, 2.0, 3.0}));
            QCOMPARE(run.series("b"), (QVector<double> {1.0, 2.0, 3.0, 4.0}));
        }
    }

    Document initial;
    add(initial, "a", "INITIAL(b)");
    add(initial, "b", "active_initial(a + 1, 0)");
    add(initial, "c", "REINITIAL(d)");
    add(initial, "d", "active_initial(c + 1, 0)");
    initial.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationCompileResult initialCompiled = compileSimulation(initial);
    QVERIFY(initialCompiled.plan);
    const SimulationRun initialRun = SimulationRunner(*initialCompiled.plan).run();
    QCOMPARE(initialRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(initialRun.series("a"), (QVector<double> {0.0, 0.0}));
    QCOMPARE(initialRun.series("b"), (QVector<double> {1.0, 1.0}));
    QCOMPARE(initialRun.series("c"), (QVector<double> {0.0, 0.0}));
    QCOMPARE(initialRun.series("d"), (QVector<double> {1.0, 1.0}));

    Document sample;
    add(sample, "a", "SAMPLE_IF_TRUE(0, 1, b)");
    add(sample, "b", "active_initial(a + 1, 5)");
    sample.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationCompileResult sampleCompiled = compileSimulation(sample);
    QVERIFY2(sampleCompiled.plan.has_value(),
        qPrintable(sampleCompiled.issues.isEmpty() ? QStringLiteral("unknown") : sampleCompiled.issues.first().code));
    const SimulationRun sampleRun = SimulationRunner(*sampleCompiled.plan).run();
    QCOMPARE(sampleRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(sampleRun.series("a"), (QVector<double> {5.0, 5.0}));
    QCOMPARE(sampleRun.series("b"), (QVector<double> {6.0, 6.0}));

    Document arrays;
    arrays.defineDimension("N", 2);
    const EntityId previousArray = add(arrays, "a", "PREVIOUS(b, 0)");
    const EntityId driverArray = add(arrays, "b", "a + 1");
    arrays.setDimensions(previousArray, {"N"});
    arrays.setDimensions(driverArray, {"N"});
    arrays.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationCompileResult arrayCompiled = compileSimulation(arrays);
    QVERIFY(arrayCompiled.plan);
    const SimulationRun arrayRun = SimulationRunner(*arrayCompiled.plan).run();
    QCOMPARE(arrayRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(arrayRun.arraySeries("a").at(0).values(), (QVector<double> {0.0, 0.0}));
    QCOMPARE(arrayRun.arraySeries("a").at(1).values(), (QVector<double> {1.0, 1.0}));
    QCOMPARE(arrayRun.arraySeries("a").at(2).values(), (QVector<double> {2.0, 2.0}));
    QCOMPARE(arrayRun.arraySeries("b").at(2).values(), (QVector<double> {3.0, 3.0}));

    Document initialCycle;
    add(initialCycle, "a", "PREVIOUS(b, b)");
    add(initialCycle, "b", "a + 1");
    QVERIFY(hasIssue(compileSimulation(initialCycle), "simultaneous-initial-equations"));

    Document algebraicCycle;
    add(algebraicCycle, "a", "b + 1");
    add(algebraicCycle, "b", "a + 1");
    QVERIFY(hasIssue(compileSimulation(algebraicCycle), "simultaneous-equations"));

    Document sampleCycle;
    add(sampleCycle, "a", "SAMPLE_IF_TRUE(1, b, 0)");
    add(sampleCycle, "b", "a + 1");
    QVERIFY(hasIssue(compileSimulation(sampleCycle), "simultaneous-initial-equations"));
}

void TestDependencyAnalysis::delayAnalysisTasks()
{
    std::unordered_map<EntityId, CompiledElementFormula> formulas;
    std::vector<std::unique_ptr<FormulaNode>> activeArguments;
    activeArguments.push_back(reference(2));
    activeArguments.push_back(std::make_unique<NumberNode>(1.0, SourceSpan {}));
    setFormula(formulas, 1, call(QStringLiteral("active_initial"), std::move(activeArguments)));
    std::vector<std::unique_ptr<FormulaNode>> smoothArguments;
    smoothArguments.push_back(reference(1));
    smoothArguments.push_back(std::make_unique<NumberNode>(0.5, SourceSpan {}));
    setFormula(formulas, 2, call(QStringLiteral("smooth"), std::move(smoothArguments)));

    const SimulationBindingView binding {&formulas};
    const SimulationDependencyAnalysis analysis = analyzeSimulationDependencies(binding);
    QCOMPARE(analysis.evaluation.value(1), (QSet<EntityId> {2}));
    QVERIFY(!analysis.evaluation.contains(2));
    QCOMPARE(analysis.rate.value(2), (QSet<EntityId> {1}));
    QCOMPARE(analysis.delaySampling.size(), 1);
    QCOMPARE(analysis.delaySampling.front().owner, EntityId {2});
    QCOMPARE(analysis.delaySampling.front().dependencies, (QSet<EntityId> {1}));
    QVERIFY(analysis.delayInitialization.isEmpty());

    std::unordered_map<EntityId, CompiledElementFormula> nestedFormulas;
    std::vector<std::unique_ptr<FormulaNode>> nestedDelayArguments;
    nestedDelayArguments.push_back(std::make_unique<NumberNode>(0.0, SourceSpan {}));
    nestedDelayArguments.push_back(std::make_unique<NumberNode>(1.0, SourceSpan {}));
    std::vector<std::unique_ptr<FormulaNode>> nestedActiveArguments;
    nestedActiveArguments.push_back(call(QStringLiteral("smooth"), std::move(nestedDelayArguments)));
    nestedActiveArguments.push_back(std::make_unique<NumberNode>(0.0, SourceSpan {}));
    setFormula(nestedFormulas, 1, call(QStringLiteral("active_initial"), std::move(nestedActiveArguments)));
    const SimulationBindingView nestedBinding {&nestedFormulas};
    const SimulationDependencyAnalysis nested = analyzeSimulationDependencies(nestedBinding);
    QCOMPARE(nested.delayInitialization.size(), 1);
    QCOMPARE(nested.delaySampling.size(), 1);

    std::unordered_map<EntityId, CompiledElementFormula> materialFormulas;
    std::vector<std::unique_ptr<FormulaNode>> materialArguments;
    materialArguments.push_back(reference(10));
    materialArguments.push_back(reference(11));
    setFormula(materialFormulas, 3, call(QStringLiteral("delay1"), std::move(materialArguments)));
    const SimulationBindingView materialBinding {&materialFormulas};
    const SimulationDependencyAnalysis material = analyzeSimulationDependencies(materialBinding);
    QCOMPARE(material.initialization.value(3), (QSet<EntityId> {10, 11}));
    QCOMPARE(material.evaluation.value(3), (QSet<EntityId> {11}));
    QCOMPARE(material.rate.value(3), (QSet<EntityId> {10, 11}));
    QCOMPARE(material.delaySampling.size(), 1);
    QCOMPARE(material.delaySampling.front().dependencies, (QSet<EntityId> {10, 11}));
    QVERIFY(material.delayInitialization.isEmpty());
}

void TestDependencyAnalysis::delayFeedbackModels()
{
    const auto add = [](Document &document, const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
        return id;
    };
    const auto expectNear = [](double actual, double expected) {
        QVERIFY2(std::abs(actual - expected) < 1e-4,
            qPrintable(QStringLiteral("%1 != %2").arg(actual).arg(expected)));
    };

    Document smooth;
    add(smooth, "a", "active_initial(s + TIME * SIN(TIME), 1)");
    add(smooth, "s", "SMOOTH(a, 0.5)");
    smooth.setSimulationSettings({0.0, 2.0, 0.25, 0.25, IntegrationMethod::RungeKutta4});
    const SimulationCompileResult smoothCompiled = compileSimulation(smooth);
    QVERIFY2(smoothCompiled.plan.has_value(), qPrintable(smoothCompiled.issues.isEmpty()
        ? QStringLiteral("unknown") : smoothCompiled.issues.first().code));
    const SimulationRun smoothRun = SimulationRunner(*smoothCompiled.plan).run();
    QCOMPARE(smoothRun.status(), SimulationRunStatus::Completed);
    const QVector<double> smoothTimes = smoothRun.times();
    const QVector<double> smoothValues = smoothRun.series("s");
    const QVector<double> activeValues = smoothRun.series("a");
    QCOMPARE(smoothValues.size(), smoothTimes.size());
    for (int index = 0; index < smoothTimes.size(); ++index) {
        const double time = smoothTimes[index];
        const double expected = 1.0 + 2.0 * (std::sin(time) - time * std::cos(time));
        expectNear(smoothValues[index], expected);
        expectNear(activeValues[index], expected + time * std::sin(time));
    }

    Document material;
    add(material, "a", "active_initial(d + TIME, 1)");
    add(material, "d", "DELAY1(a, 1)");
    material.setSimulationSettings({0.0, 2.0, 0.25, 0.25, IntegrationMethod::RungeKutta4});
    const SimulationCompileResult materialCompiled = compileSimulation(material);
    QVERIFY(materialCompiled.plan);
    const SimulationRun materialRun = SimulationRunner(*materialCompiled.plan).run();
    QCOMPARE(materialRun.status(), SimulationRunStatus::Completed);
    const QVector<double> materialTimes = materialRun.times();
    for (int index = 0; index < materialTimes.size(); ++index) {
        const double time = materialTimes[index];
        const double expected = 1.0 + time * time / 2.0;
        expectNear(materialRun.series("d")[index], expected);
        expectNear(materialRun.series("a")[index], expected + time);
    }

    Document informationTime;
    add(informationTime, "a", "active_initial(s + TIME, 1)");
    add(informationTime, "s", "SMOOTH(a, t)");
    add(informationTime, "t", "1 + 0 * a");
    informationTime.setSimulationSettings({0.0, 1.0, 0.25, 0.25, IntegrationMethod::RungeKutta4});
    QVERIFY(compileSimulation(informationTime).plan);

    Document materialCycle;
    add(materialCycle, "a", "active_initial(d + TIME, 1)");
    add(materialCycle, "d", "DELAY1(a, t)");
    add(materialCycle, "t", "a");
    QVERIFY(hasIssue(compileSimulation(materialCycle), "simultaneous-equations"));

    Document multiple;
    add(multiple, "a", "active_initial(first + second + TIME, 2)");
    add(multiple, "first", "SMOOTH(a, 1)");
    add(multiple, "second", "DELAY1(a, 1)");
    add(multiple, "nested", "SMOOTH(DELAY1(a, 1), 1)");
    multiple.setSimulationSettings({0.0, 1.0, 0.25, 0.25, IntegrationMethod::RungeKutta4});
    const SimulationCompileResult multipleCompiled = compileSimulation(multiple);
    QVERIFY(multipleCompiled.plan);
    QCOMPARE(SimulationRunner(*multipleCompiled.plan).run().status(), SimulationRunStatus::Completed);

    Document initialOnly;
    add(initialOnly, "a", "INITIAL(SMOOTH(TIME, 1))");
    initialOnly.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationCompileResult initialCompiled = compileSimulation(initialOnly);
    QVERIFY(initialCompiled.plan);
    const SimulationRun initialRun = SimulationRunner(*initialCompiled.plan).run();
    QCOMPARE(initialRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(initialRun.series("a"), (QVector<double> {0.0, 0.0, 0.0}));

    Document pipeline;
    add(pipeline, "a", "active_initial(d + TIME, 1)");
    add(pipeline, "d", "DELAYP(a, 1:p)");
    const EntityId pipelineOutput = pipeline.createVariable(ElementKind::Variable);
    pipeline.rename(pipelineOutput, "p");
    pipeline.setSimulationSettings({0.0, 1.0, 0.25, 0.25});
    const SimulationCompileResult pipelineCompiled = compileSimulation(pipeline);
    QVERIFY(pipelineCompiled.plan);
    const SimulationRun pipelineRun = SimulationRunner(*pipelineCompiled.plan).run();
    QCOMPARE(pipelineRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(pipelineRun.series("d").front(), 1.0);
    QCOMPARE(pipelineRun.series("p").front(), 1.0);
}

void TestDependencyAnalysis::adjacentDelayFusion()
{
    const auto add = [](Document &document, const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
        return id;
    };
    const auto taskCounts = [](const SimulationPlan &plan) {
        int merged = 0;
        int samples = 0;
        for (const SimulationTask &task : plan.evaluationTasks()) {
            if (task.kind == SimulationTaskKind::EvaluateAndSampleDelay)
                ++merged;
            if (task.kind == SimulationTaskKind::SampleDelayInput)
                ++samples;
        }
        return QPair<int, int> {merged, samples};
    };

    Document ordinary;
    add(ordinary, "input", "TIME");
    add(ordinary, "output", "SMOOTH(input, 1)");
    const SimulationCompileResult ordinaryCompiled = compileSimulation(ordinary);
    QVERIFY(ordinaryCompiled.plan);
    QCOMPARE(taskCounts(*ordinaryCompiled.plan), (QPair<int, int> {1, 0}));

    Document feedback;
    add(feedback, "a", "active_initial(s + TIME * SIN(TIME), 1)");
    add(feedback, "s", "SMOOTH(a, 0.5)");
    const SimulationCompileResult feedbackCompiled = compileSimulation(feedback);
    QVERIFY(feedbackCompiled.plan);
    QCOMPARE(taskCounts(*feedbackCompiled.plan), (QPair<int, int> {0, 1}));

    Document multiple;
    add(multiple, "output", "SMOOTH(TIME, 1) + DELAY1(TIME, 1)");
    const SimulationCompileResult multipleCompiled = compileSimulation(multiple);
    QVERIFY(multipleCompiled.plan);
    QCOMPARE(taskCounts(*multipleCompiled.plan), (QPair<int, int> {0, 2}));

    Document nested;
    add(nested, "output", "SMOOTH(DELAY1(TIME, 1), 1)");
    const SimulationCompileResult nestedCompiled = compileSimulation(nested);
    QVERIFY(nestedCompiled.plan);
    QCOMPARE(taskCounts(*nestedCompiled.plan), (QPair<int, int> {0, 2}));

    Document plain;
    add(plain, "output", "ABS(TIME)");
    const SimulationCompileResult plainCompiled = compileSimulation(plain);
    QVERIFY(plainCompiled.plan);
    QVERIFY(!plainCompiled.plan->requiresSplitScheduling());
    QCOMPARE(taskCounts(*plainCompiled.plan), (QPair<int, int> {0, 0}));

    Document initialOnly;
    add(initialOnly, "output", "INITIAL(SMOOTH(TIME, 1))");
    const SimulationCompileResult initialCompiled = compileSimulation(initialOnly);
    QVERIFY(initialCompiled.plan);
    QCOMPARE(taskCounts(*initialCompiled.plan), (QPair<int, int> {0, 0}));
}

QObject *createTestDependencyAnalysis()
{
    return new TestDependencyAnalysis;
}

#include "TestDependencyAnalysis.moc"
