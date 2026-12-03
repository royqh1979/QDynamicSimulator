#include <io/DatFile.h>
#include <io/DocumentFile.h>

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace qds::core;
using namespace qds::io;

namespace {

bool hasIssue(const DatImportResult &result, const QString &code)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&code](const ModelIssue &issue) {
        return issue.code == code;
    });
}

class TestDatFile : public QObject
{
    Q_OBJECT

private slots:
    void ordinaryRelationalAndRepeated();
    void documentAndPersistence();
    void fileBomAndCancellation();
    void diagnostics();
};

void TestDatFile::ordinaryRelationalAndRepeated()
{
    const DatImportResult result = importDatText(QStringLiteral(
        "population / initial block\n"
        "0 10\n"
        "1 20 observed\n"
        "2 30\n"
        "growth rate | 0 0.1\n"
        "growth rate | 1 0.2\n"
        "Population\n"
        "4 40\n"
        "empty\n"
        "with na\n"
        "0 1\n"
        "1 :NA:\n"
        "2 3\n"));
    QVERIFY2(result.issues.isEmpty(), result.issues.isEmpty() ? "" : qPrintable(result.issues.first().message));
    QCOMPARE(result.names, (QStringList {"population", "growth_rate", "empty", "with_na"}));
    QCOMPARE(result.variableBlocks, 6);
    QCOMPARE(result.series.value("population").times(), (QVector<double> {0.0, 1.0, 2.0, 4.0}));
    QCOMPARE(result.series.value("population").values(),
        (QVector<Value> {10.0, 20.0, 30.0, 40.0}));
    QCOMPARE(result.series.value("growth_rate").values(), (QVector<Value> {0.1, 0.2}));
    QVERIFY(result.series.value("empty").isEmpty());
    QCOMPARE(result.series.value("with_na").values(), (QVector<Value> {1.0, missingValue(), 3.0}));
    QCOMPARE(result.fileReads, 0);
}

void TestDatFile::documentAndPersistence()
{
    const DatImportResult imported = importDatText("population\n0 10\n1 20\n2 30\n");
    QVERIFY(imported.issues.isEmpty());
    Document document;
    const EntityId population = document.createVariable(ElementKind::Data);
    document.rename(population, "population");
    QVERIFY(document.setRawSeries(population, imported.series.value("population")));
    document.setDataInterpolationMode(population, DataInterpolationMode::Raw);
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    QCOMPARE(SimulationRunner(*compiled.plan).run().series("population"), (QVector<double> {10.0, 20.0, 30.0}));

    QString error;
    const QByteArray xml = DocumentFile::toXml(document, {}, &error);
    QVERIFY(!xml.isEmpty());
    Document restored;
    qds::io::Workspace workspace;
    QVERIFY(DocumentFile::fromXml(xml, restored, workspace, &error));
    const auto *data = dynamic_cast<const DataVariable *>(restored.findByName("population"));
    QVERIFY(data);
    QCOMPARE(data->rawSeries(), imported.series.value("population"));
}

void TestDatFile::fileBomAndCancellation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath("input.dat");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArray::fromHex("efbbbf") + "population\r\n0 10\r\n1 20\r\n");
    file.close();
    const DatImportResult imported = importDatFile(path);
    QVERIFY(imported.issues.isEmpty());
    QCOMPARE(imported.fileReads, 1);
    QCOMPARE(imported.series.value("population").values(), (QVector<Value> {10.0, 20.0}));

    ExternalDataLoadContext context;
    context.cancelled = [] { return true; };
    const DatImportResult immediate = importDatFile(path, context);
    QVERIFY(immediate.cancelled);
    QCOMPARE(immediate.fileReads, 0);
    QVERIFY(immediate.series.isEmpty());

    int checks = 0;
    context.cancelled = [&checks] { return ++checks > 3; };
    const DatImportResult duringParse = importDatText("a\n0 1\n1 2\n2 3\n", context);
    QVERIFY(duringParse.cancelled);
    QVERIFY(duringParse.series.isEmpty());
    QVERIFY(duringParse.names.isEmpty());
}

void TestDatFile::diagnostics()
{
    const struct {
        const char *name;
        const char *text;
        const char *code;
    } cases[] = {
        {"missing variable", "0 1\n", "missing-dat-variable"},
        {"empty variable", "| 0 1\n", "missing-dat-variable"},
        {"missing value", "x\n0\n", "invalid-dat-sample"},
        {"invalid value", "x\n0 bad\n", "invalid-dat-value"},
        {"duplicate time", "x\n0 1\n0 2\n", "invalid-dat-time"},
        {"decreasing time", "x\n1 1\n0 2\n", "invalid-dat-time"},
        {"infinite time", "x\n1e309 2\n", "invalid-dat-time"},
        {"time base", "<MONTH>\nx\n0 1\n", "unsupported-dat-time-base"},
        {"array", "x[a]\n0 1\n", "unsupported-dat-array"}
    };
    for (const auto &entry : cases) {
        const DatImportResult result = importDatText(entry.text);
        QVERIFY2(!result.issues.isEmpty(), entry.name);
        QVERIFY2(hasIssue(result, entry.code), entry.name);
        QVERIFY2(result.series.isEmpty(), entry.name);
    }
    const DatImportResult empty = importDatText(QString());
    QVERIFY(empty.issues.isEmpty());
    QVERIFY(empty.series.isEmpty());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(hasIssue(importDatFile(directory.filePath("missing.dat")), "dat-open"));
    const QString invalid = directory.filePath("invalid.dat");
    QFile file(invalid);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x\n0 ");
    file.write(QByteArray(1, char(0xff)));
    file.close();
    QVERIFY(hasIssue(importDatFile(invalid), "dat-encoding"));
}

} // namespace

QObject *createTestDatFile()
{
    return new TestDatFile;
}
#include "TestDatFile.moc"
