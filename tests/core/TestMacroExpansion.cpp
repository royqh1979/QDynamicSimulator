#include <core/MacroExpansion.h>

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

QTEST_APPLESS_MAIN(TestMacroExpansion)
#include "TestMacroExpansion.moc"
