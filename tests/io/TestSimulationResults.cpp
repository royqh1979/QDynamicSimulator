#include <core/Identifier.h>
#include <core/MissingValue.h>
#include <core/simulation/Simulation.h>
#include <io/XmileFile.h>
#include <io/MdlFile.h>
#include <io/DocumentFile.h>

#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cmath>

using namespace qds::core;
using qds::io::XmileFile;
using qds::io::DocumentFile;
using qds::io::MdlFile;

namespace {

struct ReferenceData {
    QVector<double> times;
    QHash<QString, QVector<double>> columns;
    QSet<QString> omittedColumns;
};

ReferenceData readReference(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QString text = QString::fromUtf8(file.readAll());
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("\\r\\n|\\n|\\r")), Qt::SkipEmptyParts);
    if (lines.isEmpty())
        return {};
    const QChar delimiter = lines.front().contains('\t') ? QChar('\t') : QChar(',');
    const QStringList headers = lines.front().split(delimiter, Qt::KeepEmptyParts);
    ReferenceData result;
    for (const QString &header : headers)
        result.columns.insert(normalizeIdentifier(header), {});
    for (int row = 1; row < lines.size(); ++row) {
        const QStringList fields = lines[row].split(delimiter, Qt::KeepEmptyParts);
        if (fields.size() != headers.size())
            return {};
        for (int column = 0; column < headers.size(); ++column) {
            const QString key = normalizeIdentifier(headers[column]);
            if (fields[column].trimmed().isEmpty()) {
                result.omittedColumns.insert(key);
                result.columns[key].push_back(0.0);
                continue;
            }
            bool valid = false;
            const double value = fields[column].trimmed().toDouble(&valid);
            if (!valid)
                return {};
            if (column == 0 || key == "time" || key == "months")
                result.times.push_back(value);
            result.columns[key].push_back(value);
        }
    }
    return result;
}

void compareReference(const Document &document, const SimulationRun &run, const ReferenceData &reference,
    double toleranceFloor = 0.0, double relativeTolerance = 1e-4)
{
    if (run.status() != SimulationRunStatus::Completed) {
        for (const ModelIssue &issue : run.issues())
            qWarning() << issue.entityId << issue.code << issue.message << issue.span.begin << issue.span.end;
    }
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.times().size(), reference.times.size());
    for (int row = 0; row < reference.times.size(); ++row) {
        const double magnitude = reference.times[row] == 0.0
            ? 1.0 : std::pow(10.0, std::floor(std::log10(std::abs(reference.times[row]))));
        const double timeTolerance = std::max(1e-9, magnitude * 5.1e-6);
        QVERIFY2(std::abs(run.times()[row] - reference.times[row]) <= timeTolerance,
            qPrintable(QStringLiteral("Time mismatch at row %1: actual=%2 expected=%3 tolerance=%4")
                .arg(row).arg(run.times()[row]).arg(reference.times[row]).arg(timeTolerance)));
    }
    const QSet<QString> ignored {"initial_time", "final_time", "time_step", "saveper", "time", "months"};
    for (auto column = reference.columns.constBegin(); column != reference.columns.constEnd(); ++column) {
        if (ignored.contains(column.key()) || reference.omittedColumns.contains(column.key()))
            continue;
        QStringList selectors;
        const ModelElement *element = document.model().findByName(column.key());
        if (!element) {
            const int open = column.key().indexOf('[');
            const int close = column.key().indexOf(']');
            if (open > 0 && close > open) {
                element = document.model().findByName(column.key().left(open));
                selectors = column.key().mid(open + 1, close - open - 1).split(',');
            }
        }
        QVERIFY2(element, qPrintable("Missing model column: " + column.key()));
        if (!selectors.isEmpty()) {
            const QVector<ArrayValue> actual = run.arraySeries(element->nameKey());
            QVERIFY(!actual.isEmpty());
            QCOMPARE(actual.size(), reference.times.size());
            QCOMPARE(selectors.size(), element->dimensions().size());
            for (int row = 0; row < actual.size(); ++row) {
                const ArrayValue &array = actual.at(row);
                std::size_t flat = 0;
                for (int position = 0; position < selectors.size(); ++position) {
                    const Dimension *dimension = document.findDimension(element->dimensions().at(position));
                    QVERIFY(dimension);
                    const DimensionElement *item = dimension->findElement(selectors.at(position));
                    QVERIFY2(item, qPrintable("Missing array element: " + selectors.at(position)));
                    flat = flat * array.shape().at(position)
                        + static_cast<std::size_t>(item - dimension->elements.data());
                }
                const double expected = column.value()[row];
                const double tolerance = std::max({2e-6, relativeTolerance * std::abs(expected), toleranceFloor});
                QVERIFY2(std::abs(array.values().at(flat) - expected) <= tolerance,
                    qPrintable(QStringLiteral("%1 at row %2: actual=%3 expected=%4 tolerance=%5")
                        .arg(column.key()).arg(row).arg(array.values().at(flat)).arg(expected).arg(tolerance)));
            }
            continue;
        }
        const QVector<double> actual = run.series(element->nameKey());
        QVERIFY(!actual.isEmpty());
        QCOMPARE(actual.size(), reference.times.size());
        for (int row = 0; row < actual.size(); ++row) {
            const double expected = column.value()[row];
            const double tolerance = std::max({2e-6, relativeTolerance * std::abs(expected), toleranceFloor});
            QVERIFY2(std::abs(actual.at(row) - expected) <= tolerance,
                qPrintable(QStringLiteral("%1 at row %2: actual=%3 expected=%4 tolerance=%5")
                    .arg(column.key()).arg(row).arg(actual.at(row)).arg(expected).arg(tolerance)));
        }
    }
}

void verifyReferenceModel(const QString &modelPath, const QString &referencePath)
{
    Document document;
    QString error;
    QVERIFY2(XmileFile::importFile(modelPath, document, &error), qPrintable(error));
    const ReferenceData reference = readReference(referencePath);
    QVERIFY(!reference.times.isEmpty());
    const SimulationCompileResult compiled = compileSimulation(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
        QVERIFY(compiled.plan.has_value());
        return;
    }
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    compareReference(document, run, reference);
}

void verifyMdlReferenceModel(const QString &modelPath, const QString &referencePath, double toleranceFloor = 0.0,
    double relativeTolerance = 1e-4)
{
    Document document;
    QString error;
    QVERIFY2(qds::io::MdlFile::importFile(modelPath, document, &error), qPrintable(error));
    const ReferenceData reference = readReference(referencePath);
    QVERIFY(!reference.times.isEmpty());
    const SimulationCompileResult compiled = compileSimulation(document);
    if (!compiled.plan) {
        for (const ModelIssue &issue : compiled.issues)
            qWarning() << issue.code << issue.message;
        QVERIFY(compiled.plan.has_value());
        return;
    }
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    compareReference(document, run, reference, toleranceFloor, relativeTolerance);
}

class TestSimulationResults : public QObject
{
    Q_OBJECT

private slots:
    void absModel();
    void evaluationOrderModel();
    void teacupModel();
    void chainedInitializationModel();
    void sirModel();
    void lookupModel();
    void lookupXscaleModel();
    void inlineLookupModel();
    void timeInputModel();
    void naModel();
    void dataModel();
    void xmilePulseModel();
    void hyperbolicModel();
    void gammaLnModel();
    void integerQuantumModel();
    void powerModel();
    void roundingModel();
    void subscriptedRoundModel();
    void supplyAtPriceModel();
    void npvModel();
    void arrayAggregationModel();
    void withLookupModel();
    void vectorMapLookupModel();
    void vectorSelectModel();
    void vectorOrderModel();
    void invertMatrixModel();
    void allocateByPriorityModel();
    void allocateAvailableModel();
    void allocPMarketPModel();
    void demandAtPriceModel();
    void activeInitialModel();
    void activeInitialCircularModel();
    void delaysModel();
    void smoothModel();
    void delayXmileModel();
    void safeDivisionModel();
    void initialFunctionModel();
    void sampleIfTrueModel();
    void sampleIfTrueScalarModel();
    void previousReinitialModel();
    void integratedStateModel();
    void trendModel();
    void subscriptedTrendModel();
    void delayFixedModel();
    void pipelineDelayModel();
    void macroOutputsModel();
    void staticMacroStatesModel();
};

void TestSimulationResults::absModel()
{
    verifyReferenceModel(QStringLiteral(QDS_ABS_XMILE_PATH), QStringLiteral(QDS_ABS_OUTPUT_PATH));
}

void TestSimulationResults::evaluationOrderModel()
{
    verifyReferenceModel(QStringLiteral(QDS_EVAL_ORDER_XMILE_PATH), QStringLiteral(QDS_EVAL_ORDER_OUTPUT_PATH));
}

void TestSimulationResults::teacupModel()
{
    verifyReferenceModel(QStringLiteral(QDS_TEACUP_XMILE_PATH), QStringLiteral(QDS_TEACUP_OUTPUT_PATH));
}

void TestSimulationResults::chainedInitializationModel()
{
    verifyReferenceModel(QStringLiteral(QDS_CHAINED_INIT_XMILE_PATH), QStringLiteral(QDS_CHAINED_INIT_OUTPUT_PATH));
}

void TestSimulationResults::sirModel()
{
    verifyReferenceModel(QStringLiteral(QDS_SIR_MODEL_XMILE_PATH), QStringLiteral(QDS_SIR_MODEL_OUTPUT_PATH));
    Document document;
    QString error;
    QVERIFY(XmileFile::importFile(QStringLiteral(QDS_SIR_MODEL_XMILE_PATH), document, &error));
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    const QVector<double> susceptible = run.series("susceptible");
    const QVector<double> infectious = run.series("infectious");
    const QVector<double> recovered = run.series("recovered");
    const double initialPopulation = susceptible.front() + infectious.front() + recovered.front();
    QCOMPARE(initialPopulation, 1005.0);
    for (int index = 0; index < run.times().size(); ++index) {
        QVERIFY(std::abs(susceptible.at(index) + infectious.at(index) + recovered.at(index) - initialPopulation) < 1e-8);
    }
}

void TestSimulationResults::lookupModel()
{
    verifyReferenceModel(QStringLiteral(QDS_LOOKUP_XMILE_PATH), QStringLiteral(QDS_LOOKUP_OUTPUT_PATH));
}

void TestSimulationResults::lookupXscaleModel()
{
    verifyReferenceModel(QStringLiteral(QDS_LOOKUP_XSCALE_XMILE_PATH), QStringLiteral(QDS_LOOKUP_OUTPUT_PATH));
}

void TestSimulationResults::inlineLookupModel()
{
    verifyReferenceModel(QStringLiteral(QDS_INLINE_LOOKUP_XMILE_PATH), QStringLiteral(QDS_INLINE_LOOKUP_OUTPUT_PATH));
}

void TestSimulationResults::timeInputModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_TIME_INPUT_MDL_PATH), QStringLiteral(QDS_TIME_INPUT_OUTPUT_PATH));
}

void TestSimulationResults::naModel()
{
    QString error;
    Document document;
    QVERIFY2(MdlFile::importFile(QStringLiteral(QDS_NA_MDL_PATH), document, &error), qPrintable(error));
    const ReferenceData reference = readReference(QStringLiteral(QDS_NA_OUTPUT_PATH));
    QVERIFY(reference.omittedColumns.contains("variable"));
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.times(), reference.times);
    QCOMPARE(run.series("variable").size(), reference.times.size());
    for (int row = 0; row < reference.times.size(); ++row) {
        const double expected = row <= 5 ? static_cast<double>(row) : missingValue();
        QCOMPARE(run.series("variable")[row], expected);
        QCOMPARE(reference.columns.value("variable").value(row), row <= 5 ? static_cast<double>(row) : 0.0);
    }

    const QByteArray xml = DocumentFile::toXml(document, {}, &error);
    QVERIFY2(!xml.isEmpty(), qPrintable(error));
    Document restored;
    qds::io::Workspace workspace;
    QVERIFY2(DocumentFile::fromXml(xml, restored, workspace, &error), qPrintable(error));
    const SimulationCompileResult restoredCompile = compileSimulation(restored);
    QVERIFY(restoredCompile.plan);
    const SimulationRun restoredRun = SimulationRunner(*restoredCompile.plan).run();
    QCOMPARE(restoredRun.status(), SimulationRunStatus::Completed);
    QCOMPARE(restoredRun.series("variable"), run.series("variable"));

    Document lookupDocument;
    const EntityId lookup = lookupDocument.createLookup();
    const auto definition = LookupDefinition::create({0.0, 1.0}, {0.0, missingValue()}, LookupKind::Continuous);
    QVERIFY(definition);
    QVERIFY(lookupDocument.setLookup(lookup, definition));
    const QByteArray lookupXml = DocumentFile::toXml(lookupDocument, {}, &error);
    QVERIFY(lookupXml.contains(":NA:"));
    Document restoredLookup;
    QVERIFY2(DocumentFile::fromXml(lookupXml, restoredLookup, workspace, &error), qPrintable(error));
    const auto restoredDefinition = restoredLookup.model().findByName("lookup1")->lookup();
    QVERIFY(restoredDefinition.has_value());
    QCOMPARE(restoredDefinition->y()[1], missingValue());
}

void TestSimulationResults::dataModel()
{
    Document document;
    QVERIFY(document.defineDimension("N", 2));
    const EntityId array = document.createVariable(ElementKind::Data);
    document.rename(array, "array_data");
    document.setDimensions(array, {"N"});
    const auto arraySeries = DataSeries::create({0.0, 1.0}, {
        Value(ArrayValue {{"n"}, {2}, {1.0, 2.0}}), Value(ArrayValue {{"n"}, {2}, {3.0, 4.0}})});
    QVERIFY(arraySeries);
    QVERIFY(document.setRawSeries(array, *arraySeries));
    QVERIFY(document.setDataInterpolationMode(array, DataInterpolationMode::HoldBackward));
    const EntityId scalar = document.createVariable(ElementKind::Data);
    document.rename(scalar, "scalar_data");
    const auto scalarSeries = DataSeries::create({0.0, 1.0}, {5.0, missingValue()});
    QVERIFY(scalarSeries);
    QVERIFY(document.setRawSeries(scalar, *scalarSeries));
    QVERIFY(document.setDataInterpolationMode(scalar, DataInterpolationMode::Raw));
    const EntityId derived = document.createVariable(ElementKind::Data);
    document.rename(derived, "derived_data");
    document.setDimensions(derived, {"N"});
    document.setEquation(derived, "array_data * 2");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});

    QString error;
    const QByteArray xml = DocumentFile::toXml(document, {}, &error);
    QVERIFY2(!xml.isEmpty(), qPrintable(error));
    QVERIFY(xml.contains("<data"));
    QVERIFY(xml.contains(":NA:"));
    Document restored;
    qds::io::Workspace workspace;
    QVERIFY2(DocumentFile::fromXml(xml, restored, workspace, &error), qPrintable(error));
    const auto *restoredArray = dynamic_cast<const DataVariable *>(restored.findByName("array_data"));
    const auto *restoredScalar = dynamic_cast<const DataVariable *>(restored.findByName("scalar_data"));
    QVERIFY(restoredArray && restoredScalar);
    QCOMPARE(restoredArray->rawSeries().size(), arraySeries->size());
    QCOMPARE(restoredArray->rawSeries().times(), arraySeries->times());
    for (int index = 0; index < arraySeries->size(); ++index) {
        const ArrayValue &actual = std::get<ArrayValue>(restoredArray->rawSeries().values()[index]);
        const ArrayValue &expected = std::get<ArrayValue>(arraySeries->values()[index]);
        QCOMPARE(actual.dimensions(), expected.dimensions());
        QCOMPARE(actual.shape(), expected.shape());
        QCOMPARE(actual.values(), expected.values());
    }
    QCOMPARE(restoredArray->interpolationMode(), DataInterpolationMode::HoldBackward);
    QCOMPARE(restoredScalar->rawSeries(), *scalarSeries);
    QCOMPARE(restoredScalar->interpolationMode(), DataInterpolationMode::Raw);
    const SimulationCompileResult compiled = compileSimulation(restored);
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.arraySeries("array_data")[0].values(), (QVector<double> {1.0, 2.0}));
    QCOMPARE(run.arraySeries("array_data")[1].values(), (QVector<double> {3.0, 4.0}));
    QCOMPARE(run.arraySeries("derived_data")[0].values(), (QVector<double> {2.0, 4.0}));
    QCOMPARE(run.arraySeries("derived_data")[1].values(), (QVector<double> {6.0, 8.0}));
    QCOMPARE(run.series("scalar_data")[0], 5.0);
    QCOMPARE(run.series("scalar_data")[1], missingValue());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(!XmileFile::exportFile(directory.filePath(QStringLiteral("data.xmile")), restored, &error));
    QVERIFY(!error.isEmpty());
}

void TestSimulationResults::xmilePulseModel()
{
    verifyReferenceModel(QStringLiteral(QDS_XMILE_PULSE_MODEL_PATH), QStringLiteral(QDS_XMILE_PULSE_OUTPUT_PATH));
}

void TestSimulationResults::hyperbolicModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_HYPERBOLIC_MDL_PATH), QStringLiteral(QDS_HYPERBOLIC_OUTPUT_PATH));
}

void TestSimulationResults::gammaLnModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_GAMMA_LN_MDL_PATH), QStringLiteral(QDS_GAMMA_LN_OUTPUT_PATH));
}

void TestSimulationResults::integerQuantumModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_INTEGER_QUANTUM_MDL_PATH), QStringLiteral(QDS_INTEGER_QUANTUM_OUTPUT_PATH));
}

void TestSimulationResults::powerModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_POWER_MDL_PATH), QStringLiteral(QDS_POWER_OUTPUT_PATH));
}

void TestSimulationResults::roundingModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_ROUNDING_MDL_PATH), QStringLiteral(QDS_ROUNDING_OUTPUT_PATH));
}

void TestSimulationResults::subscriptedRoundModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_SUBSCRIPTED_ROUND_MDL_PATH),
        QStringLiteral(QDS_SUBSCRIPTED_ROUND_OUTPUT_PATH));
}

void TestSimulationResults::supplyAtPriceModel()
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
    document.setEquation(profile, "2,2,2,0,2,2,2,0,2,2,2,0");
    const EntityId supply = document.createVariable(ElementKind::Variable);
    document.rename(supply, "supply");
    document.setDimensions(supply, {"Supplier"});
    document.setEquation(supply, "SUPPLY_AT_PRICE(capacity, profile, 1.5)");
    document.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    QString error;
    const QByteArray xml = DocumentFile::toXml(document, {}, &error);
    QVERIFY2(!xml.isEmpty(), qPrintable(error));
    Document restored;
    qds::io::Workspace workspace;
    QVERIFY2(DocumentFile::fromXml(xml, restored, workspace, &error), qPrintable(error));
    const SimulationCompileResult compiled = compileSimulation(restored);
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    const QVector<double> actual = run.arraySeries("supply").front().values();
    const QVector<double> expected {62.5, 37.5, 93.75};
    for (int index = 0; index < expected.size(); ++index) {
        QVERIFY2(qAbs(actual[index] - expected[index]) < 1e-9,
            qPrintable(QStringLiteral("index=%1 actual=%2 expected=%3").arg(index).arg(actual[index]).arg(expected[index])));
    }
}

void TestSimulationResults::npvModel()
{
    Document document;
    QVERIFY(document.defineDimension("N", 2));
    const EntityId stream = document.createVariable(ElementKind::Variable);
    document.rename(stream, "stream");
    document.setDimensions(stream, {"N"});
    document.setEquation(stream, "STEP(100 + 10 * N, 1)");
    const EntityId npv = document.createVariable(ElementKind::Variable);
    document.rename(npv, "npv_result");
    document.setDimensions(npv, {"N"});
    document.setEquation(npv, "NPV(stream, 0.1, N, TIME + N)");
    const EntityId npve = document.createVariable(ElementKind::Variable);
    document.rename(npve, "npve_result");
    document.setDimensions(npve, {"N"});
    document.setEquation(npve, "NPVE(stream, 0.1, N, TIME + N)");
    for (const IntegrationMethod method : {IntegrationMethod::Euler, IntegrationMethod::RungeKutta4}) {
        document.setSimulationSettings({0.0, 2.0, 0.5, 0.5, method});
        QString error;
        const QByteArray xml = DocumentFile::toXml(document, {}, &error);
        QVERIFY2(!xml.isEmpty(), qPrintable(error));
        Document restored;
        qds::io::Workspace workspace;
        QVERIFY2(DocumentFile::fromXml(xml, restored, workspace, &error), qPrintable(error));
        const SimulationCompileResult compiled = compileSimulation(restored);
        QVERIFY(compiled.plan);
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        QCOMPARE(run.status(), SimulationRunStatus::Completed);
        for (int element = 0; element < 2; ++element) {
            const double n = element + 1.0;
            double accumNpv = n;
            double accumNpve = n;
            double dfNpv = 1.0;
            double dfNpve = 1.0 / 1.05;
            for (int index = 0; index < run.times().size(); ++index) {
                const double time = run.times()[index];
                const double dt = index + 1 < run.times().size()
                    ? run.times()[index + 1] - time : run.settings().dt();
                const double streamValue = time >= 1.0 ? 100.0 + 10.0 * n : 0.0;
                const double factor = time + n;
                const double expectedNpv = (accumNpv + streamValue * dfNpv * dt) * factor;
                const double expectedNpve = (accumNpve + streamValue * dfNpve * dt) * factor;
                QVERIFY2(qAbs(run.arraySeries("npv_result")[index].values()[element] - expectedNpv) < 1e-9,
                    qPrintable(QStringLiteral("NPV element=%1 time=%2 actual=%3 expected=%4")
                        .arg(n).arg(time).arg(run.arraySeries("npv_result")[index].values()[element]).arg(expectedNpv)));
                QVERIFY2(qAbs(run.arraySeries("npve_result")[index].values()[element] - expectedNpve) < 1e-9,
                    qPrintable(QStringLiteral("NPVE element=%1 time=%2 actual=%3 expected=%4")
                        .arg(n).arg(time).arg(run.arraySeries("npve_result")[index].values()[element]).arg(expectedNpve)));
                accumNpv += streamValue * dfNpv * dt;
                accumNpve += streamValue * dfNpve * dt;
                dfNpv /= 1.0 + 0.1 * dt;
                dfNpve /= 1.0 + 0.1 * dt;
            }
        }
    }
}

void TestSimulationResults::arrayAggregationModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_ARRAY_AGGREGATION_MDL_PATH),
        QStringLiteral(QDS_ARRAY_AGGREGATION_OUTPUT_PATH));
}

void TestSimulationResults::withLookupModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_WITH_LOOKUP_MDL_PATH), QStringLiteral(QDS_WITH_LOOKUP_OUTPUT_PATH));
}

void TestSimulationResults::vectorMapLookupModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_VECTOR_MAP_LOOKUP_MDL_PATH),
        QStringLiteral(QDS_VECTOR_MAP_LOOKUP_OUTPUT_PATH));
}

void TestSimulationResults::vectorSelectModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_VECTOR_SELECT_MDL_PATH), QStringLiteral(QDS_VECTOR_SELECT_OUTPUT_PATH));
}

void TestSimulationResults::vectorOrderModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_VECTOR_ORDER_MDL_PATH), QStringLiteral(QDS_VECTOR_ORDER_OUTPUT_PATH));
}

void TestSimulationResults::invertMatrixModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_INVERT_MATRIX_MDL_PATH), QStringLiteral(QDS_INVERT_MATRIX_OUTPUT_PATH));
}

void TestSimulationResults::allocateByPriorityModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_ALLOCATE_BY_PRIORITY_MDL_PATH),
        QStringLiteral(QDS_ALLOCATE_BY_PRIORITY_OUTPUT_PATH));
}

void TestSimulationResults::allocateAvailableModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_ALLOCATE_AVAILABLE_MDL_PATH),
        QStringLiteral(QDS_ALLOCATE_AVAILABLE_OUTPUT_PATH), 0.0, 0.02);
}

void TestSimulationResults::allocPMarketPModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_ALLOC_P_MARKETP_MDL_PATH),
        QStringLiteral(QDS_ALLOC_P_MARKETP_OUTPUT_PATH));
}

void TestSimulationResults::demandAtPriceModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_DEMAND_AT_PRICE_MDL_PATH),
        QStringLiteral(QDS_DEMAND_AT_PRICE_OUTPUT_PATH));
}

void TestSimulationResults::activeInitialModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_ACTIVE_INITIAL_MDL_PATH), QStringLiteral(QDS_ACTIVE_INITIAL_OUTPUT_PATH));
}

void TestSimulationResults::activeInitialCircularModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_ACTIVE_INITIAL_CIRCULAR_MDL_PATH),
        QStringLiteral(QDS_ACTIVE_INITIAL_CIRCULAR_OUTPUT_PATH));
}

void TestSimulationResults::delaysModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_DELAYS_MDL_PATH), QStringLiteral(QDS_DELAYS_OUTPUT_PATH));
}

void TestSimulationResults::smoothModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_SMOOTH_MDL_PATH), QStringLiteral(QDS_SMOOTH_OUTPUT_PATH));
}

void TestSimulationResults::delayXmileModel()
{
    verifyReferenceModel(QStringLiteral(QDS_DELAY_XMILE_PATH), QStringLiteral(QDS_DELAY_XMILE_OUTPUT_PATH));
}

void TestSimulationResults::safeDivisionModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_SAFE_DIVISION_MDL_PATH), QStringLiteral(QDS_SAFE_DIVISION_OUTPUT_PATH));
}

void TestSimulationResults::initialFunctionModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_INITIAL_FUNCTION_MDL_PATH), QStringLiteral(QDS_INITIAL_FUNCTION_OUTPUT_PATH));
}

void TestSimulationResults::sampleIfTrueModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_SAMPLE_IF_TRUE_MDL_PATH), QStringLiteral(QDS_SAMPLE_IF_TRUE_OUTPUT_PATH));
}

void TestSimulationResults::sampleIfTrueScalarModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_SAMPLE_IF_TRUE_SCALAR_MDL_PATH),
        QStringLiteral(QDS_SAMPLE_IF_TRUE_SCALAR_OUTPUT_PATH));
}

void TestSimulationResults::previousReinitialModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_PREVIOUS_REINITIAL_MDL_PATH),
        QStringLiteral(QDS_PREVIOUS_REINITIAL_OUTPUT_PATH));
}

void TestSimulationResults::integratedStateModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_INTEGRATED_STATE_MDL_PATH),
        QStringLiteral(QDS_INTEGRATED_STATE_OUTPUT_PATH));
}

void TestSimulationResults::trendModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_TREND_MDL_PATH), QStringLiteral(QDS_TREND_OUTPUT_PATH), 5e-6);
}

void TestSimulationResults::subscriptedTrendModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_SUBSCRIPTED_TREND_MDL_PATH),
        QStringLiteral(QDS_SUBSCRIPTED_TREND_OUTPUT_PATH));
}

void TestSimulationResults::delayFixedModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_DELAY_FIXED_MDL_PATH), QStringLiteral(QDS_DELAY_FIXED_OUTPUT_PATH));
}

void TestSimulationResults::pipelineDelayModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_PIPELINE_MDL_PATH), QStringLiteral(QDS_PIPELINE_OUTPUT_PATH));
}

void TestSimulationResults::macroOutputsModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_MACRO_OUTPUTS_MDL_PATH),
        QStringLiteral(QDS_MACRO_OUTPUTS_OUTPUT_PATH));

    Document source;
    QString error;
    QVERIFY2(MdlFile::importFile(QStringLiteral(QDS_MACRO_OUTPUTS_MDL_PATH), source, &error), qPrintable(error));
    const QByteArray xml = DocumentFile::toXml(source, {}, &error);
    QVERIFY2(!xml.isEmpty(), qPrintable(error));
    Document loaded;
    qds::io::Workspace workspace;
    QVERIFY2(DocumentFile::fromXml(xml, loaded, workspace, &error), qPrintable(error));
    const MacroDefinition *macro = loaded.findMacro("add3", 3, 3);
    QVERIFY(macro);
    QCOMPARE(macro->outputs().size(), 2);
    QCOMPARE(macro->equations()[1].formula().source(), QStringLiteral("MIN(val1, MIN(val2, val3))"));
    QCOMPARE(macro->equations()[2].formula().source(), QStringLiteral("MAX(val1, MAX(val2, val3))"));
    const SimulationCompileResult compiled = compileSimulation(loaded);
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);
    QCOMPARE(run.series("main_output"), QVector<double> {6.0});
    QCOMPARE(run.series("minimum"), QVector<double> {1.0});
    QCOMPARE(run.series("maximum"), QVector<double> {3.0});
}

void TestSimulationResults::staticMacroStatesModel()
{
    verifyMdlReferenceModel(QStringLiteral(QDS_STATIC_MACRO_STATES_MDL_PATH),
        QStringLiteral(QDS_STATIC_MACRO_STATES_OUTPUT_PATH));
}

} // namespace

QObject *createTestSimulationResults()
{
    return new TestSimulationResults;
}
#include "TestSimulationResults.moc"
