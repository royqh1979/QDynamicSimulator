#include <core/Document.h>
#include <core/MissingValue.h>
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

EntityId addStock(Document &document, const QString &name, const QString &initial, const QVector<QString> &dimensions = {})
{
    const EntityId id = document.createVariable(ElementKind::Stock);
    document.rename(id, name);
    document.setDimensions(id, dimensions);
    document.setInitialEquation(id, initial);
    return id;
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

bool hasIssue(const SimulationCompileResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

} // namespace

class TestArrayShift : public QObject
{
    Q_OBJECT

private slots:
    void stockShiftHistoryAndPersistence();
    void accumulateConditionAndRanges();
    void multidimensionalAndReorderedOutput();
    void integratedTargetAndNestedMacros();
    void dependencyMetadata();
    void naBoundaries();
    void diagnostics();
};

void TestArrayShift::stockShiftHistoryAndPersistence()
{
    Document document;
    QVERIFY(document.defineDimension("A", 4));
    addStock(document, "population", "1, 2, 3, 4", {"A"});
    add(document, "removed", "SHIFT_IF_TRUE(population, 1, 4, 0, 9)");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("removed"), (QVector<double> {0.0, 4.0, 3.0}));
    const QVector<ArrayValue> population = run.arraySeries("population");
    QCOMPARE(population.at(0).values(), (QVector<double> {1.0, 2.0, 3.0, 4.0}));
    QCOMPARE(population.at(1).values(), (QVector<double> {9.0, 1.0, 2.0, 3.0}));
    QCOMPARE(population.at(2).values(), (QVector<double> {9.0, 9.0, 1.0, 2.0}));

    QVector<ArrayValue> independent = population;
    independent[0].values()[0] = 99.0;
    QCOMPARE(run.arraySeries("population").at(0).values().first(), 1.0);
    const SimulationRun second = runModel(document);
    QCOMPARE(second.series("removed"), run.series("removed"));
    QCOMPARE(second.arraySeries("population").at(1).values(), population.at(1).values());

    QString error;
    const QByteArray xml = qds::io::DocumentFile::toXml(document, {}, &error);
    QVERIFY(!xml.isEmpty());
    Document loaded;
    qds::io::Workspace workspace;
    QVERIFY(qds::io::DocumentFile::fromXml(xml, loaded, workspace, &error));
    const SimulationRun restored = runModel(loaded);
    QCOMPARE(restored.series("removed"), run.series("removed"));
    QCOMPARE(restored.arraySeries("population").at(2).values(), population.at(2).values());
}

void TestArrayShift::accumulateConditionAndRanges()
{
    Document accumulate;
    QVERIFY(accumulate.defineDimension("A", 4));
    addStock(accumulate, "population", "1, 2, 3, 4", {"A"});
    add(accumulate, "removed", "SHIFT_IF_TRUE(population, 1, 4, 1, 9)");
    accumulate.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun accumulated = runModel(accumulate);
    QCOMPARE(accumulated.series("removed"), (QVector<double> {0.0, 0.0, 0.0}));
    QCOMPARE(accumulated.arraySeries("population").at(1).values(), (QVector<double> {9.0, 1.0, 2.0, 7.0}));
    QCOMPARE(accumulated.arraySeries("population").at(2).values(), (QVector<double> {9.0, 9.0, 1.0, 9.0}));

    Document range;
    QVERIFY(range.defineDimension("A", 4));
    addStock(range, "population", "1, 2, 3, 4", {"A"});
    add(range, "removed", "SHIFT_IF_TRUE(population[2], 1, 3, 0, 9)");
    range.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun ranged = runModel(range);
    QCOMPARE(ranged.series("removed"), (QVector<double> {0.0, 4.0}));
    QCOMPARE(ranged.arraySeries("population").at(1).values(), (QVector<double> {1.0, 9.0, 2.0, 3.0}));

    Document single;
    QVERIFY(single.defineDimension("A", 2));
    addStock(single, "population", "1, 2", {"A"});
    add(single, "removed", "SHIFT_IF_TRUE(population, 1, 1, 0, 9)");
    single.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun singleShift = runModel(single);
    QCOMPARE(singleShift.series("removed"), (QVector<double> {0.0, 1.0, 9.0}));
    QCOMPARE(singleShift.arraySeries("population").at(2).values(), (QVector<double> {9.0, 2.0}));

    Document disabled;
    QVERIFY(disabled.defineDimension("A", 2));
    addStock(disabled, "population", "1, 2", {"A"});
    add(disabled, "removed", "SHIFT_IF_TRUE(population, 0, 0, 0, 9)");
    disabled.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun unchanged = runModel(disabled);
    QCOMPARE(unchanged.status(), SimulationRunStatus::Completed);
    QCOMPARE(unchanged.series("removed"), (QVector<double> {0.0, 0.0}));
    QCOMPARE(unchanged.arraySeries("population").at(1).values(), (QVector<double> {1.0, 2.0}));
}

void TestArrayShift::multidimensionalAndReorderedOutput()
{
    Document document;
    QVERIFY(document.defineDimension("C", 2));
    QVERIFY(document.defineDimension("A", 3));
    addStock(document, "population", "1, 2, 3, 4, 5, 6", {"C", "A"});
    const EntityId removed = add(document, "removed", "SHIFT_IF_TRUE(population[C, 1], 1, 3, 0, 0)");
    document.setDimensions(removed, {"C"});
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun run = runModel(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.arraySeries("removed").at(1).values(), (QVector<double> {3.0, 6.0}));
    QCOMPARE(run.arraySeries("removed").at(2).values(), (QVector<double> {2.0, 5.0}));
    QCOMPARE(run.arraySeries("population").at(1).values(), (QVector<double> {0.0, 1.0, 2.0, 0.0, 4.0, 5.0}));

    Document reordered;
    QVERIFY(reordered.defineDimension("C", 2));
    QVERIFY(reordered.defineDimension("D", 2));
    QVERIFY(reordered.defineDimension("A", 2));
    addStock(reordered, "population", "1, 2, 3, 4, 5, 6, 7, 8", {"C", "D", "A"});
    const EntityId output = add(reordered, "removed", "SHIFT_IF_TRUE(population, 1, 2, 0, 0)");
    reordered.setDimensions(output, {"D", "C"});
    reordered.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun reorderedRun = runModel(reordered);
    QCOMPARE(reorderedRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(reorderedRun.arraySeries("removed").at(1).values(), (QVector<double> {2.0, 6.0, 4.0, 8.0}));
    QCOMPARE(reorderedRun.arraySeries("population").at(1).values(),
        (QVector<double> {0.0, 1.0, 0.0, 3.0, 0.0, 5.0, 0.0, 7.0}));
}

void TestArrayShift::integratedTargetAndNestedMacros()
{
    Document integrated;
    QVERIFY(integrated.defineDimension("A", 3));
    const EntityId initial = add(integrated, "initial_values", "1, 2, 3");
    integrated.setDimensions(initial, {"A"});
    const EntityId level = add(integrated, "level", "INTEG(0, initial_values)");
    integrated.setDimensions(level, {"A"});
    add(integrated, "removed", "SHIFT_IF_TRUE(level, 1, 3, 0, 0)");
    integrated.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationRun integratedRun = runModel(integrated);
    QCOMPARE(integratedRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(integratedRun.series("removed"), (QVector<double> {0.0, 3.0, 2.0}));
    QCOMPARE(integratedRun.arraySeries("level").at(1).values(), (QVector<double> {0.0, 1.0, 2.0}));
    QCOMPARE(integratedRun.arraySeries("level").at(2).values(), (QVector<double> {0.0, 0.0, 1.0}));

    Document macro;
    QVERIFY(macro.defineDimension("A", 3));
    addStock(macro, "first_stock", "1, 2, 3", {"A"});
    addStock(macro, "second_stock", "4, 5, 6", {"A"});
    MacroDefinitionData inner;
    inner.displayName = "InnerShift";
    inner.parameters = {{"level", {}}};
    inner.equations = {{inner.displayName, "SHIFT_IF_TRUE(level, 1, 3, 0, 0)"}};
    QVERIFY(macro.defineMacro(inner));
    MacroDefinitionData outer;
    outer.displayName = "OuterShift";
    outer.parameters = {{"level", {}}};
    outer.equations = {{outer.displayName, "InnerShift(level)"}};
    QVERIFY(macro.defineMacro(outer));
    add(macro, "first_removed", "OuterShift(first_stock)");
    add(macro, "second_removed", "OuterShift(second_stock)");
    macro.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun macroRun = runModel(macro);
    QCOMPARE(macroRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(macroRun.series("first_removed").back(), 3.0);
    QCOMPARE(macroRun.series("second_removed").back(), 6.0);
    QCOMPARE(macroRun.arraySeries("first_stock").at(1).values(), (QVector<double> {0.0, 1.0, 2.0}));
    QCOMPARE(macroRun.arraySeries("second_stock").at(1).values(), (QVector<double> {0.0, 4.0, 5.0}));
}

void TestArrayShift::dependencyMetadata()
{
    const FunctionSignature *signature = findFunctionSignature(QStringLiteral("shift_if_true"));
    QVERIFY(signature);
    QCOMPARE(signature->stateKind, FunctionStateKind::ArrayShift);
    QCOMPARE(signature->dependency.output, FunctionOutputDependency::StoredState);
    QVERIFY(!signature->dependency.requiresSplitScheduling);
    for (std::size_t position = 0; position < 5; ++position)
        QCOMPARE(signature->dependency.arguments[position].phase, FunctionArgumentPhase::Commit);
}

void TestArrayShift::naBoundaries()
{
    const QVector<QString> invalidParameters {
        QStringLiteral("SHIFT_IF_TRUE(population, :NA:, 3, 0, 0)"),
        QStringLiteral("SHIFT_IF_TRUE(population, 1, :NA:, 0, 0)"),
        QStringLiteral("SHIFT_IF_TRUE(population, 1, 3, :NA:, 0)"),
        QStringLiteral("SHIFT_IF_TRUE(population, 1, 3, 0, :NA:)")
    };
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        for (const QString &equation : invalidParameters) {
            Document invalid;
            QVERIFY(invalid.defineDimension("A", 3));
            addStock(invalid, "population", "1, 2, 3", {"A"});
            add(invalid, "removed", equation);
            invalid.setSimulationSettings({0.0, 1.0, 1.0, 1.0, method});
            const SimulationRun run = runModel(invalid);
            QCOMPARE(run.status(), SimulationRunStatus::Failed);
            QCOMPARE(run.times(), (QVector<double> {0.0}));
            QCOMPARE(run.series("removed"), (QVector<double> {0.0}));
            QCOMPARE(run.arraySeries("population").at(0).values(), (QVector<double> {1.0, 2.0, 3.0}));
            QVERIFY(!run.issues().isEmpty());
            QVERIFY(run.issues().back().message.contains(QStringLiteral("Invalid SHIFT IF TRUE runtime parameters")));
        }

        Document array;
        QVERIFY(array.defineDimension("G", 2));
        QVERIFY(array.defineDimension("A", 3));
        addStock(array, "population", "1", {"G", "A"});
        const EntityId condition = add(array, "condition", "1, :NA:");
        array.setDimensions(condition, {"G"});
        const EntityId removed = add(array, "removed", "SHIFT_IF_TRUE(population, condition, 3, 0, 0)");
        array.setDimensions(removed, {"G"});
        array.setSimulationSettings({0.0, 1.0, 1.0, 1.0, method});
        const SimulationRun arrayRun = runModel(array);
        QCOMPARE(arrayRun.status(), SimulationRunStatus::Failed);
        QCOMPARE(arrayRun.times(), (QVector<double> {0.0}));
        QCOMPARE(arrayRun.arraySeries("removed").at(0).values(), (QVector<double> {0.0, 0.0}));
        QCOMPARE(arrayRun.arraySeries("population").size(), 1);
    }

    Document target;
    QVERIFY(target.defineDimension("A", 4));
    addStock(target, "population", "1, 2, :NA:, 4", {"A"});
    add(target, "removed", "SHIFT_IF_TRUE(population, 1, 4, 0, 9)");
    target.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun targetRun = runModel(target);
    QCOMPARE(targetRun.status(), SimulationRunStatus::Failed);
    QCOMPARE(targetRun.times(), (QVector<double> {0.0}));
    const QVector<double> targetInitial = targetRun.arraySeries("population").at(0).values();
    QCOMPARE(targetInitial.size(), 4);
    QCOMPARE(targetInitial[0], 1.0);
    QCOMPARE(targetInitial[1], 2.0);
    QVERIFY(isMissingValue(targetInitial[2]));
    QCOMPARE(targetInitial[3], 4.0);
    QVERIFY(!targetRun.issues().isEmpty());
    QVERIFY(targetRun.issues().back().message.contains(QStringLiteral("SHIFT IF TRUE target contains NA")));

    Document unselected;
    QVERIFY(unselected.defineDimension("A", 4));
    addStock(unselected, "population", "1, 2, :NA:, 4", {"A"});
    add(unselected, "removed", "SHIFT_IF_TRUE(population[1], 1, 2, 0, 9)");
    unselected.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun unselectedRun = runModel(unselected);
    QCOMPARE(unselectedRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(unselectedRun.series("removed"), (QVector<double> {0.0, 2.0}));
    const QVector<double> unselectedValues = unselectedRun.arraySeries("population").at(1).values();
    QCOMPARE(unselectedValues.size(), 4);
    QCOMPARE(unselectedValues[0], 9.0);
    QCOMPARE(unselectedValues[1], 1.0);
    QVERIFY(isMissingValue(unselectedValues[2]));
    QCOMPARE(unselectedValues[3], 4.0);

    Document subscript;
    QVERIFY(subscript.defineDimension("A", 3));
    addStock(subscript, "population", "1, 2, 3", {"A"});
    add(subscript, "position", ":NA:");
    add(subscript, "removed", "SHIFT_IF_TRUE(population[position], 1, 3, 0, 0)");
    subscript.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const SimulationRun subscriptRun = runModel(subscript);
    QCOMPARE(subscriptRun.status(), SimulationRunStatus::Failed);
    QCOMPARE(subscriptRun.times(), (QVector<double> {0.0}));
    QCOMPARE(subscriptRun.arraySeries("population").at(0).values(), (QVector<double> {1.0, 2.0, 3.0}));
}

void TestArrayShift::diagnostics()
{
    Document scalar;
    addStock(scalar, "population", "1");
    add(scalar, "removed", "SHIFT_IF_TRUE(population, 1, 1, 0, 0)");
    QVERIFY(hasIssue(compileSimulation(scalar), "invalid-array-shift-target"));

    Document auxiliary;
    QVERIFY(auxiliary.defineDimension("A", 3));
    const EntityId values = add(auxiliary, "values", "1, 2, 3");
    auxiliary.setDimensions(values, {"A"});
    add(auxiliary, "removed", "SHIFT_IF_TRUE(values, 1, 3, 0, 0)");
    QVERIFY(hasIssue(compileSimulation(auxiliary), "invalid-array-shift-target"));

    Document nested;
    QVERIFY(nested.defineDimension("A", 3));
    addStock(nested, "population", "1, 2, 3", {"A"});
    add(nested, "removed", "SHIFT_IF_TRUE(population, 1, 3, 0, 0) + 1");
    QVERIFY(hasIssue(compileSimulation(nested), "invalid-array-shift-placement"));

    Document duplicate;
    QVERIFY(duplicate.defineDimension("A", 3));
    addStock(duplicate, "population", "1, 2, 3", {"A"});
    add(duplicate, "first", "SHIFT_IF_TRUE(population, 1, 3, 0, 0)");
    add(duplicate, "second", "SHIFT_IF_TRUE(population, 1, 3, 0, 0)");
    QVERIFY(hasIssue(compileSimulation(duplicate), "duplicate-array-shift-target"));

    for (const QString &equation : {
             QStringLiteral("SHIFT_IF_TRUE(population, 1, 0, 0, 0)"),
             QStringLiteral("SHIFT_IF_TRUE(population, 1, 1.5, 0, 0)"),
             QStringLiteral("SHIFT_IF_TRUE(population[2], 1, 3, 0, 0)")}) {
        Document invalid;
        QVERIFY(invalid.defineDimension("A", 3));
        addStock(invalid, "population", "1, 2, 3", {"A"});
        add(invalid, "removed", equation);
        invalid.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
        const SimulationRun run = runModel(invalid);
        QCOMPARE(run.status(), SimulationRunStatus::Failed);
    }
}

QObject *createTestArrayShift()
{
    return new TestArrayShift;
}

#include "TestArrayShift.moc"
