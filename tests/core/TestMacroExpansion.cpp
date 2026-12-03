#include "../ExpandedEvaluation.h"

#include <core/MacroExpansion.h>
#include <core/simulation/Simulation.h>

#include <QtTest>

using namespace qds::core;

namespace {

MacroDefinitionData smoothMacro()
{
    MacroDefinitionData macro;
    macro.displayName = "VSMOOTH";
    macro.parameters = {{"input", {}}, {"time", {}}};
    macro.equations = {{"VSMOOTH", "INTEG((input - VSMOOTH) / time, input)"}};
    return macro;
}

class TestMacroExpansion : public QObject
{
    Q_OBJECT

private slots:
    void independentInstances();
    void statefulExpansion();
    void outputsReferenceProducers();
    void generatedAliasChainsAreForwarded();
    void originalModelElementsAreRetained();
    void singleUsePureFormulasAreInlined();
    void singleUsePureCallsAreInlined();
    void singleUseRandomCallsAreRetained();
    void conditionalAndSharedArgumentsAreRetained();
    void defaultArgumentsUsePreviousParameterScope();
    void constantMetadataUsesOnlySourceLiterals();
    void outputErrorsBelongToProducer();
    void recursionRejected();
};

void TestMacroExpansion::independentInstances()
{
    Document document;
    MacroDefinitionData scale;
    scale.displayName = "Scale";
    scale.parameters = {{"x", {}}};
    scale.equations = {{"Scale", "x * 2"}, {"extra", "x + 1"}};
    scale.outputs = {{"extra"}};
    QVERIFY(document.defineMacro(scale));
    const EntityId first = document.createVariable(ElementKind::Variable);
    document.rename(first, "first");
    document.setEquation(first, "Scale(3:first_extra)");
    const EntityId second = document.createVariable(ElementKind::Variable);
    document.rename(second, "second");
    document.setEquation(second, "Scale(4:second_extra)");
    const EntityId firstExtra = document.createVariable(ElementKind::Variable);
    document.rename(firstExtra, "first_extra");
    const EntityId secondExtra = document.createVariable(ElementKind::Variable);
    document.rename(secondExtra, "second_extra");

    MacroExpansionResult expanded = expandSimulationModel(document);
    QVERIFY(expanded.issues.isEmpty());
    QVERIFY(expanded.model);
    const ExpandedVariable *firstCall = expanded.model->findByName("scale");
    QVERIFY(!firstCall);
    const ExpandedVariable *firstResult = expanded.model->findByName("first");
    const ExpandedVariable *secondResult = expanded.model->findByName("second");
    QVERIFY(firstResult && secondResult);
    QVERIFY(firstResult->formula().root()->kind() == FormulaNodeKind::Reference);
    QVERIFY(secondResult->formula().root()->kind() == FormulaNodeKind::Reference);
    const auto *firstReference = static_cast<const ReferenceNode *>(firstResult->formula().root());
    const auto *secondReference = static_cast<const ReferenceNode *>(secondResult->formula().root());
    QVERIFY(firstReference->nameKey() != secondReference->nameKey());
    QVERIFY(expanded.model->findByName(firstReference->nameKey()));
    QVERIFY(expanded.model->findByName(secondReference->nameKey()));
}

void TestMacroExpansion::statefulExpansion()
{
    Document document;
    QVERIFY(document.defineMacro(smoothMacro()));
    const EntityId first = document.createVariable(ElementKind::Variable);
    document.rename(first, "first");
    document.setEquation(first, "VSMOOTH(3, 2)");
    const EntityId second = document.createVariable(ElementKind::Variable);
    document.rename(second, "second");
    document.setEquation(second, "VSMOOTH(4, 2)");

    MacroExpansionResult expanded = expandSimulationModel(document);
    QVERIFY(expanded.issues.isEmpty());
    QVERIFY(expanded.model);
    const ExpandedVariable *firstResult = expanded.model->findByName("first");
    const ExpandedVariable *secondResult = expanded.model->findByName("second");
    const auto *firstReference = static_cast<const ReferenceNode *>(firstResult->formula().root());
    const auto *secondReference = static_cast<const ReferenceNode *>(secondResult->formula().root());
    const ExpandedVariable *firstState = expanded.model->findByName(firstReference->nameKey());
    const ExpandedVariable *secondState = expanded.model->findByName(secondReference->nameKey());
    QVERIFY(firstState && secondState);
    QVERIFY(firstState->id() != secondState->id());
    QVERIFY(firstState->formula().root()->kind() == FormulaNodeKind::Call);
    QVERIFY(secondState->formula().root()->kind() == FormulaNodeKind::Call);
    const auto *firstInteg = static_cast<const CallNode *>(firstState->formula().root());
    const auto *secondInteg = static_cast<const CallNode *>(secondState->formula().root());
    QCOMPARE(firstInteg->nameKey(), QStringLiteral("integ"));
    QCOMPARE(secondInteg->nameKey(), QStringLiteral("integ"));
}

void TestMacroExpansion::outputsReferenceProducers()
{
    Document document;
    MacroDefinitionData macro;
    macro.displayName = "StateOut";
    macro.parameters = {{"x", {}}};
    macro.equations = {{"StateOut", "x"}, {"state", "INTEG(x, x)"}};
    macro.outputs = {{"state"}};
    QVERIFY(document.defineMacro(macro));
    const EntityId main = document.createVariable(ElementKind::Variable);
    document.rename(main, "main");
    document.setEquation(main, "StateOut(1:output)");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");

    const MacroExpansionResult expanded = expandSimulationModel(document);
    QVERIFY(expanded.issues.isEmpty());
    QVERIFY(expanded.model);
    const ExpandedVariable *target = expanded.model->find(output);
    QVERIFY(target);
    QVERIFY(target->formula().root());
    QCOMPARE(target->formula().root()->kind(), FormulaNodeKind::Reference);
    const auto *reference = static_cast<const ReferenceNode *>(target->formula().root());
    const ExpandedVariable *produced = expanded.model->findByName(reference->nameKey());
    QVERIFY(produced);
    QVERIFY(produced->id() != target->id());
    QVERIFY(produced->formula().root());
    QCOMPARE(produced->formula().root()->kind(), FormulaNodeKind::Call);
    const auto *integ = static_cast<const CallNode *>(produced->formula().root());
    QCOMPARE(integ->nameKey(), QStringLiteral("integ"));
}

void TestMacroExpansion::generatedAliasChainsAreForwarded()
{
    Document document;
    MacroDefinitionData identity {"Identity", {{"x", {}}}, "x"};
    MacroDefinitionData nested {"Nested", {{"x", {}}}, "Identity(x)"};
    QVERIFY(document.defineMacro(identity));
    QVERIFY(document.defineMacro(nested));
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setEquation(input, "5");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "Nested(input)");

    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY2(compiled.plan, compiled.issues.isEmpty() ? "Compilation failed"
        : qPrintable(compiled.issues.front().message));
    const ExpandedModel &model = compiled.plan->model();
    QCOMPARE(model.variables().size(), std::size_t(2));
    const ExpandedVariable *target = model.find(output);
    QVERIFY(target && target->formula().root());
    QCOMPARE(target->formula().root()->kind(), FormulaNodeKind::Reference);
    const auto *reference = static_cast<const ReferenceNode *>(target->formula().root());
    QCOMPARE(reference->nameKey(), QStringLiteral("input"));

    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("output"), QVector<double> {5.0});
}

void TestMacroExpansion::originalModelElementsAreRetained()
{
    Document document;
    MacroDefinitionData identity {"Identity", {{"x", {}}}, "x"};
    QVERIFY(document.defineMacro(identity));
    const EntityId global = document.createVariable(ElementKind::Variable);
    document.rename(global, "global");
    document.setEquation(global, "7");
    const EntityId stock = document.createVariable(ElementKind::Stock);
    document.rename(stock, "stock");
    document.setInitialEquation(stock, "Identity(global)");
    const EntityId cloud = document.createCloud();
    const EntityId flow = document.createFlow(cloud, stock);
    document.rename(flow, "flow");
    document.setEquation(flow, "Identity(global)");
    const EntityId alias = document.createVariable(ElementKind::Variable);
    document.rename(alias, "alias");
    document.setEquation(alias, "global");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});

    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY2(compiled.plan, compiled.issues.isEmpty() ? "Compilation failed"
        : qPrintable(compiled.issues.front().message));
    const ExpandedModel &model = compiled.plan->model();
    QVERIFY(model.find(global) && model.find(global)->kind() == ElementKind::Variable);
    QVERIFY(model.find(stock) && model.find(stock)->kind() == ElementKind::Stock);
    QVERIFY(model.find(flow) && model.find(flow)->kind() == ElementKind::Flow);
    QVERIFY(model.find(alias) && model.find(alias)->kind() == ElementKind::Variable);
    QVERIFY(model.find(alias)->formula().root());

    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("stock"), (QVector<double> {7.0, 14.0}));
    QCOMPARE(run.series("flow"), (QVector<double> {7.0, 7.0}));
    QCOMPARE(run.series("alias"), (QVector<double> {7.0, 7.0}));
}

void TestMacroExpansion::singleUsePureFormulasAreInlined()
{
    Document document;
    MacroDefinitionData scale {"Scale", {{"x", {}}, {"factor", "2"}}, "x * factor"};
    QVERIFY(document.defineMacro(scale));
    const EntityId input = document.createVariable(ElementKind::Variable);
    document.rename(input, "input");
    document.setEquation(input, "3");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "Scale(input)");
    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});

    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY2(compiled.plan, compiled.issues.isEmpty() ? "Compilation failed"
        : qPrintable(compiled.issues.front().message));
    const ExpandedModel &model = compiled.plan->model();
    QCOMPARE(model.variables().size(), std::size_t(2));
    const ExpandedVariable *target = model.find(output);
    QVERIFY(target && target->formula().root());
    QCOMPARE(target->formula().root()->kind(), FormulaNodeKind::Binary);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("output"), QVector<double> {6.0});
}

void TestMacroExpansion::singleUsePureCallsAreInlined()
{
    Document document;
    MacroDefinitionData twice {"Twice", {{"x", {}}}, "x * 2"};
    QVERIFY(document.defineMacro(twice));
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "Twice(ABS(-3))");
    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    QCOMPARE(compiled.plan->model().variables().size(), std::size_t(1));
    QCOMPARE(SimulationRunner(*compiled.plan).run().series("output"), QVector<double> {6.0});
}

void TestMacroExpansion::singleUseRandomCallsAreRetained()
{
    Document document;
    MacroDefinitionData identity {"Identity", {{"x", {}}}, "x"};
    QVERIFY(document.defineMacro(identity));
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "Identity(RANDOM(0, 1))");
    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    const ExpandedVariable *parameter = nullptr;
    for (const ExpandedVariable &variable : compiled.plan->model().variables()) {
        if (variable.nameKey().endsWith(">x"))
            parameter = &variable;
    }
    QVERIFY(parameter && parameter->formula().root());
    QCOMPARE(parameter->formula().root()->kind(), FormulaNodeKind::Call);
    QCOMPARE(SimulationRunner(*compiled.plan).run().status(), SimulationRunStatus::Completed);
}

void TestMacroExpansion::conditionalAndSharedArgumentsAreRetained()
{
    Document shared;
    MacroDefinitionData square {"Square", {{"x", {}}}, "x * x"};
    QVERIFY(shared.defineMacro(square));
    const EntityId sharedOutput = shared.createVariable(ElementKind::Variable);
    shared.rename(sharedOutput, "output");
    shared.setEquation(sharedOutput, "Square(1 + 2)");
    shared.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationCompileResult sharedCompiled = compileSimulation(shared);
    QVERIFY(sharedCompiled.plan);
    const ExpandedVariable *sharedParameter = nullptr;
    for (const ExpandedVariable &variable : sharedCompiled.plan->model().variables()) {
        if (variable.nameKey().endsWith(">x"))
            sharedParameter = &variable;
    }
    QVERIFY(sharedParameter && sharedParameter->formula().root());
    QCOMPARE(sharedParameter->formula().root()->kind(), FormulaNodeKind::Binary);
    QCOMPARE(SimulationRunner(*sharedCompiled.plan).run().series("output"), QVector<double> {9.0});

    Document conditional;
    MacroDefinitionData choice {"Choice", {{"x", {}}, {"condition", {}}},
        "IF condition THEN x ELSE 0"};
    QVERIFY(conditional.defineMacro(choice));
    const EntityId conditionalOutput = conditional.createVariable(ElementKind::Variable);
    conditional.rename(conditionalOutput, "output");
    conditional.setEquation(conditionalOutput, "Choice(1 / 0, 0)");
    conditional.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationCompileResult conditionalCompiled = compileSimulation(conditional);
    QVERIFY(!conditionalCompiled.plan);
    QVERIFY(std::any_of(conditionalCompiled.issues.begin(), conditionalCompiled.issues.end(), [](const ModelIssue &issue) {
        return issue.code == "unsupported-conditional-dependencies";
    }));
}

void TestMacroExpansion::defaultArgumentsUsePreviousParameterScope()
{
    Document document;
    const EntityId global = document.createVariable(ElementKind::Variable);
    document.rename(global, "Helper");
    document.setEquation(global, "100");

    MacroDefinitionData macro;
    macro.displayName = "DefaultScope";
    macro.parameters = {{"x", {}}, {"y", "x + 1"}, {"z", "Helper"}};
    macro.equations = {{"DefaultScope", "x + y + z"}, {"Helper", "1"}};
    QVERIFY(document.defineMacro(macro));
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");
    document.setEquation(output, "DefaultScope(2)");

    const MacroExpansionResult expanded = expandSimulationModel(document);
    QVERIFY(expanded.issues.isEmpty());
    QVERIFY(expanded.model);
    const EvaluationResult evaluated = qds::test::evaluateExpanded(*expanded.model, output);
    QVERIFY2(evaluated.value.has_value(), qPrintable(evaluated.error));
    const auto *value = std::get_if<double>(&*evaluated.value);
    QVERIFY(value);
    QCOMPARE(*value, 105.0);
}

void TestMacroExpansion::constantMetadataUsesOnlySourceLiterals()
{
    Document document;
    MacroDefinitionData macro;
    macro.displayName = "Constants";
    macro.parameters = {{"x", {}}};
    macro.equations = {{"Constants", "x"}, {"extra", "2"}};
    macro.outputs = {{"extra"}};
    QVERIFY(document.defineMacro(macro));
    const EntityId literal = document.createVariable(ElementKind::Variable);
    document.rename(literal, "literal");
    document.setEquation(literal, "1");
    const EntityId expression = document.createVariable(ElementKind::Variable);
    document.rename(expression, "expression");
    document.setEquation(expression, "1 + 2");
    const EntityId reference = document.createVariable(ElementKind::Variable);
    document.rename(reference, "reference");
    document.setEquation(reference, "literal");
    const EntityId main = document.createVariable(ElementKind::Variable);
    document.rename(main, "main");
    document.setEquation(main, "Constants(1:macro_output)");
    const EntityId macroOutput = document.createVariable(ElementKind::Variable);
    document.rename(macroOutput, "macro_output");
    document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});

    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY2(compiled.plan, compiled.issues.isEmpty() ? "Compilation failed"
        : qPrintable(compiled.issues.front().message));
    QVERIFY(compiled.plan->isConstantLiteralVariable(literal));
    for (const EntityId id : {expression, reference, main, macroOutput})
        QVERIFY(!compiled.plan->isConstantLiteralVariable(id));
    for (const ExpandedVariable &variable : compiled.plan->model().variables()) {
        if (!document.find(variable.id()))
            QVERIFY(!compiled.plan->isConstantLiteralVariable(variable.id()));
    }

    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    for (const RunVariableInfo &variable : run.variables()) {
        const bool expected = variable.nameKey() == QStringLiteral("literal");
        QCOMPARE(variable.isConstant(), expected);
    }
}

void TestMacroExpansion::outputErrorsBelongToProducer()
{
    Document document;
    MacroDefinitionData macro;
    macro.displayName = "BrokenOutput";
    macro.parameters = {{"x", {}}};
    macro.equations = {{"BrokenOutput", "x"}, {"extra", "1 +"}};
    macro.outputs = {{"extra"}};
    QVERIFY(document.defineMacro(macro));
    const EntityId main = document.createVariable(ElementKind::Variable);
    document.rename(main, "main");
    document.setEquation(main, "BrokenOutput(0:output)");
    const EntityId output = document.createVariable(ElementKind::Variable);
    document.rename(output, "output");

    const MacroExpansionResult expanded = expandSimulationModel(document);
    QVERIFY(expanded.model);
    const ExpandedVariable *target = expanded.model->find(output);
    QVERIFY(target && target->formula().root());
    QCOMPARE(target->formula().root()->kind(), FormulaNodeKind::Reference);
    const auto *reference = static_cast<const ReferenceNode *>(target->formula().root());
    const ExpandedVariable *producer = expanded.model->findByName(reference->nameKey());
    QVERIFY(producer);
    QVERIFY(!producer->formula().issues().isEmpty());
    QVERIFY(target->formula().source().isEmpty());
    QVERIFY(target->formula().issues().isEmpty());
}

void TestMacroExpansion::recursionRejected()
{
    Document direct;
    MacroDefinitionData fact;
    fact.displayName = "Fact";
    fact.parameters = {{"x", {}}};
    fact.equations = {{"Fact", "IF x <= 1 THEN 1 ELSE x * Fact(x - 1)"}};
    QVERIFY(direct.defineMacro(fact));
    const EntityId result = direct.createVariable(ElementKind::Variable);
    direct.rename(result, "result");
    direct.setEquation(result, "Fact(3)");
    const MacroExpansionResult directExpanded = expandSimulationModel(direct);
    QVERIFY(!directExpanded.model);
    QVERIFY(!directExpanded.issues.isEmpty());
    QCOMPARE(directExpanded.issues.front().code, QStringLiteral("recursive-macro"));

    Document indirect;
    MacroDefinitionData a;
    a.displayName = "A";
    a.parameters = {{"x", {}}};
    a.equations = {{"A", "IF x <= 0 THEN 0 ELSE x + B(x - 1)"}};
    MacroDefinitionData b;
    b.displayName = "B";
    b.parameters = {{"x", {}}};
    b.equations = {{"B", "IF x <= 0 THEN 0 ELSE x + A(x - 1)"}};
    QVERIFY(indirect.defineMacro(a));
    QVERIFY(indirect.defineMacro(b));
    const EntityId indirectResult = indirect.createVariable(ElementKind::Variable);
    indirect.rename(indirectResult, "result");
    indirect.setEquation(indirectResult, "A(3)");
    const MacroExpansionResult indirectExpanded = expandSimulationModel(indirect);
    QVERIFY(!indirectExpanded.model);
    QVERIFY(!indirectExpanded.issues.isEmpty());
    QCOMPARE(indirectExpanded.issues.front().code, QStringLiteral("recursive-macro"));
}

} // namespace

QObject *createTestMacroExpansion()
{
    return new TestMacroExpansion;
}
#include "TestMacroExpansion.moc"
