#include <core/simulation/Simulation.h>
#include <io/MdlFile.h>

#include "../profile/FindZeroProfile.h"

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
    if (document.findByName("final_time") == nullptr)
        document.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    return compileSimulation(document);
}

SimulationRun runDocument(Document &document)
{
    const SimulationCompileResult compiled = compile(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
        qFatal("Unexpected FIND ZERO compilation failure");
    }
    return SimulationRunner(*compiled.plan).run();
}

bool hasIssue(const SimulationCompileResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

bool hasRunIssue(const SimulationRun &run, const QString &code)
{
    return std::any_of(run.issues().begin(), run.issues().end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

Document marketDocument(int method = 0)
{
    Document document;
    document.defineDimension("N", 3);
    const EntityId ones = addVariable(document, "ones", "1");
    document.setDimensions(ones, {"N"});
    const QString xi_values = method == 0 ? "ones" : "0 * ones";
    const EntityId price = addVariable(document, "price",
        QStringLiteral("FIND_ZERO(ones,excess,ones,%1,3,0,1e-9,100,%2)").arg(xi_values).arg(method));
    document.setDimensions(price, {"N"});
    const EntityId excess = addVariable(document, "excess", "demand-supply");
    document.setDimensions(excess, {"N"});
    const EntityId demand = addVariable(document, "demand", "100-price");
    document.setDimensions(demand, {"N"});
    const EntityId supply = addVariable(document, "supply", "price");
    document.setDimensions(supply, {"N"});
    return document;
}

class TestFindZero : public QObject
{
    Q_OBJECT

private slots:
    void scalarRoots();
    void vectorAndBatchRoots();
    void subsetsAndSkips();
    void methodsAndIntegration();
    void failuresAndCancellation();
    void scalingAndIndependentGroups();
    void macroExpansion();
    void invalidArguments();
    void diagnostics();
    void mdlImport();
};

void TestFindZero::scalarRoots()
{
    Document linear;
    addVariable(linear, "x", "FIND_ZERO(1,z,1,0,1,0,1e-9,100,0)");
    addVariable(linear, "z", "x-target");
    addVariable(linear, "target", "3");
    const SimulationRun linearRun = runDocument(linear);
    QCOMPARE(linearRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(linearRun.series("x").front() - 3.0) < 1e-8);

    Document nonlinear;
    addVariable(nonlinear, "x", "FIND_ZERO(1,z,1,1,1,0,1e-9,100,0)");
    addVariable(nonlinear, "z", "x*x-4");
    const SimulationRun nonlinearRun = runDocument(nonlinear);
    QCOMPARE(nonlinearRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(nonlinearRun.series("x").front() - 2.0) < 1e-7);

    Document squared;
    addVariable(squared, "x", "FIND_ZERO(1,z,1,0,1,0,1e-6,1000,0)");
    addVariable(squared, "z", "(x-target)^2");
    addVariable(squared, "target", "2");
    const SimulationRun squaredRun = runDocument(squared);
    QCOMPARE(squaredRun.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(squaredRun.series("x").front() - 2.0) < 1e-3);
}

void TestFindZero::vectorAndBatchRoots()
{
    for (int method : {0, 1}) {
        Document document = marketDocument(method);
        const SimulationRun run = runDocument(document);
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        const QVector<double> prices = run.arraySeries("price").front().values();
        QCOMPARE(prices.size(), 3);
        for (const double price : prices)
            QVERIFY(std::abs(price - 50.0) < 1e-7);
    }

    Document batch;
    batch.defineDimension("B", 2);
    batch.defineDimension("N", 2);
    const EntityId ones = addVariable(batch, "ones", "1");
    batch.setDimensions(ones, {"B", "N"});
    const EntityId target = addVariable(batch, "target", "10,20,30,40");
    batch.setDimensions(target, {"B", "N"});
    const EntityId x = addVariable(batch, "x", "FIND_ZERO(ones,z,ones,ones,2,0,1e-9,100,0)");
    batch.setDimensions(x, {"B", "N"});
    const EntityId z = addVariable(batch, "z", "x-target");
    batch.setDimensions(z, {"B", "N"});
    const SimulationRun run = runDocument(batch);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<double> values = run.arraySeries("x").front().values();
    for (int index = 0; index < values.size(); ++index)
        QVERIFY(std::abs(values[index] - (10.0 * (index + 1))) < 1e-7);
}

void TestFindZero::subsetsAndSkips()
{
    Document document;
    document.defineDimension("N", 3);
    const EntityId ones = addVariable(document, "ones", "1");
    document.setDimensions(ones, {"N"});
    const EntityId target = addVariable(document, "target", "10,20,30");
    document.setDimensions(target, {"N"});
    const EntityId xi_values = addVariable(document, "xi_values", "1,5,9");
    document.setDimensions(xi_values, {"N"});
    const EntityId x = addVariable(document, "x", "FIND_ZERO(ones,z,ones,xi_values,2,1,1e-9,100,0)");
    document.setDimensions(x, {"N"});
    const EntityId z = addVariable(document, "z", "x-target");
    document.setDimensions(z, {"N"});
    SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QVector<double> values = run.arraySeries("x").front().values();
    QVERIFY(std::abs(values[0] - 1.0) < 1e-12);
    QVERIFY(std::abs(values[1] - 20.0) < 1e-7);
    QVERIFY(std::abs(values[2] - 9.0) < 1e-12);

    document.setEquation(x, "FIND_ZERO(ones,z,ones,xi_values,2,-1,1e-9,100,0)");
    run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    values = run.arraySeries("x").front().values();
    QVERIFY(std::abs(values[0] - 10.0) < 1e-7);
    QVERIFY(std::abs(values[1] - 5.0) < 1e-12);
    QVERIFY(std::abs(values[2] - 9.0) < 1e-12);
}

void TestFindZero::methodsAndIntegration()
{
    for (const IntegrationMethod integration : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        for (int method : {0, 1}) {
            Document document;
            addVariable(document, "x", QStringLiteral("FIND_ZERO(1,z,1,0,1,0,1e-9,100,%1)").arg(method));
            addVariable(document, "z", "x-target");
            addVariable(document, "target", "TIME+1");
            document.setSimulationSettings({0.0, 3.0, 1.0, 1.0, integration});
            qds_find_zero_profile::reset();
            const SimulationCompileResult compiled = compileSimulation(document);
            QVERIFY(compiled.plan);
            const SimulationRun first = SimulationRunner(*compiled.plan).run();
            const SimulationRun second = SimulationRunner(*compiled.plan).run();
            QCOMPARE(first.status(), SimulationRunStatus::Completed);
            QCOMPARE(second.status(), SimulationRunStatus::Completed);
            QCOMPARE(first.series("x"), second.series("x"));
            const QVector<double> values = first.series("x");
            for (int index = 0; index < values.size(); ++index)
                QVERIFY(std::abs(values[index] - (index + 1.0)) < 1e-7);
            if (integration == IntegrationMethod::RungeKutta4 && method == 0)
                QCOMPARE(qds_find_zero_profile::previousTimeRestores, quint64 {18});
            else
                QCOMPARE(qds_find_zero_profile::previousTimeRestores, quint64 {0});
        }
    }
}

void TestFindZero::failuresAndCancellation()
{
    Document noRoot;
    addVariable(noRoot, "x", "FIND_ZERO(1,z,1,1,1,0,1e-9,30,0)");
    addVariable(noRoot, "z", "x*x+1");
    const SimulationRun noRootRun = runDocument(noRoot);
    QCOMPARE(noRootRun.status(), SimulationRunStatus::Failed);
    QVERIFY(hasRunIssue(noRootRun, "find-zero-not-converged")
        || hasRunIssue(noRootRun, "find-zero-singular-jacobian"));

    Document singular;
    singular.defineDimension("N", 2);
    const EntityId singularOnes = addVariable(singular, "ones", "1");
    singular.setDimensions(singularOnes, {"N"});
    const EntityId singularX = addVariable(singular, "x", "FIND_ZERO(ones,z,ones,0*ones,2,0,1e-9,30,0)");
    singular.setDimensions(singularX, {"N"});
    const EntityId mask = addVariable(singular, "mask", "1,0");
    singular.setDimensions(mask, {"N"});
    const EntityId offset = addVariable(singular, "offset", "0,1");
    singular.setDimensions(offset, {"N"});
    const EntityId singularZ = addVariable(singular, "z", "x*mask+offset");
    singular.setDimensions(singularZ, {"N"});
    const SimulationRun singularRun = runDocument(singular);
    QCOMPARE(singularRun.status(), SimulationRunStatus::Failed);
    QVERIFY(hasRunIssue(singularRun, "find-zero-singular-jacobian"));

    Document invalid;
    addVariable(invalid, "x", "FIND_ZERO(1,z,1,0,1,0,0,30,0)");
    addVariable(invalid, "z", "x-1");
    QCOMPARE(runDocument(invalid).status(), SimulationRunStatus::Failed);

    Document cancelled;
    addVariable(cancelled, "x", "FIND_ZERO(1,z,1,1,1,0,1e-9,100,0)");
    addVariable(cancelled, "z", "x*x-4");
    const SimulationCompileResult compiled = compile(cancelled);
    QVERIFY(compiled.plan);
    const SimulationRun cancelledRun = SimulationRunner(*compiled.plan).run([] { return true; });
    QCOMPARE(cancelledRun.status(), SimulationRunStatus::Cancelled);
}

void TestFindZero::scalingAndIndependentGroups()
{
    Document document;
    addVariable(document, "x1", "FIND_ZERO(2,z1,4,1,1,0,1e-9,100,0)");
    addVariable(document, "z1", "x1*x1-4");
    addVariable(document, "x2", "FIND_ZERO(1,z2,1,0,1,0,1e-9,100,0)");
    addVariable(document, "z2", "x2-7");
    const SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(run.series("x1").front() - 2.0) < 1e-7);
    QVERIFY(std::abs(run.series("x2").front() - 7.0) < 1e-8);

    Document shortStep;
    addVariable(shortStep, "x", "FIND_ZERO(1,z,1,0,1,0,1e-9,100,0)");
    addVariable(shortStep, "z", "x-target");
    addVariable(shortStep, "target", "TIME+1");
    shortStep.setSimulationSettings({0.0, 2.5, 1.0, 1.0});
    const SimulationCompileResult shortCompiled = compileSimulation(shortStep);
    QVERIFY(shortCompiled.plan);
    const SimulationRun shortRun = SimulationRunner(*shortCompiled.plan).run();
    QCOMPARE(shortRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(shortRun.series("x").size(), 4);
    QVERIFY(std::abs(shortRun.series("x").back() - 3.5) < 1e-8);
}

void TestFindZero::macroExpansion()
{
    Document document;
    MacroDefinitionData macro;
    macro.displayName = "Solve";
    macro.parameters = {{"input", {}}};
    macro.equations = {
        {"Solve", "FIND_ZERO(1,residual,1,0,1,0,1e-9,100,0)"},
        {"residual", "Solve-input"}
    };
    QVERIFY(document.defineMacro(macro));
    addVariable(document, "result", "Solve(3)");
    const SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(run.series("result").front() - 3.0) < 1e-8);
}

void TestFindZero::invalidArguments()
{
    for (const QString &controls : {QStringLiteral("0,0,0.1,10,0"), QStringLiteral("1,1,0.1,10,0"),
             QStringLiteral("1,0,0,10,0"), QStringLiteral("1,0,0.1,0,0")}) {
        Document document;
        addVariable(document, "x", QStringLiteral("FIND_ZERO(1,z,1,0,%1)").arg(controls));
        addVariable(document, "z", "x-1");
        const SimulationRun run = runDocument(document);
        QCOMPARE(run.status(), SimulationRunStatus::Failed);
        QVERIFY(hasRunIssue(run, "invalid-find-zero-arguments"));
    }

    Document layout;
    layout.defineDimension("N", 2);
    const EntityId ones = addVariable(layout, "ones", "1");
    layout.setDimensions(ones, {"N"});
    const EntityId x = addVariable(layout, "x", "FIND_ZERO(1,z,ones,ones,2,0,0.1,10,0)");
    layout.setDimensions(x, {"N"});
    const EntityId z = addVariable(layout, "z", "x-1");
    layout.setDimensions(z, {"N"});
    const SimulationRun layoutRun = runDocument(layout);
    QCOMPARE(layoutRun.status(), SimulationRunStatus::Failed);
    QVERIFY(hasRunIssue(layoutRun, "invalid-find-zero-arguments"));

    Document missing;
    addVariable(missing, "x", "FIND_ZERO(1,z,1,:NA:,1,0,0.1,10,0)");
    addVariable(missing, "z", "x-1");
    const SimulationRun missingRun = runDocument(missing);
    QCOMPARE(missingRun.status(), SimulationRunStatus::Failed);
    QVERIFY(hasRunIssue(missingRun, "invalid-find-zero-arguments"));
}

void TestFindZero::diagnostics()
{
    Document nonRoot;
    addVariable(nonRoot, "x", "FIND_ZERO(1,z,1,0,1,0,0.1,10,0)+1");
    addVariable(nonRoot, "z", "x-1");
    QVERIFY(hasIssue(compile(nonRoot), "invalid-find-zero-placement"));

    Document expression;
    addVariable(expression, "x", "FIND_ZERO(1,x-1,1,0,1,0,0.1,10,0)");
    QVERIFY(hasIssue(compile(expression), "invalid-find-zero-residual"));

    Document random;
    addVariable(random, "x", "FIND_ZERO(1,z,1,0,1,0,0.1,10,0)");
    addVariable(random, "z", "x+RANDOM(0,1)");
    QVERIFY(hasIssue(compile(random), "unsafe-find-zero-content"));

    Document nested;
    addVariable(nested, "x", "FIND_ZERO(1,z,1,0,1,0,0.1,10,0)");
    addVariable(nested, "z", "SIMULTANEOUS(x-1,0)");
    QVERIFY(hasIssue(compile(nested), "unsafe-find-zero-content")
        || hasIssue(compile(nested), "nested-find-zero"));

    Document multiple;
    addVariable(multiple, "x", "FIND_ZERO(1,z,1,0,1,0,0.1,10,0)");
    addVariable(multiple, "y", "FIND_ZERO(1,z,1,0,1,0,0.1,10,0)");
    addVariable(multiple, "z", "x+y-1");
    QVERIFY(hasIssue(compile(multiple), "nested-find-zero"));

    Document stock;
    const EntityId stockId = stock.createVariable(ElementKind::Stock);
    stock.rename(stockId, "stock");
    stock.setInitialEquation(stockId, "FIND_ZERO(1,z,1,0,1,0,0.1,10,0)");
    addVariable(stock, "z", "stock-1");
    QVERIFY(hasIssue(compile(stock), "invalid-find-zero-placement"));

    Document elements;
    elements.defineDimension("N", 2);
    const EntityId elementOnes = addVariable(elements, "ones", "1");
    elements.setDimensions(elementOnes, {"N"});
    const EntityId elementX = elements.createVariable(ElementKind::Variable);
    elements.rename(elementX, "x");
    elements.setDimensions(elementX, {"N"});
    elements.setElementEquation(elementX, {0}, "FIND_ZERO(ones,z,ones,ones,2,0,0.1,10,0)");
    elements.setElementEquation(elementX, {1}, "0");
    const EntityId elementZ = addVariable(elements, "z", "x-1");
    elements.setDimensions(elementZ, {"N"});
    QVERIFY(hasIssue(compile(elements), "invalid-find-zero-placement"));

    Document internalScale;
    addVariable(internalScale, "x", "FIND_ZERO(z,z,1,0,1,0,0.1,10,0)");
    addVariable(internalScale, "z", "x-1");
    QVERIFY(hasIssue(compile(internalScale), "unsafe-find-zero-content"));
}

void TestFindZero::mdlImport()
{
    Document document;
    QString error;
    QVector<ModelIssue> warnings;
    QVERIFY2(MdlFile::importText(QStringLiteral(
        "one = 1 ~~|\n"
        "target = 3 ~~|\n"
        "x = FIND ZERO(one,z,one,0,1,0,0.000001,100,0) ~~|\n"
        "z = x-target ~~|\n"
        "FINAL TIME = 0 ~~|\nINITIAL TIME = 0 ~~|\nTIME STEP = 1 ~~|\nSAVEPER = 1 ~~|\n"),
        document, &error, &warnings), qPrintable(error));
    const SimulationRun run = runDocument(document);
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QVERIFY(std::abs(run.series("x").front() - 3.0) < 1e-6);
}

} // namespace

QObject *createTestFindZero()
{
    return new TestFindZero;
}
#include "TestFindZero.moc"
