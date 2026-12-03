#include <io/DocumentFile.h>
#include <io/ExternalData.h>

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cmath>

using namespace qds::core;
using namespace qds::io;

namespace {

void writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
        qFatal("Cannot write external Data fixture");
}

EntityId addData(Document &document, const QString &name, const QString &equation)
{
    const EntityId id = document.createVariable(ElementKind::Data);
    document.rename(id, name);
    return document.setEquation(id, equation) ? id : 0;
}

EntityId addOutput(Document &document, const QString &name, const QString &source)
{
    const EntityId id = document.createVariable(ElementKind::Variable);
    document.rename(id, name);
    document.setEquation(id, source);
    return id;
}

Document queryDocument(const QString &equation)
{
    Document document;
    const EntityId input = addData(document, "input", equation);
    document.setDataInterpolationMode(input, DataInterpolationMode::Raw);
    addOutput(document, "output", "input");
    document.setSimulationSettings({0.0, 4.0, 1.0, 1.0});
    return document;
}

bool hasIssue(const SimulationCompileResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

class TestExternalData : public QObject
{
    Q_OBJECT

private slots:
    void horizontalVerticalAndUtf8();
    void directArraysAndMissingValues();
    void cacheAndPlanIsolation();
    void stringsAndPersistence();
    void cancellation();
    void diagnostics();
};

void TestExternalData::horizontalVerticalAndUtf8()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray horizontal = QByteArray::fromHex("efbbbf")
        + "Time,0,1,2,4\r\n\"Data, \"\"series\"\"\",1,\"2\",,4\r\n";
    writeFile(directory.filePath("horizontal.csv"), horizontal);
    writeFile(directory.filePath("vertical.tab"), "Time\tData\n0\t1\n1\t2\n2\t\n4\t4\n");

    Document horizontalDocument = queryDocument("GET_DIRECT_DATA('horizontal.csv', '', '1', 'B2')");
    const SimulationCompileResult horizontalCompiled = compileSimulationWithExternalData(horizontalDocument,
        {directory.path(), {}});
    if (!horizontalCompiled.plan) {
        for (const ModelIssue &issue : horizontalCompiled.issues)
            qWarning() << issue.code << issue.message;
    }
    QVERIFY(horizontalCompiled.plan);
    const SimulationRun horizontalRun = SimulationRunner(*horizontalCompiled.plan).run();
    QCOMPARE(horizontalRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(horizontalRun.series("output"), (QVector<double> {1.0, 2.0, missingValue(), missingValue(), 4.0}));

    Document verticalDocument = queryDocument("GET_DIRECT_DATA('vertical.tab', '', 'A', 'B2')");
    const SimulationCompileResult verticalCompiled = compileSimulationWithExternalData(verticalDocument,
        {directory.path(), {}});
    QVERIFY(verticalCompiled.plan);
    QCOMPARE(SimulationRunner(*verticalCompiled.plan).run().series("output"), horizontalRun.series("output"));
}

void TestExternalData::directArraysAndMissingValues()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writeFile(directory.filePath("horizontal.csv"),
        "Time,0,10\n"
        "round small,10,12\n"
        "round med,10,12\n"
        "round large,10,10\n"
        "square small,5,10\n"
        "square med,5,10\n"
        "square large,12,24\n");
    Document horizontal;
    QVERIFY(horizontal.defineDimension("round", 2));
    QVERIFY(horizontal.defineDimension("shape", 3));
    const EntityId horizontalInput = addData(horizontal, "input",
        "GET_DIRECT_DATA('horizontal.csv', '', '1', 'B2')");
    horizontal.setDimensions(horizontalInput, {"round", "shape"});
    horizontal.setSimulationSettings({0.0, 10.0, 10.0, 10.0});
    const SimulationCompileResult horizontalCompiled = compileSimulationWithExternalData(horizontal,
        {directory.path(), {}});
    QVERIFY(horizontalCompiled.plan);
    const SimulationRun horizontalRun = SimulationRunner(*horizontalCompiled.plan).run();
    QCOMPARE(horizontalRun.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> horizontalValues = horizontalRun.arraySeries("input");
    QCOMPARE(horizontalValues.size(), 2);
    QCOMPARE(horizontalValues[0].values(), (QVector<double> {10.0, 10.0, 10.0, 5.0, 5.0, 12.0}));
    QCOMPARE(horizontalValues[1].values(), (QVector<double> {12.0, 12.0, 10.0, 10.0, 10.0, 24.0}));

    writeFile(directory.filePath("vertical.csv"),
        "Time,first,second\n"
        "0,1,10\n"
        "1,,20\n"
        "2,3,\n"
        "4,5,40\n");
    Document vertical;
    QVERIFY(vertical.defineDimension("N", 2));
    const EntityId verticalInput = addData(vertical, "input",
        "GET_DIRECT_DATA('vertical.csv', '', 'A', 'B2')");
    vertical.setDimensions(verticalInput, {"N"});
    vertical.setSimulationSettings({0.0, 4.0, 1.0, 1.0});
    const SimulationCompileResult verticalCompiled = compileSimulationWithExternalData(vertical,
        {directory.path(), {}});
    QVERIFY(verticalCompiled.plan);
    const SimulationRun verticalRun = SimulationRunner(*verticalCompiled.plan).run();
    QCOMPARE(verticalRun.status(), SimulationRunStatus::Completed);
    const QVector<ArrayValue> verticalValues = verticalRun.arraySeries("input");
    QCOMPARE(verticalValues.size(), 5);
    QCOMPARE(verticalValues[0].values(), (QVector<double> {1.0, 10.0}));
    QCOMPARE(verticalValues[1].values(), (QVector<double> {missingValue(), 20.0}));
    QCOMPARE(verticalValues[2].values(), (QVector<double> {3.0, missingValue()}));
    QCOMPARE(verticalValues[3].values().size(), 2);
    QCOMPARE(verticalValues[3].values()[0], 4.0);
    QVERIFY(std::abs(verticalValues[3].values()[1] - 100.0 / 3.0) < 1e-12);
    QCOMPARE(verticalValues[4].values(), (QVector<double> {5.0, 40.0}));
}

void TestExternalData::cacheAndPlanIsolation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath("input.csv");
    writeFile(path, "Time,0,1\nData,3,5\n");
    Document document;
    addData(document, "first", "GET_DIRECT_DATA('input.csv', '', '1', 'B2')");
    addData(document, "second", "GET_DIRECT_DATA('input.csv', '', '1', 'B2')");
    addData(document, "explicit", "GET_DIRECT_DATA('input.csv', ',', '1', 'B2')");
    addData(document, "different", "GET_DIRECT_DATA('input.csv', ';', '1', 'B2')");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    const ExternalDataLoadResult loaded = loadExternalData(document, {directory.path(), {}});
    QVERIFY(loaded.issues.isEmpty());
    QCOMPARE(loaded.fileReads, 1);
    QCOMPARE(loaded.fileParses, 2);
    QCOMPARE(loaded.series.size(), 4);

    const SimulationCompileResult compiled = compileSimulationWithExternalData(document, {directory.path(), {}});
    QVERIFY(compiled.plan);
    const SimulationRun oldRun = SimulationRunner(*compiled.plan).run();
    QCOMPARE(oldRun.series("first"), (QVector<double> {3.0, 5.0}));
    writeFile(path, "Time,0,1\nData,30,50\n");
    QCOMPARE(SimulationRunner(*compiled.plan).run().series("first"), oldRun.series("first"));
    QCOMPARE(SimulationRunner(*compiled.plan).run().series("second"), oldRun.series("first"));

    const SimulationCompileResult reloaded = compileSimulationWithExternalData(document, {directory.path(), {}});
    QVERIFY(reloaded.plan);
    const SimulationRun newRun = SimulationRunner(*reloaded.plan).run();
    QCOMPARE(newRun.series("first"), (QVector<double> {30.0, 50.0}));
    QCOMPARE(oldRun.series("first"), (QVector<double> {3.0, 5.0}));
}

void TestExternalData::stringsAndPersistence()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writeFile(directory.filePath("quoted'name.csv"), "Time,0,1\nData,7,9\n");
    Document document = queryDocument("GET_DIRECT_DATA('quoted\\'name.csv', '', '1', 'B2')");
    const SimulationCompileResult compiled = compileSimulationWithExternalData(document, {directory.path(), {}});
    QVERIFY(compiled.plan);
    const QVector<double> actual = SimulationRunner(*compiled.plan).run().series("output");
    QCOMPARE(actual, (QVector<double> {7.0, 9.0, missingValue(), missingValue(), missingValue()}));

    const Formula &formula = document.findByName("input")->formula();
    QVERIFY(formula.root());
    QCOMPARE(formula.root()->kind(), FormulaNodeKind::Call);
    const CallNode &call = static_cast<const CallNode &>(*formula.root());
    QCOMPARE(call.argument(0)->kind(), FormulaNodeKind::StringLiteral);
    QCOMPARE(static_cast<const StringLiteralNode &>(*call.argument(0)).value(), QStringLiteral("quoted'name.csv"));

    QString error;
    const QByteArray xml = DocumentFile::toXml(document, {}, &error);
    QVERIFY2(!xml.isEmpty(), qPrintable(error));
    Document restored;
    qds::io::Workspace workspace;
    QVERIFY2(DocumentFile::fromXml(xml, restored, workspace, &error), qPrintable(error));
    QCOMPARE(restored.findByName("input")->equation(), document.findByName("input")->equation());
    const SimulationCompileResult restoredCompiled = compileSimulationWithExternalData(restored, {directory.path(), {}});
    QVERIFY(restoredCompiled.plan);
    QCOMPARE(SimulationRunner(*restoredCompiled.plan).run().series("output"),
        (QVector<double> {7.0, 9.0, missingValue(), missingValue(), missingValue()}));
}

void TestExternalData::cancellation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writeFile(directory.filePath("input.csv"), "Time,0,1\nData,3,5\n");
    Document document = queryDocument("GET_DIRECT_DATA('input.csv', '', '1', 'B2')");
    ExternalDataLoadContext context;
    context.baseDirectory = directory.path();
    context.cancelled = [] { return true; };
    const ExternalDataLoadResult immediate = loadExternalData(document, context);
    QVERIFY(immediate.cancelled);
    QCOMPARE(immediate.fileReads, 0);
    QVERIFY(immediate.series.isEmpty());
    const SimulationCompileResult compiled = compileSimulationWithExternalData(document, context);
    QVERIFY(compiled.cancelled);
    QVERIFY(!compiled.plan);

    int checks = 0;
    context.cancelled = [&checks] { return ++checks > 20; };
    const ExternalDataLoadResult duringRead = loadExternalData(document, context);
    QVERIFY(duringRead.cancelled);
    QVERIFY(duringRead.series.isEmpty());
    const SimulationCompileResult partial = compileSimulationWithExternalData(document, context);
    QVERIFY(partial.cancelled);
    QVERIFY(!partial.plan);
}

void TestExternalData::diagnostics()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writeFile(directory.filePath("input.csv"), "Time,0,1\nData,3,5\n");
    writeFile(directory.filePath("duplicate.csv"), "Time,0,0\nData,3,5\n");
    writeFile(directory.filePath("invalid-value.csv"), "Time,0,1\nData,3,bad\n");
    writeFile(directory.filePath("invalid-quote.csv"), "Time,0,1\nData,3,\"5\n");
    writeFile(directory.filePath("invalid-utf8.csv"), QByteArray("Time,0,1\nData,3,") + QByteArray(1, char(0xff)));
    writeFile(directory.filePath("input.xls"), "not excel");
    writeFile(directory.filePath("input.vdf"), "not vdf");

    Document relative = queryDocument("GET_DIRECT_DATA('input.csv', '', '1', 'B2')");
    QVERIFY(hasIssue(compileSimulationWithExternalData(relative), "missing-external-base"));
    QVERIFY(hasIssue(qds::core::compileSimulation(relative), "missing-external-data"));

    const struct {
        const char *name;
        const char *equation;
        const char *code;
    } cases[] = {
        {"missing", "GET_DIRECT_DATA('missing.csv', '', '1', 'B2')", "external-data-open"},
        {"excel", "GET_DIRECT_DATA('input.xls', '', '1', 'B2')", "unsupported-external-format"},
        {"vdf", "GET_VDF_DATA('input.vdf', 'x', 0, 1)", "unsupported-vdf-data"},
        {"arguments", "GET_DIRECT_DATA('input.csv', '', '1', 2)", "invalid-external-arguments"},
        {"cell", "GET_DIRECT_DATA('input.csv', '', '1', 'bad')", "invalid-external-cell"},
        {"axis", "GET_DIRECT_DATA('input.csv', '', 'A1', 'B2')", "invalid-external-axis"},
        {"delimiter", "GET_DIRECT_DATA('input.csv', 'ab', '1', 'B2')", "invalid-external-delimiter"},
        {"duplicate", "GET_DIRECT_DATA('duplicate.csv', '', '1', 'B2')", "invalid-external-time"},
        {"value", "GET_DIRECT_DATA('invalid-value.csv', '', '1', 'B2')", "invalid-external-value"},
        {"quote", "GET_DIRECT_DATA('invalid-quote.csv', '', '1', 'B2')", "external-data-parse"},
        {"encoding", "GET_DIRECT_DATA('invalid-utf8.csv', '', '1', 'B2')", "external-data-encoding"}
    };
    for (const auto &entry : cases) {
        Document document = queryDocument(entry.equation);
        const SimulationCompileResult result = compileSimulationWithExternalData(document, {directory.path(), {}});
        QVERIFY2(!result.plan, entry.name);
        QVERIFY2(hasIssue(result, entry.code), entry.name);
    }

    Document ordinary;
    addOutput(ordinary, "result", "'text'");
    QVERIFY(hasIssue(compileSimulationWithExternalData(ordinary), "invalid-string-literal"));
}

} // namespace

QObject *createTestExternalData()
{
    return new TestExternalData;
}
#include "TestExternalData.moc"
