#include "DocumentController.h"
#include "SimulationController.h"
#include "SimulationIntegrationPage.h"
#include "SimulationTimeBoundsPage.h"
#include "SimulationResultsWidget.h"
#include "SimulationTableModel.h"
#include "TimeSeriesChartWidget.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QTemporaryDir>
#include <QFont>
#include <QLabel>
#include <QLineSeries>
#include <QListWidget>
#include <QMessageBox>
#include <QPointer>
#include <QSignalSpy>
#include <QTableView>
#include <QTimer>
#include <QtTest>

#include <algorithm>
#include <limits>
#include <utility>

using namespace qds::core;

namespace {

void createModel(DocumentController &document, double stop = 2.0)
{
    Document model;
    const EntityId stock = model.createVariable(ElementKind::Stock, {});
    const EntityId cloud = model.createCloud({100.0, 0.0});
    model.createFlow(cloud, stock);
    model.rename(stock, "Stock");
    model.setInitialEquation(stock, "0");
    model.setEquation(model.findByName("Flow1")->id(), "1");
    model.setSimulationSettings({0.0, stop, 1.0, 1.0});
    document.replaceDocument(std::move(model));
}

const RunVariableInfo &variable(const SimulationRun &run, const QString &nameKey)
{
    const auto found = std::find_if(run.variables().begin(), run.variables().end(), [&nameKey](const RunVariableInfo &info) {
        return info.nameKey() == nameKey;
    });
    return *found;
}

void waitCompleted(SimulationController &controller)
{
    QTRY_COMPARE(controller.status(), SimulationSessionStatus::Completed);
    QTRY_VERIFY(!controller.isBusy());
}

class TestSimulationController : public QObject
{
    Q_OBJECT

private slots:
    void settingsDialog();
    void settingsPageChangePrompt();
    void settingsUndoRedo();
    void simulationRangeUndoRedo();
    void namedRunsAndOverwrite();
    void scalarLiteralPlanReuse();
    void revisionsAndReset();
    void compilationFailure();
    void stockDiagnosticSourceMapping();
    void externalData();
    void cancellation();
    void missingValuePresentation();
    void resetDuringRun();
    void destructionDuringRun();
    void documentAndControllerDestruction();
};

void TestSimulationController::settingsDialog()
{
    DocumentController document;
    SettingsDialog dialog;
    auto *page = new SimulationTimeBoundsPage(&document);
    dialog.addPage(page);
    dialog.addPage(new SimulationIntegrationPage(&document));
    auto *dt = dialog.findChild<QDoubleSpinBox *>("dt");
    auto *save = dialog.findChild<QDoubleSpinBox *>("saveInterval");
    auto *start = dialog.findChild<QDoubleSpinBox *>("startTime");
    auto *stop = dialog.findChild<QDoubleSpinBox *>("stopTime");
    auto *method = dialog.findChild<QComboBox *>("integrationMethod");
    auto *unit = dialog.findChild<QComboBox *>("timeUnit");
    auto *pages = dialog.findChild<QListWidget *>(QStringLiteral("settingsPageList"));
    QVERIFY(dt && save && start && stop && method && unit && pages);
    QCOMPARE(pages->count(), 2);
    QCOMPARE(pages->item(0)->text(), QStringLiteral("Time Bounds"));
    QCOMPARE(pages->item(1)->text(), QStringLiteral("Integration Method"));
    dt->setValue(0.5);
    QCOMPARE(save->value(), 0.5);
    start->setValue(2.0);
    stop->setValue(4.0);
    save->setValue(1.0);
    method->setCurrentIndex(1);
    unit->setCurrentText("Year");
    auto *everyStep = dialog.findChild<QCheckBox *>(QStringLiteral("savePerTimeStep"));
    QVERIFY(everyStep);
    everyStep->setChecked(true);
    QVERIFY(!save->isEnabled());
    QCOMPARE(save->value(), 0.5);
    dt->setValue(1.0);
    QCOMPARE(save->value(), 1.0);
    dialog.accept();
    QCOMPARE(dialog.result(), QDialog::Accepted);
    const SimulationSettings expected {2.0, 4.0, 1.0, 1.0, IntegrationMethod::RungeKutta4, "Year", true};
    QCOMPARE(page->settings(), expected);
    QCOMPARE(document.document().simulationSettings(), expected);

    SettingsDialog invalidDialog;
    auto *invalidPage = new SimulationTimeBoundsPage(&document);
    invalidDialog.addPage(invalidPage);
    invalidDialog.addPage(new SimulationIntegrationPage(&document));
    auto *invalidSave = invalidDialog.findChild<QDoubleSpinBox *>("saveInterval");
    invalidDialog.findChild<QCheckBox *>(QStringLiteral("savePerTimeStep"))->setChecked(false);
    QVERIFY(invalidSave->isEnabled());
    invalidSave->setValue(0.75);
    invalidDialog.accept();
    QVERIFY(invalidDialog.result() != QDialog::Accepted);
    QCOMPARE(document.document().simulationSettings(), expected);
    auto *error = invalidDialog.findChild<QLabel *>("settingsError");
    QVERIFY(error && !error->isHidden());
    invalidSave->setValue(1.0);
    invalidDialog.accept();
    QCOMPARE(invalidDialog.result(), QDialog::Accepted);
    const SimulationSettings expectedAfterInvalid {2.0, 4.0, 1.0, 1.0, IntegrationMethod::RungeKutta4, "Year", false};
    QCOMPARE(document.document().simulationSettings(), expectedAfterInvalid);

    SettingsDialog cancelled;
    cancelled.addPage(new SimulationTimeBoundsPage(&document));
    cancelled.addPage(new SimulationIntegrationPage(&document));
    cancelled.findChild<QDoubleSpinBox *>("dt")->setValue(2.0);
    cancelled.reject();
    QCOMPARE(document.document().simulationSettings(), expectedAfterInvalid);
}

void TestSimulationController::settingsPageChangePrompt()
{
    DocumentController document;
    const SimulationSettings original = document.document().simulationSettings();
    SettingsDialog dialog;
    dialog.addPage(new SimulationTimeBoundsPage(&document));
    dialog.addPage(new SimulationIntegrationPage(&document));
    auto *pages = dialog.findChild<QListWidget *>(QStringLiteral("settingsPageList"));
    auto *dt = dialog.findChild<QDoubleSpinBox *>("dt");
    auto *save = dialog.findChild<QDoubleSpinBox *>("saveInterval");
    auto *method = dialog.findChild<QComboBox *>("integrationMethod");
    QVERIFY(pages && dt && save && method);
    dt->setValue(0.5);

    QTimer::singleShot(0, &dialog, []() {
        if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            prompt->button(QMessageBox::Cancel)->click();
    });
    pages->setCurrentRow(1);
    QCOMPARE(pages->currentRow(), 0);
    QCOMPARE(dt->value(), 0.5);
    QCOMPARE(document.document().simulationSettings(), original);

    QTimer::singleShot(0, &dialog, []() {
        if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            prompt->button(QMessageBox::Discard)->click();
    });
    pages->setCurrentRow(1);
    QCOMPARE(pages->currentRow(), 1);
    QCOMPARE(document.document().simulationSettings(), original);
    pages->setCurrentRow(0);
    QCOMPARE(dt->value(), original.dt());

    dt->setValue(0.5);
    save->setValue(0.75);
    QTimer::singleShot(0, &dialog, []() {
        if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            prompt->button(QMessageBox::Apply)->click();
    });
    pages->setCurrentRow(1);
    QCOMPARE(pages->currentRow(), 0);
    QVERIFY(!dialog.findChild<QLabel *>("settingsError")->isHidden());
    QCOMPARE(document.document().simulationSettings(), original);

    dt->setValue(0.5);
    save->setValue(1.0);
    QTimer::singleShot(0, &dialog, []() {
        if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            prompt->button(QMessageBox::Apply)->click();
    });
    pages->setCurrentRow(1);
    QCOMPARE(pages->currentRow(), 1);
    QCOMPARE(document.document().simulationSettings().dt(), 0.5);
    QCOMPARE(document.document().simulationSettings().saveInterval(), 1.0);

    method->setCurrentIndex(1);
    QTimer::singleShot(0, &dialog, []() {
        if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            prompt->button(QMessageBox::Apply)->click();
    });
    pages->setCurrentRow(0);
    QCOMPARE(pages->currentRow(), 0);
    QCOMPARE(document.document().simulationSettings().integrationMethod(), IntegrationMethod::RungeKutta4);
    QCOMPARE(document.document().simulationSettings().dt(), 0.5);
}

void TestSimulationController::settingsUndoRedo()
{
    DocumentController document;
    const SimulationSettings original = document.document().simulationSettings();
    const SimulationSettings custom {2.0, 4.0, 0.5, 1.0, IntegrationMethod::RungeKutta4, "Year"};
    QVERIFY(document.setSimulationSettings(custom));
    QCOMPARE(document.document().simulationSettings(), custom);
    QCOMPARE(document.simulationRevision(), quint64(1));
    QCOMPARE(document.compilationRevision(), quint64(1));
    document.undoStack().undo();
    QCOMPARE(document.document().simulationSettings(), original);
    QCOMPARE(document.simulationRevision(), quint64(2));
    QCOMPARE(document.compilationRevision(), quint64(2));
    document.undoStack().redo();
    QCOMPARE(document.document().simulationSettings(), custom);
    QCOMPARE(document.simulationRevision(), quint64(3));
    QCOMPARE(document.compilationRevision(), quint64(3));
    const int commands = document.undoStack().count();
    QVERIFY(!document.setSimulationSettings({0.0, 1.0, 0.0, 0.0}));
    QCOMPARE(document.document().simulationSettings(), custom);
    QCOMPARE(document.simulationRevision(), quint64(3));
    QCOMPARE(document.compilationRevision(), quint64(3));
    QCOMPARE(document.undoStack().count(), commands);
}

void TestSimulationController::simulationRangeUndoRedo()
{
    DocumentController document;
    const EntityId rate = document.createVariable(ElementKind::Variable, QPointF());
    document.setEquation(rate, "2");
    const quint64 simulationRevision = document.simulationRevision();
    const quint64 compilationRevision = document.compilationRevision();
    const SimulationRange range {0.0, 10.0, 0.5};
    QVERIFY(document.setSimulationRange(rate, range));
    const auto *model = static_cast<const ModelElement *>(document.document().find(rate));
    QVERIFY(model->simulationRange());
    QCOMPARE(*model->simulationRange(), range);
    QCOMPARE(document.simulationRevision(), simulationRevision);
    QCOMPARE(document.compilationRevision(), compilationRevision);
    document.undoStack().undo();
    QVERIFY(!model->simulationRange());
    document.undoStack().redo();
    QVERIFY(model->simulationRange());
    QCOMPARE(*model->simulationRange(), range);
    QVERIFY(!document.setSimulationRange(rate, SimulationRange {0.0, 10.0, 0.0}));
}

void TestSimulationController::namedRunsAndOverwrite()
{
    DocumentController document;
    createModel(document);
    SimulationController controller(&document);
    QSignalSpy terminated(&controller, &SimulationController::runTerminated);

    QVERIFY(controller.start("equilib"));
    waitCompleted(controller);
    QCOMPARE(terminated.count(), 1);
    QCOMPARE(controller.runs().size(), 1);
    QCOMPARE(controller.lastRunName(), QStringLiteral("equilib"));
    QCOMPARE(controller.lastRun()->status(), SimulationRunStatus::Completed);
    const SimulationRun equilibrium = controller.runs().front();
    QVERIFY(!equilibrium.series("stock").isEmpty());
    QCOMPARE(equilibrium.series("stock"), (QVector<double> {0.0, 1.0, 2.0}));
    QVERIFY(controller.isRunLoaded(equilibrium.id()));

    QVERIFY(controller.start("growth"));
    waitCompleted(controller);
    QCOMPARE(controller.runs().size(), 2);
    QCOMPARE(controller.runs().front().name(), QStringLiteral("growth"));
    QVERIFY(controller.isRunLoaded(controller.runs().front().id()));
    QVERIFY(controller.isRunLoaded(equilibrium.id()));

    QSignalSpy errors(&controller, &SimulationController::errorOccurred);
    QVERIFY(!controller.start("equilib"));
    QCOMPARE(errors.count(), 1);
    QCOMPARE(controller.runs().size(), 2);

    const RunId oldId = equilibrium.id();
    QVERIFY(controller.start("equilib", true));
    waitCompleted(controller);
    QCOMPARE(controller.runs().size(), 2);
    const QVector<SimulationRun> runs = controller.runs();
    const auto replaced = std::find_if(runs.begin(), runs.end(), [](const SimulationRun &run) {
        return run.name() == "equilib";
    });
    QVERIFY(replaced != runs.end());
    QVERIFY(replaced->id() != oldId);
    QVERIFY(replaced->id() > oldId);
    QVERIFY(controller.isRunLoaded(replaced->id()));
    QVERIFY(!equilibrium.series("stock").isEmpty());
    QCOMPARE(equilibrium.series("stock"), (QVector<double> {0.0, 1.0, 2.0}));
}

void TestSimulationController::scalarLiteralPlanReuse()
{
    Document model;
    const EntityId initial = model.createVariable(ElementKind::Variable);
    const EntityId rate = model.createVariable(ElementKind::Variable);
    const EntityId stock = model.createVariable(ElementKind::Stock);
    const EntityId cloud = model.createCloud();
    const EntityId flow = model.createFlow(cloud, stock);
    model.rename(initial, "start_value");
    model.rename(rate, "rate");
    model.rename(stock, "stock");
    model.setEquation(initial, "2");
    model.setEquation(rate, "3");
    model.setInitialEquation(stock, "start_value");
    model.setEquation(flow, "rate");
    model.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    DocumentController document;
    document.replaceDocument(std::move(model));
    const quint64 originalCompilationRevision = document.compilationRevision();
    const quint64 originalSimulationRevision = document.simulationRevision();
    SimulationController controller(&document);

    QVERIFY(controller.start("first"));
    waitCompleted(controller);
    QCOMPARE(controller.compilationCount(), quint64(1));
    const SimulationRun original = controller.runs().front();
    QCOMPARE(original.series("stock"), (QVector<double> {2.0, 5.0, 8.0}));
    QVERIFY(controller.start("repeat"));
    waitCompleted(controller);
    QCOMPARE(controller.compilationCount(), quint64(1));

    QVERIFY(document.setScalarLiteralValue(initial, 3.0));
    QVERIFY(document.setScalarLiteralValue(rate, 4.0));
    QCOMPARE(document.compilationRevision(), originalCompilationRevision);
    QCOMPARE(document.simulationRevision(), originalSimulationRevision + 2);
    QVERIFY(controller.isOutdated(original));
    QVERIFY(!document.setScalarLiteralValue(stock, 10.0));
    QVERIFY(!document.setScalarLiteralValue(rate, std::numeric_limits<double>::infinity()));
    QVERIFY(controller.start("changed"));
    waitCompleted(controller);
    QCOMPARE(controller.compilationCount(), quint64(1));
    const SimulationRun changed = controller.runs().front();
    QCOMPARE(changed.series("stock"), (QVector<double> {3.0, 7.0, 11.0}));
    QCOMPARE(changed.scalarLiteralValue("rate").value_or(0.0), 4.0);
    QCOMPARE(original.series("stock"), (QVector<double> {2.0, 5.0, 8.0}));
    QCOMPARE(original.scalarLiteralValue("rate").value_or(0.0), 3.0);
    document.undoStack().undo();
    QCOMPARE(document.compilationRevision(), originalCompilationRevision);
    QCOMPARE(document.document().findByName("rate")->equation(), QStringLiteral("3"));
    document.undoStack().redo();
    QCOMPARE(document.compilationRevision(), originalCompilationRevision);
    QCOMPARE(document.document().findByName("rate")->equation(), QStringLiteral("4"));

    document.setEquation(flow, "rate * 2");
    QCOMPARE(document.compilationRevision(), originalCompilationRevision + 1);
    QVERIFY(controller.start("structural"));
    waitCompleted(controller);
    QCOMPARE(controller.compilationCount(), quint64(2));
    QCOMPARE(controller.lastRun()->series("stock"), (QVector<double> {3.0, 11.0, 19.0}));
    document.undoStack().undo();
    QCOMPARE(document.compilationRevision(), originalCompilationRevision + 2);
    QVERIFY(controller.start("undone"));
    waitCompleted(controller);
    QCOMPARE(controller.compilationCount(), quint64(3));
    QCOMPARE(controller.lastRun()->series("stock"), changed.series("stock"));
}

void TestSimulationController::revisionsAndReset()
{
    DocumentController document;
    createModel(document);
    SimulationController controller(&document);
    controller.start("initial");
    waitCompleted(controller);
    const SimulationRun run = controller.runs().front();
    QVERIFY(!controller.isOutdated(run));

    const EntityId stock = document.document().findByName("Stock")->id();
    document.moveElements({{stock, QPointF(50.0, 50.0)}});
    document.setFontStyle(stock, QFont("Arial", 18));
    document.setComment(stock, "Documentation only");
    QVERIFY(!controller.isOutdated(run));

    document.setEquation(document.document().findByName("Flow1")->id(), "2");
    QVERIFY(controller.isOutdated(run));
    QCOMPARE(run.series("stock"), (QVector<double> {0.0, 1.0, 2.0}));
    document.undoStack().undo();
    QVERIFY(controller.isOutdated(run));

    document.setUnit(stock, "rabbit");
    QVERIFY(controller.isOutdated(run));
    QCOMPARE(variable(run, "stock").unit(), QString());

    document.replaceDocument(Document());
    QCOMPARE(controller.status(), SimulationSessionStatus::Idle);
    QVERIFY(controller.runs().isEmpty());
    QVERIFY(!controller.lastRun());
}

void TestSimulationController::compilationFailure()
{
    DocumentController document;
    SimulationController controller(&document);
    QSignalSpy errors(&controller, &SimulationController::errorOccurred);
    QVERIFY(!controller.start("  "));
    QCOMPARE(errors.count(), 1);

    document.createVariable(ElementKind::Stock, QPointF());
    QSignalSpy failures(&controller, &SimulationController::compilationFailed);
    QVERIFY(!controller.start("invalid"));
    QCOMPARE(controller.status(), SimulationSessionStatus::Failed);
    QCOMPARE(failures.count(), 1);
    QVERIFY(controller.runs().isEmpty());
    QVERIFY(!controller.isBusy());
}

void TestSimulationController::stockDiagnosticSourceMapping()
{
    Document model;
    const EntityId variable = model.createVariable(ElementKind::Variable);
    model.rename(variable, "Variable1");
    model.setEquation(variable, "144");
    const EntityId stock = model.createVariable(ElementKind::Stock);
    model.rename(stock, "Stock1");
    const EntityId cloud = model.createCloud();
    const EntityId flow = model.createFlow(cloud, stock);
    model.setEquation(flow, "Variable1*Stock1");
    DocumentController document;
    document.replaceDocument(std::move(model));
    SimulationController controller(&document);
    QSignalSpy failures(&controller, &SimulationController::compilationFailed);
    QVERIFY(!controller.start("invalid"));
    QCOMPARE(failures.count(), 1);
    const QVector<ModelIssue> issues = qvariant_cast<QVector<ModelIssue>>(failures.first().first());
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues.front().entityId, stock);
    QCOMPARE(issues.front().code, QStringLiteral("missing-stock-initial-formula"));
    QCOMPARE(issues.front().message, QStringLiteral("Stock has no initial value formula."));
}

void TestSimulationController::externalData()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath("input.csv"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray content("Time,0,1\nData,3,5\n");
    QCOMPARE(file.write(content), content.size());
    file.close();

    Document model;
    const EntityId input = model.createVariable(ElementKind::Data);
    model.rename(input, "input");
    model.setEquation(input, "GET_DIRECT_DATA('input.csv', '', '1', 'B2')");
    model.setSimulationSettings({0.0, 1.0, 1.0, 1.0});
    DocumentController document;
    document.replaceDocument(std::move(model));
    SimulationController controller(&document);
    QVERIFY(controller.start("external", false, directory.path()));
    waitCompleted(controller);
    QCOMPARE(controller.lastRun()->series("input"), (QVector<double> {3.0, 5.0}));
}

void TestSimulationController::cancellation()
{
    DocumentController document;
    createModel(document, 100000.0);
    SimulationController controller(&document);
    QVERIFY(controller.start("long"));
    QVERIFY(!controller.start("second"));
    controller.cancel();
    QTRY_COMPARE(controller.status(), SimulationSessionStatus::Cancelled);
    QTRY_VERIFY(!controller.isBusy());
    QVERIFY(controller.lastRun());
    QCOMPARE(controller.lastRun()->status(), SimulationRunStatus::Cancelled);
    QVERIFY(controller.lastRun()->times().size() < 100001);
    QVERIFY(controller.runs().isEmpty());
}

void TestSimulationController::missingValuePresentation()
{
    Document document;
    const EntityId variable = document.createVariable(ElementKind::Variable);
    document.rename(variable, "variable");
    document.setEquation(variable, "if_then_else(Time = 1, :NA:, Time)");
    document.setSimulationSettings({0.0, 2.0, 1.0, 1.0});
    const SimulationCompileResult compiled = compileSimulation(document);
    QVERIFY(compiled.plan);
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    QCOMPARE(run.status(), SimulationRunStatus::Completed);

    SimulationTableModel table;
    table.setRuns({run}, QStringLiteral("variable"));
    QCOMPARE(table.data(table.index(1, 1)).toString(), QString(QChar(0x2014)));
    TimeSeriesChartWidget chart;
    chart.setRuns({run}, QStringLiteral("variable"));
    QCOMPARE(chart.chart()->series().size(), 1);
    const auto *series = qobject_cast<const QtCharts::QLineSeries *>(chart.chart()->series().front());
    QVERIFY(series);
    QCOMPARE(series->count(), 2);
    QCOMPARE(series->at(0).x(), 0.0);
    QCOMPARE(series->at(1).x(), 2.0);

    document.setEquation(variable, ":NA:");
    const SimulationCompileResult allMissingCompile = compileSimulation(document);
    QVERIFY(allMissingCompile.plan);
    const SimulationRun allMissing = SimulationRunner(*allMissingCompile.plan).run();
    QCOMPARE(allMissing.status(), SimulationRunStatus::Completed);
    chart.setRuns({allMissing}, QStringLiteral("variable"));
    QCOMPARE(chart.chart()->series().size(), 0);
}

void TestSimulationController::resetDuringRun()
{
    DocumentController document;
    createModel(document, 100000.0);
    SimulationController controller(&document);
    QSignalSpy terminated(&controller, &SimulationController::runTerminated);
    QVERIFY(controller.start("long"));
    controller.reset();
    QCOMPARE(controller.status(), SimulationSessionStatus::Idle);
    QVERIFY(controller.runs().isEmpty());
    QVERIFY(!controller.lastRun());
    QCoreApplication::processEvents();
    QCOMPARE(terminated.count(), 0);
}

void TestSimulationController::destructionDuringRun()
{
    auto *document = new DocumentController;
    createModel(*document, 100000.0);
    auto *controller = new SimulationController(document);
    QVERIFY(controller->start("long"));
    delete controller;
    QCoreApplication::processEvents();
    delete document;
    QCoreApplication::processEvents();
}

void TestSimulationController::documentAndControllerDestruction()
{
    auto *document = new DocumentController;
    createModel(*document);
    auto *controller = new SimulationController(document);
    QVERIFY(controller->start("lifetime"));
    waitCompleted(*controller);
    const SimulationRun historical = controller->runs().front();
    auto *results = new SimulationResultsWidget(controller);
    SimulationTableModel independentTable;
    independentTable.setRuns(controller->runs(), QStringLiteral("stock"));
    QCOMPARE(independentTable.rowCount(), 3);

    QPointer<DocumentController> documentGuard = document;
    QPointer<SimulationController> controllerGuard = controller;
    QSignalSpy errors(controller, &SimulationController::errorOccurred);
    delete document;
    QVERIFY(documentGuard.isNull());
    QCOMPARE(controller->status(), SimulationSessionStatus::Idle);
    QVERIFY(controller->isOutdated(historical));
    QCOMPARE(results->findChild<QComboBox *>(QStringLiteral("resultsRunCombo"))->count(), 0);
    QCOMPARE(independentTable.rowCount(), 3);
    QCOMPARE(independentTable.data(independentTable.index(2, 1)).toString(), QStringLiteral("2"));
    QVERIFY(!controller->start("missing-document"));
    QCOMPARE(errors.count(), 1);

    QSignalSpy statusChanges(controller, &SimulationController::statusChanged);
    QSignalSpy namedRunsChanges(controller, &SimulationController::namedRunsChanged);
    delete controller;
    QVERIFY(controllerGuard.isNull());
    QCOMPARE(statusChanges.count(), 0);
    QCOMPARE(namedRunsChanges.count(), 0);
    QCOMPARE(results->findChild<QComboBox *>(QStringLiteral("resultsRunCombo"))->count(), 0);
    delete results;

    auto *remainingDocument = new DocumentController;
    auto *shortLivedController = new SimulationController(remainingDocument);
    auto *remainingResults = new SimulationResultsWidget(shortLivedController);
    QSignalSpy shortStatusChanges(shortLivedController, &SimulationController::statusChanged);
    QSignalSpy shortNamedRunsChanges(shortLivedController, &SimulationController::namedRunsChanged);
    delete shortLivedController;
    QCOMPARE(shortStatusChanges.count(), 0);
    QCOMPARE(shortNamedRunsChanges.count(), 0);
    QCOMPARE(remainingResults->findChild<QComboBox *>(QStringLiteral("resultsRunCombo"))->count(), 0);
    delete remainingResults;
    delete remainingDocument;
}

} // namespace

QObject *createTestSimulationController()
{
    return new TestSimulationController;
}
#include "TestSimulationController.moc"
