#include "MainWindow.h"

#include "AppSettings.h"
#include "AppearanceSettingsPage.h"
#include "DiagramItems.h"
#include "DiagramView.h"
#include "DocumentController.h"
#include "ElementPropertyDialogs.h"
#include "ModelPanel.h"
#include "ConstantsTable.h"
#include "SimulationController.h"
#include "SimulationResultsWidget.h"
#include "SimulationIntegrationPage.h"
#include "SimulationTimeBoundsPage.h"
#include "TimeSeriesChartWidget.h"
#include <io/DocumentFile.h>
#include <io/XmileFile.h>
#include <core/Validation.h>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDialog>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QUrl>

#include <algorithm>

namespace {

ClipboardData clipboard;

QIcon actionIcon(const char *name)
{
    return QIcon(QStringLiteral(":/icons/") + QLatin1String(name) + QStringLiteral(".svg"));
}

QString diagnosticSentence(QString message)
{
    if (!message.isEmpty() && !message.endsWith(QChar('.')) && !message.endsWith(QChar('!'))
        && !message.endsWith(QChar('?')))
        message.append(QChar('.'));
    return message;
}

bool isDocumentFileDrop(const QMimeData *mime)
{
    if (!mime->hasUrls() || mime->urls().size() != 1)
        return false;
    const QUrl url = mime->urls().front();
    if (!url.isLocalFile())
        return false;
    const QString suffix = QFileInfo(url.toLocalFile()).suffix();
    return suffix.compare(QStringLiteral("qds"), Qt::CaseInsensitive) == 0
        || suffix.compare(QStringLiteral("xmile"), Qt::CaseInsensitive) == 0
        || suffix.compare(QStringLiteral("xml"), Qt::CaseInsensitive) == 0
        || suffix.compare(QStringLiteral("mdl"), Qt::CaseInsensitive) == 0;
}

}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_controller(new DocumentController(this))
    , m_simulation(new SimulationController(m_controller, this))
    , m_scene(new DiagramScene(m_controller, this))
    , m_view(new DiagramView(m_scene, this))
{
    Q_INIT_RESOURCE(icons);
    setAcceptDrops(true);
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
    setCentralWidget(m_view);
    connect(m_view, &DiagramView::fileOpenRequested, this, [this](const QString &fileName) {
        if (maybeSave())
            openFile(fileName);
    });
    createActions();
    createDockWidgets();
    applyAppearanceSettings(loadAppearanceSettings());

    connect(&m_controller->undoStack(), &QUndoStack::cleanChanged, this, [this](bool clean) {
        setDirty(!clean);
    });
    connect(&m_controller->undoStack(), &QUndoStack::canUndoChanged, this, [this](bool) {
        updateEditingControls();
    });
    connect(&m_controller->undoStack(), &QUndoStack::canRedoChanged, this, [this](bool) {
        updateEditingControls();
    });
    connect(m_controller, &DocumentController::documentChanged, this, &MainWindow::refreshValidation);
    connect(m_simulation, &SimulationController::statusChanged, this,
        [this](SimulationSessionStatus status) {
            QString text;
            switch (status) {
            case SimulationSessionStatus::Idle: text = tr("Ready"); break;
            case SimulationSessionStatus::Compiling: text = tr("Compiling"); break;
            case SimulationSessionStatus::Running: text = tr("Running"); break;
            case SimulationSessionStatus::Cancelling: text = tr("Cancelling"); break;
            case SimulationSessionStatus::Completed: text = tr("Completed"); break;
            case SimulationSessionStatus::Cancelled: text = tr("Cancelled"); break;
            case SimulationSessionStatus::Failed: text = tr("Failed"); break;
            }
            statusBar()->showMessage(text, 5000);
        });
    connect(m_simulation, &SimulationController::busyChanged, this, [this](bool busy) {
        if (busy)
            setEditingLocked(true);
        updateSimulationControls();
    });
    connect(m_simulation, &SimulationController::runTerminated, this,
        [this](const std::shared_ptr<const qds::core::SimulationRun> &run) {
            if (run->status() == qds::core::SimulationRunStatus::Completed) {
                statusBar()->showMessage(tr("Completed %1: %2 samples")
                    .arg(m_simulation->lastRunName()).arg(run->times().size()), 10000);
            }
        });
    connect(m_simulation, &SimulationController::compilationFailed, this, &MainWindow::showCompilationIssues);
    connect(m_simulation, &SimulationController::errorOccurred, this, [this](const QString &message) {
        statusBar()->showMessage(message, 10000);
    });
    connect(m_scene, &DiagramScene::editingFinished, this, [this]() {
        const DiagramScene::Tool tool = m_scene->tool();
        if (tool == DiagramScene::Tool::AddFlow || tool == DiagramScene::Tool::Connect
            || tool == DiagramScene::Tool::AddVariable || tool == DiagramScene::Tool::AddStock)
            return;
        setTool(DiagramScene::Tool::Select);
        m_selectAction->setChecked(true);
    });
    connect(m_scene, &DiagramScene::formulaEditorRequested, this, &MainWindow::editFormula);
    connect(m_scene, &DiagramScene::displayPropertiesRequested, this, &MainWindow::editDisplayProperties);
    connect(m_scene, &DiagramScene::editingLockRequested, this, &MainWindow::setEditingLocked);
    connect(m_scene, &QGraphicsScene::selectionChanged, this, &MainWindow::updateSelectionLinks);

    QSettings settings;
    const QStringList recent = settings.value(QStringLiteral("recentFiles")).toStringList();
    for (int index = recent.size() - 1; index >= 0; --index)
        m_recentFiles.add(recent[index]);
    updateRecentFiles();
    m_autoSaveTimer = new QTimer(this);
    connect(m_autoSaveTimer, &QTimer::timeout, this, &MainWindow::autoSave);
    m_autoSaveTimer->start(10000);

    setCurrentFile(QString(), nextUntitledTitle());
    statusBar()->showMessage(tr("Drag elements with Select; zoom with the mouse wheel"), 5000);
    m_cursorPosition = new QLabel(this);
    m_cursorPosition->setObjectName(QStringLiteral("cursorPosition"));
    statusBar()->addPermanentWidget(m_cursorPosition);
    connect(m_view, &DiagramView::cursorScenePositionChanged, this, [this](const QPointF &position) {
        m_cursorScenePosition = position;
        updateCursorStatus();
    });
    connect(m_view, &DiagramView::viewportChanged, this, &MainWindow::updateCursorStatus);
    connect(m_view->horizontalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::updateCursorStatus);
    connect(m_view->verticalScrollBar(), &QScrollBar::valueChanged, this, &MainWindow::updateCursorStatus);
    updateCursorStatus();
    resize(1200, 800);
    restoreWindowLayout();
}

MainWindow::~MainWindow()
{
    if (m_controller) {
        disconnect(&m_controller->undoStack(), nullptr, this, nullptr);
        disconnect(m_controller, nullptr, this, nullptr);
    }
    if (m_simulation) {
        disconnect(m_simulation, nullptr, this, nullptr);
        m_simulation->reset();
    }
}

bool MainWindow::openFile(const QString &fileName)
{
    if (m_editingLocked)
        return false;
    qds::core::Document document;
    qds::io::Workspace workspace;
    QString error;
    bool nativeFormat = false;
    if (!qds::io::DocumentFile::open(fileName, document, workspace, &error, &nativeFormat)) {
        QMessageBox::warning(this, tr("Open failed"), error);
        return false;
    }

    m_controller->replaceDocument(std::move(document));
    setCurrentFile(nativeFormat ? fileName : QString(), QFileInfo(fileName).completeBaseName());
    setDirty(!nativeFormat);
    m_recentFiles.add(fileName);
    updateRecentFiles();
    QFile::remove(recoveryFileName());
    applyWorkspace(workspace);
    updateCursorStatus();
    return true;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (maybeSave()) {
        saveWindowLayout();
        m_simulation->reset();
        if (!m_dirty)
            QFile::remove(recoveryFileName());
        event->accept();
    } else {
        event->ignore();
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (!m_editingLocked && isDocumentFileDrop(event->mimeData()))
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (m_editingLocked || !isDocumentFileDrop(event->mimeData()))
        return;
    if (maybeSave())
        openFile(event->mimeData()->urls().front().toLocalFile());
    event->acceptProposedAction();
}

QAction *MainWindow::addToolAction(QActionGroup *toolGroup, QMenu *editMenu, QToolBar *editToolBar,
    const QString &text, DiagramScene::Tool tool, const char *iconName)
{
    QAction *action = new QAction(actionIcon(iconName), text, this);
    action->setCheckable(true);
    toolGroup->addAction(action);
    editMenu->addAction(action);
    editToolBar->addAction(action);
    if (tool != DiagramScene::Tool::Select)
        m_creationToolActions.push_back(action);
    connect(action, &QAction::triggered, this, [this, tool]() {
        setTool(tool);
    });
    return action;
}

void MainWindow::addAlignAction(QMenu *editMenu, const QString &text, Qt::Alignment alignment, const char *iconName)
{
    QAction *action = new QAction(actionIcon(iconName), text, this);
    connect(action, &QAction::triggered, this, [this, alignment]() {
        m_scene->alignSelected(alignment);
    });
    editMenu->addAction(action);
    m_editingActions.push_back(action);
}

void MainWindow::addViewAction(QMenu *viewMenu, const QString &text, const QKeySequence &shortcut,
    void (DiagramView::*method)(), const char *iconName)
{
    QAction *action = new QAction(actionIcon(iconName), text, this);
    action->setShortcut(shortcut);
    connect(action, &QAction::triggered, m_view, method);
    viewMenu->addAction(action);
}

void MainWindow::addRouteMode(QMenu *routeMenu, const QString &text, qds::core::RouteMode mode, const char *iconName)
{
    QAction *action = new QAction(actionIcon(iconName), text, this);
    connect(action, &QAction::triggered, this, [this, mode]() {
        m_scene->setSelectedRouteMode(mode);
    });
    routeMenu->addAction(action);
    m_editingActions.push_back(action);
}

void MainWindow::createActions()
{
    QMenu *fileMenu = menuBar()->addMenu(tr("&File"));
    QToolBar *fileToolBar = addToolBar(tr("File"));
    fileToolBar->setObjectName(QStringLiteral("fileToolBar"));

    QAction *newAction = new QAction(actionIcon("new"), tr("&New"), this);
    newAction->setObjectName(QStringLiteral("newAction"));
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, &MainWindow::newFile);
    fileMenu->addAction(newAction);
    fileToolBar->addAction(newAction);
    m_editingActions.push_back(newAction);

    QAction *openAction = new QAction(actionIcon("open"), tr("&Open..."), this);
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::open);
    fileMenu->addAction(openAction);
    fileToolBar->addAction(openAction);
    m_editingActions.push_back(openAction);
    m_recentMenu = fileMenu->addMenu(actionIcon("open"), tr("Recent files"));

    QAction *saveAction = new QAction(actionIcon("save"), tr("&Save"), this);
    saveAction->setShortcut(QKeySequence::Save);
    connect(saveAction, &QAction::triggered, this, [this]() {
        save();
    });
    fileMenu->addAction(saveAction);
    fileToolBar->addAction(saveAction);

    QAction *saveAsAction = new QAction(actionIcon("save-as"), tr("Save &As..."), this);
    saveAsAction->setObjectName(QStringLiteral("saveAsAction"));
    saveAsAction->setShortcut(QKeySequence::SaveAs);
    connect(saveAsAction, &QAction::triggered, this, [this]() {
        saveAs();
    });
    fileMenu->addAction(saveAsAction);

    QAction *exportAction = new QAction(tr("Export XMILE..."), this);
    connect(exportAction, &QAction::triggered, this, &MainWindow::exportXmile);
    fileMenu->addAction(exportAction);
    QAction *exportPngAction = new QAction(tr("Export PNG..."), this);
    exportPngAction->setObjectName(QStringLiteral("exportPngAction"));
    connect(exportPngAction, &QAction::triggered, this, [this]() {
        exportPng();
    });
    fileMenu->addAction(exportPngAction);

    fileMenu->addSeparator();
    QAction *exitAction = new QAction(actionIcon("exit"), tr("E&xit"), this);
    exitAction->setShortcut(QKeySequence::Quit);
    connect(exitAction, &QAction::triggered, this, &QWidget::close);
    fileMenu->addAction(exitAction);

    QMenu *editMenu = menuBar()->addMenu(tr("&Edit"));
    QToolBar *editToolBar = addToolBar(tr("Edit"));
    editToolBar->setObjectName(QStringLiteral("editToolBar"));
    QAction *undoAction = m_controller->undoStack().createUndoAction(this, tr("&Undo"));
    undoAction->setObjectName(QStringLiteral("undoAction"));
    undoAction->setIcon(actionIcon("undo"));
    undoAction->setShortcut(QKeySequence::Undo);
    QAction *redoAction = m_controller->undoStack().createRedoAction(this, tr("&Redo"));
    redoAction->setObjectName(QStringLiteral("redoAction"));
    redoAction->setIcon(actionIcon("redo"));
    redoAction->setShortcut(QKeySequence::Redo);
    editMenu->addAction(undoAction);
    editMenu->addAction(redoAction);
    editMenu->addSeparator();
    editToolBar->addAction(undoAction);
    editToolBar->addAction(redoAction);
    m_undoAction = undoAction;
    m_redoAction = redoAction;
    editToolBar->addSeparator();
    QActionGroup *toolGroup = new QActionGroup(this);
    m_lockAction = new QAction(actionIcon("route-lock"), tr("Lock model"), this);
    m_lockAction->setObjectName(QStringLiteral("lockAction"));
    m_lockAction->setCheckable(true);
    connect(m_lockAction, &QAction::toggled, this, &MainWindow::setEditingLocked);
    editMenu->addAction(m_lockAction);
    editToolBar->addAction(m_lockAction);

    m_selectAction = addToolAction(toolGroup, editMenu, editToolBar, tr("Select"), DiagramScene::Tool::Select, "select");
    m_selectAction->setChecked(true);
    m_selectAction->setShortcut(QKeySequence(Qt::Key_Escape));
    QAction *variableAction = addToolAction(toolGroup, editMenu, editToolBar, tr("Variable"), DiagramScene::Tool::AddVariable, "variable");
    variableAction->setShortcut(QKeySequence(Qt::Key_3));
    QAction *stockAction = addToolAction(toolGroup, editMenu, editToolBar, tr("Stock"), DiagramScene::Tool::AddStock, "stock");
    stockAction->setShortcut(QKeySequence(Qt::Key_1));
    QAction *flowAction = addToolAction(toolGroup, editMenu, editToolBar, tr("Flow"), DiagramScene::Tool::AddFlow, "flow");
    flowAction->setShortcut(QKeySequence(Qt::Key_2));
    QAction *connectAction = addToolAction(toolGroup, editMenu, editToolBar, tr("Arrow"), DiagramScene::Tool::Connect, "connect");
    connectAction->setShortcut(QKeySequence(Qt::Key_4));
    QAction *annotationAction = addToolAction(toolGroup, editMenu, editToolBar, tr("Comment"), DiagramScene::Tool::AddComment, "annotation");
    annotationAction->setShortcut(QKeySequence(Qt::Key_8));

    QAction *formulaAction = new QAction(tr("Formula editor..."), this);
    formulaAction->setObjectName(QStringLiteral("formulaEditorAction"));
    formulaAction->setEnabled(false);
    editMenu->addAction(formulaAction);
    m_editingActions.push_back(formulaAction);
    QAction *displayAction = new QAction(tr("Display properties..."), this);
    displayAction->setObjectName(QStringLiteral("displayPropertiesAction"));
    displayAction->setEnabled(false);
    editMenu->addAction(displayAction);
    m_editingActions.push_back(displayAction);
    connect(formulaAction, &QAction::triggered, this, [this]() {
        if (const qds::core::ModelElement *element = m_scene->selectedModelElement())
            editFormula(element->id());
    });
    connect(displayAction, &QAction::triggered, this, [this]() {
        const QVector<qds::core::EntityId> selection = m_scene->selectedElementIds();
        if (selection.size() == 1 && !dynamic_cast<RoutedItem *>(m_scene->item(selection.front())))
            editDisplayProperties(selection.front());
    });
    connect(m_scene, &QGraphicsScene::selectionChanged, this, [this, formulaAction, displayAction]() {
        const qds::core::ModelElement *element = m_scene->selectedModelElement();
        formulaAction->setEnabled(element != nullptr);
        const QVector<qds::core::EntityId> selection = m_scene->selectedElementIds();
        displayAction->setEnabled(!m_editingLocked && selection.size() == 1
            && !dynamic_cast<RoutedItem *>(m_scene->item(selection.front())));
    });

    editToolBar->addSeparator();
    QAction *deleteAction = new QAction(actionIcon("delete"), tr("Delete"), this);
    deleteAction->setShortcut(QKeySequence(Qt::Key_Delete));
    connect(deleteAction, &QAction::triggered, m_scene, &DiagramScene::removeSelected);
    editMenu->addSeparator();
    editMenu->addAction(deleteAction);
    editToolBar->addAction(deleteAction);
    m_editingActions.push_back(deleteAction);

    QAction *selectAllAction = new QAction(actionIcon("select-all"), tr("Select all"), this);
    selectAllAction->setShortcut(QKeySequence::SelectAll);
    connect(selectAllAction, &QAction::triggered, m_scene, &DiagramScene::selectAllItems);
    editMenu->addAction(selectAllAction);

    auto copySelection = [this]() {
        clipboard = m_controller->copyElements(m_scene->selectedElementIds());
    };
    auto pasteSelection = [this]() {
        const auto ids = m_controller->pasteClipboard(clipboard, QPointF(20.0, 20.0));
        m_scene->clearSelection();
        for (qds::core::EntityId id : ids) {
            if (DiagramItem *item = m_scene->item(id))
                item->setSelected(true);
        }
    };
    QAction *copyAction = new QAction(actionIcon("copy"), tr("Copy"), this);
    copyAction->setShortcut(QKeySequence::Copy);
    connect(copyAction, &QAction::triggered, this, copySelection);
    editMenu->addAction(copyAction);
    QAction *copyPngAction = new QAction(tr("Copy as PNG"), this);
    copyPngAction->setObjectName(QStringLiteral("copyPngAction"));
    connect(copyPngAction, &QAction::triggered, this, &MainWindow::copyPng);
    editMenu->addAction(copyPngAction);
    QAction *cutAction = new QAction(actionIcon("cut"), tr("Cut"), this);
    cutAction->setShortcut(QKeySequence::Cut);
    connect(cutAction, &QAction::triggered, this, [this, copySelection]() {
        copySelection();
        m_scene->removeSelected();
    });
    editMenu->addAction(cutAction);
    m_editingActions.push_back(cutAction);
    QAction *pasteAction = new QAction(actionIcon("paste"), tr("Paste"), this);
    pasteAction->setShortcut(QKeySequence::Paste);
    connect(pasteAction, &QAction::triggered, this, pasteSelection);
    editMenu->addAction(pasteAction);
    m_editingActions.push_back(pasteAction);
    QAction *duplicateAction = new QAction(actionIcon("duplicate"), tr("Duplicate"), this);
    duplicateAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
    connect(duplicateAction, &QAction::triggered, this, [this, copySelection, pasteSelection]() {
        copySelection();
        pasteSelection();
    });
    editMenu->addAction(duplicateAction);
    m_editingActions.push_back(duplicateAction);

    addAlignAction(editMenu, tr("Align left"), Qt::AlignLeft, "align-left");
    addAlignAction(editMenu, tr("Align horizontal centers"), Qt::AlignHCenter, "align-hcenter");
    addAlignAction(editMenu, tr("Align right"), Qt::AlignRight, "align-right");
    addAlignAction(editMenu, tr("Align top"), Qt::AlignTop, "align-top");
    addAlignAction(editMenu, tr("Align vertical centers"), Qt::AlignVCenter, "align-vcenter");
    addAlignAction(editMenu, tr("Align bottom"), Qt::AlignBottom, "align-bottom");

    QAction *distributeHorizontal = new QAction(actionIcon("distribute-horizontal"), tr("Distribute horizontally"), this);
    connect(distributeHorizontal, &QAction::triggered, this, [this]() {
        m_scene->distributeSelected(true);
    });
    editMenu->addAction(distributeHorizontal);
    m_editingActions.push_back(distributeHorizontal);
    QAction *distributeVertical = new QAction(actionIcon("distribute-vertical"), tr("Distribute vertically"), this);
    connect(distributeVertical, &QAction::triggered, this, [this]() {
        m_scene->distributeSelected(false);
    });
    editMenu->addAction(distributeVertical);
    m_editingActions.push_back(distributeVertical);

    QMenu *simulationMenu = menuBar()->addMenu(tr("&Simulation"));
    QToolBar *simulationToolBar = addToolBar(tr("Simulation"));
    simulationToolBar->setObjectName(QStringLiteral("simulationToolBar"));
    QLabel *runNameLabel = new QLabel(tr("Run name:"), simulationToolBar);
    simulationToolBar->addWidget(runNameLabel);
    m_runName = new QComboBox(simulationToolBar);
    m_runName->setObjectName(QStringLiteral("runNameCombo"));
    m_runName->setEditable(true);
    m_runName->setInsertPolicy(QComboBox::NoInsert);
    m_runName->addItem(QStringLiteral("Run1"));
    m_runName->setMaximumWidth(180);
    simulationToolBar->addWidget(m_runName);
    m_runAction = new QAction(actionIcon("run"), tr("Run"), this);
    m_runAction->setObjectName(QStringLiteral("runAction"));
    m_runAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
    m_cancelAction = new QAction(actionIcon("cancel"), tr("Cancel"), this);
    m_cancelAction->setObjectName(QStringLiteral("cancelAction"));
    m_cancelAction->setShortcut(QKeySequence(Qt::Key_Escape));
    QAction *graphAction = new QAction(actionIcon("graph"), tr("Graph"), this);
    graphAction->setObjectName(QStringLiteral("graphAction"));
    QAction *causesStripAction = new QAction(actionIcon("causes-strip"), tr("Causes Strip"), this);
    causesStripAction->setObjectName(QStringLiteral("causesStripAction"));
    QAction *runsCompareAction = new QAction(actionIcon("runs-compare"), tr("Runs Compare"), this);
    runsCompareAction->setObjectName(QStringLiteral("runsCompareAction"));
    QAction *tableAction = new QAction(actionIcon("table"), tr("Table"), this);
    tableAction->setObjectName(QStringLiteral("tableAction"));
    connect(runsCompareAction, &QAction::triggered, this, [this]() {
        showSimulationResults(SimulationResultView::RunsCompare);
    });
    connect(graphAction, &QAction::triggered, this, [this]() {
        showSimulationResults(SimulationResultView::Graph);
    });
    connect(causesStripAction, &QAction::triggered, this, [this]() {
        showSimulationResults(SimulationResultView::CausesStrip);
    });
    connect(tableAction, &QAction::triggered, this, [this]() {
        showSimulationResults(SimulationResultView::Table);
    });
    m_simulationSettingsAction = new QAction(actionIcon("simulation-settings"), tr("Simulation settings"), this);
    m_simulationSettingsAction->setObjectName(QStringLiteral("simulationSettingsAction"));
    for (QAction *action : {m_runAction, m_cancelAction, graphAction, causesStripAction, runsCompareAction, tableAction,
             m_simulationSettingsAction}) {
        simulationMenu->addAction(action);
        simulationToolBar->addAction(action);
    }
    simulationMenu->addAction(m_lockAction);
    connect(m_runAction, &QAction::triggered, this, &MainWindow::runSimulation);
    connect(m_runName->lineEdit(), &QLineEdit::returnPressed, this, &MainWindow::runSimulation);
    connect(m_cancelAction, &QAction::triggered, m_simulation, &SimulationController::cancel);
    connect(m_simulationSettingsAction, &QAction::triggered, this, &MainWindow::openSimulationSettings);
    updateSimulationControls();

    QMenu *viewMenu = menuBar()->addMenu(tr("&View"));
    addViewAction(viewMenu, tr("Zoom in"), QKeySequence::ZoomIn, &DiagramView::zoomIn, "zoom-in");
    addViewAction(viewMenu, tr("Zoom out"), QKeySequence::ZoomOut, &DiagramView::zoomOut, "zoom-out");
    addViewAction(viewMenu, tr("Actual size"), QKeySequence(Qt::CTRL | Qt::Key_0), &DiagramView::resetZoom, "zoom-actual");
    addViewAction(viewMenu, tr("Fit all"), QKeySequence(Qt::Key_F), &DiagramView::fitAll, "fit-all");
    addViewAction(viewMenu, tr("Fit selection"), QKeySequence(Qt::SHIFT | Qt::Key_F), &DiagramView::fitSelection, "fit-selection");

    QAction *gridAction = new QAction(actionIcon("grid"), tr("Show grid"), this);
    gridAction->setCheckable(true);
    gridAction->setChecked(true);
    connect(gridAction, &QAction::toggled, m_scene, &DiagramScene::setGridVisible);
    viewMenu->addAction(gridAction);
    QAction *snapAction = new QAction(actionIcon("snap"), tr("Snap to grid"), this);
    snapAction->setCheckable(true);
    snapAction->setChecked(true);
    connect(snapAction, &QAction::toggled, m_scene, &DiagramScene::setSnapEnabled);
    viewMenu->addAction(snapAction);

    QMenu *routeMenu = menuBar()->addMenu(tr("&Routing"));
    addRouteMode(routeMenu, tr("Straight"), qds::core::RouteMode::Straight, "route-straight");
    addRouteMode(routeMenu, tr("Orthogonal"), qds::core::RouteMode::Orthogonal, "route-orthogonal");
    addRouteMode(routeMenu, tr("Bezier"), qds::core::RouteMode::Bezier, "route-bezier");
    QAction *resetRoute = new QAction(actionIcon("route-reset"), tr("Reset automatic route"), this);
    connect(resetRoute, &QAction::triggered, m_scene, &DiagramScene::resetSelectedRoute);
    routeMenu->addAction(resetRoute);
    m_editingActions.push_back(resetRoute);
    QAction *toggleLock = new QAction(actionIcon("route-lock"), tr("Lock/unlock route"), this);
    connect(toggleLock, &QAction::triggered, m_scene, &DiagramScene::toggleSelectedRouteLock);
    routeMenu->addAction(toggleLock);
    m_editingActions.push_back(toggleLock);
    QAction *rerouteAll = new QAction(actionIcon("route-reroute"), tr("Reroute all"), this);
    connect(rerouteAll, &QAction::triggered, m_scene, &DiagramScene::rerouteAll);
    routeMenu->addAction(rerouteAll);
    m_editingActions.push_back(rerouteAll);

    QMenu *toolsMenu = menuBar()->addMenu(tr("&Tools"));
    QAction *settingsAction = new QAction(actionIcon("settings"), tr("Settings..."), this);
    settingsAction->setObjectName(QStringLiteral("appSettingsAction"));
    toolsMenu->addAction(settingsAction);
    connect(settingsAction, &QAction::triggered, this, &MainWindow::openAppSettings);
}

void MainWindow::createDockWidgets()
{
    QDockWidget *modelDock = new QDockWidget(tr("Model"), this);
    modelDock->setObjectName(QStringLiteral("modelDock"));
    ModelPanel *modelPanel = new ModelPanel(m_controller, modelDock);
    modelDock->setWidget(modelPanel);
    addDockWidget(Qt::LeftDockWidgetArea, modelDock);
    connect(modelPanel, &ModelPanel::elementActivated, this, [this](qds::core::EntityId id) {
        if (DiagramItem *item = m_scene->item(id)) {
            m_scene->clearSelection();
            item->setSelected(true);
            m_view->centerOn(item);
        }
    });
    connect(modelPanel, &ModelPanel::elementSelected, this, [this](qds::core::EntityId id) {
        if (DiagramItem *item = m_scene->item(id)) {
            m_scene->clearSelection();
            item->setSelected(true);
        }
        m_simulation->setWorkbenchVariable(id);
        if (m_constantsTable)
            m_constantsTable->selectVariable(id);
    });

    QDockWidget *constantsDock = new QDockWidget(tr("Constants"), this);
    constantsDock->setObjectName(QStringLiteral("constantsDock"));
    m_constantsTable = new ConstantsTable(m_controller, constantsDock);
    constantsDock->setWidget(m_constantsTable);
    connect(m_constantsTable, &ConstantsTable::variableSelected, this, [this](qds::core::EntityId id) {
        if (DiagramItem *item = m_scene->item(id)) {
            m_scene->clearSelection();
            item->setSelected(true);
        }
    });
    addDockWidget(Qt::RightDockWidgetArea, constantsDock);

    QDockWidget *issuesDock = new QDockWidget(tr("Model validation"), this);
    issuesDock->setObjectName(QStringLiteral("issuesDock"));
    m_issueList = new QListWidget(issuesDock);
    issuesDock->setWidget(m_issueList);
    addDockWidget(Qt::BottomDockWidgetArea, issuesDock);
    connect(m_issueList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        const qds::core::EntityId id = item->data(Qt::UserRole).toULongLong();
        if (DiagramItem *variable = m_scene->item(id)) {
            m_scene->clearSelection();
            variable->setSelected(true);
            m_view->centerOn(variable);
        }
    });

    m_resultsDock = new QDockWidget(tr("Run results"), this);
    m_resultsDock->setObjectName(QStringLiteral("resultsDock"));
    m_results = new SimulationResultsWidget(m_simulation, m_resultsDock);
    m_resultsDock->setWidget(m_results);
    addDockWidget(Qt::BottomDockWidgetArea, m_resultsDock);
    m_resultsDock->hide();
    connect(m_simulation, &SimulationController::runTerminated, this,
        [this](const std::shared_ptr<const qds::core::SimulationRun> &run) {
            if (run->status() != qds::core::SimulationRunStatus::Completed)
                return;
            const auto &runs = m_simulation->runs();
            const auto completed = std::find_if(runs.begin(), runs.end(), [this](const SimulationRun &candidate) {
                return candidate.id() == m_simulation->lastRunId();
            });
            if (completed != runs.end() && !m_simulation->isOutdated(*completed)) {
                m_results->showRun(completed->id());
                showSimulationResults(SimulationResultView::Graph);
            }
        });
    connect(m_simulation, &SimulationController::namedRunsChanged, this, [this]() {
        updateRunNameChoices();
        if (m_simulation->runs().isEmpty()) {
            m_runName->setCurrentText(nextAvailableRunName());
            m_resultsDock->hide();
        }
    });
    refreshValidation();
}

void MainWindow::editFormula(qds::core::EntityId id)
{
    if (!dynamic_cast<const qds::core::ModelElement *>(m_controller->document().find(id)))
        return;
    FormulaEditorDialog dialog(m_controller, id, this);
    dialog.setReadOnly(m_editingLocked);
    dialog.exec();
}

void MainWindow::editDisplayProperties(qds::core::EntityId id)
{
    if (m_editingLocked)
        return;
    if (!m_controller->document().find(id) || dynamic_cast<RoutedItem *>(m_scene->item(id)))
        return;
    DisplayPropertiesDialog dialog(m_controller, id, this);
    dialog.exec();
}

void MainWindow::restoreWindowLayout()
{
    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("mainWindow/geometry")).toByteArray());
    restoreState(settings.value(QStringLiteral("mainWindow/state")).toByteArray());
}

void MainWindow::saveWindowLayout()
{
    QSettings settings;
    settings.setValue(QStringLiteral("mainWindow/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("mainWindow/state"), saveState());
}

void MainWindow::updateSelectionLinks()
{
    const QList<QGraphicsItem *> selection = m_scene->selectedItems();
    if (selection.size() != 1)
        return;
    const auto *item = dynamic_cast<const DiagramItem *>(selection.front());
    if (!item || !dynamic_cast<const qds::core::ModelElement *>(m_controller->document().find(item->id())))
        return;
    m_simulation->setWorkbenchVariable(item->id());
    if (m_constantsTable)
        m_constantsTable->selectVariable(item->id());
}

void MainWindow::updateCursorStatus()
{
    const QPointF viewOrigin = m_view->mapToScene(0, 0);
    m_cursorPosition->setText(tr("Cursor: %1, %2  View: %3, %4  Zoom: %5%")
        .arg(QString::number(m_cursorScenePosition.x(), 'f', 1), QString::number(m_cursorScenePosition.y(), 'f', 1),
             QString::number(viewOrigin.x(), 'f', 1), QString::number(viewOrigin.y(), 'f', 1))
        .arg(qRound(m_view->transform().m11() * 100.0)));
}

qds::io::Workspace MainWindow::currentWorkspace() const
{
    qds::io::Workspace workspace;
    workspace.hasViewport = true;
    workspace.zoom = m_view->transform().m11();
    const QPointF center = m_view->mapToScene(m_view->viewport()->rect().center());
    workspace.center = {center.x(), center.y()};
    workspace.hasScrollValues = true;
    workspace.scrollX = m_view->horizontalScrollBar()->value();
    workspace.scrollY = m_view->verticalScrollBar()->value();
    return workspace;
}

void MainWindow::applyWorkspace(const qds::io::Workspace &workspace)
{
    if (workspace.hasViewport) {
        m_view->setTransform(QTransform::fromScale(workspace.zoom, workspace.zoom));
        if (workspace.hasScrollValues) {
            m_view->horizontalScrollBar()->setValue(workspace.scrollX);
            m_view->verticalScrollBar()->setValue(workspace.scrollY);
        } else {
            m_view->centerOn(QPointF(workspace.center.x, workspace.center.y));
        }
    } else if (!m_scene->items().isEmpty()) {
        m_view->centerOn(m_scene->itemsBoundingRect().center());
    }
}

void MainWindow::runSimulation()
{
    const QString name = m_runName->currentText().trimmed();
    const bool overwrite = m_simulation->hasRunName(name);
    if (overwrite) {
        const auto choice = QMessageBox::question(this, tr("Overwrite run"),
            tr("Run '%1' already exists. Overwrite its dataset?").arg(name));
        if (choice != QMessageBox::Yes)
            return;
    }
    m_simulation->start(name, overwrite,
        m_fileName.isEmpty() ? QString() : QFileInfo(m_fileName).absolutePath());
}

void MainWindow::showSimulationResults(SimulationResultView view)
{
    if (!m_resultsDock || !m_results)
        return;
    const QList<QGraphicsItem *> selection = m_scene->selectedItems();
    if (selection.size() == 1) {
        const auto *item = dynamic_cast<const DiagramItem *>(selection.front());
        if (item && dynamic_cast<const qds::core::ModelElement *>(m_controller->document().find(item->id())))
            m_simulation->setWorkbenchVariable(item->id());
    }
    m_resultsDock->show();
    if (view == SimulationResultView::Graph)
        m_results->showGraph();
    else if (view == SimulationResultView::Table)
        m_results->showTable();
    else if (view == SimulationResultView::CausesStrip)
        m_results->showCausesStrip();
    else
        m_results->showRunsCompare();
}

void MainWindow::openSimulationSettings()
{
    if (m_editingLocked)
        return;
    SettingsDialog dialog(this);
    dialog.setWindowTitle(tr("Simulation settings"));
    dialog.addPage(new SimulationTimeBoundsPage(m_controller));
    dialog.addPage(new SimulationIntegrationPage(m_controller));
    connect(&dialog, &SettingsDialog::aboutToApplyPages, &dialog, [controller = m_controller]() {
        controller->undoStack().beginMacro(QObject::tr("Edit simulation settings"));
    });
    connect(&dialog, &SettingsDialog::pagesApplied, &dialog, [controller = m_controller](bool) {
        controller->undoStack().endMacro();
    });
    dialog.exec();
}

void MainWindow::openAppSettings()
{
    SettingsDialog dialog(this);
    auto *appearance = new AppearanceSettingsPage;
    connect(appearance, &AppearanceSettingsPage::applied, this, &MainWindow::applyAppearanceSettings);
    dialog.addPage(appearance);
    dialog.exec();
}

void MainWindow::applyAppearanceSettings(const AppearanceSettings &settings)
{
    QFont font(settings.fontFamily);
    font.setPixelSize(settings.fontPixelSize);
    QApplication::setFont(font);
    for (QDockWidget *dock : findChildren<QDockWidget *>())
        dock->setFont(font);
    for (QToolBar *toolBar : findChildren<QToolBar *>())
        toolBar->setIconSize(settings.iconSize());
    for (TimeSeriesChartWidget *chart : findChildren<TimeSeriesChartWidget *>())
        chart->refreshAppearance();
    m_scene->refreshAppearance();
}

void MainWindow::updateSimulationControls()
{
    const bool busy = m_simulation->isBusy();
    if (m_runAction)
        m_runAction->setEnabled(!busy);
    if (m_cancelAction)
        m_cancelAction->setEnabled(busy);
    updateEditingControls();
}

void MainWindow::setEditingLocked(bool locked)
{
    if (!locked && m_simulation->isBusy()) {
        updateEditingControls();
        return;
    }
    m_editingLocked = locked;
    m_scene->setEditingLocked(locked);
    updateEditingControls();
}

void MainWindow::updateEditingControls()
{
    for (QAction *action : m_editingActions)
        action->setEnabled(!m_editingLocked);
    for (QAction *action : m_creationToolActions)
        action->setEnabled(!m_editingLocked);
    if (m_undoAction)
        m_undoAction->setEnabled(!m_editingLocked && m_controller->undoStack().canUndo());
    if (m_redoAction)
        m_redoAction->setEnabled(!m_editingLocked && m_controller->undoStack().canRedo());
    if (m_simulationSettingsAction)
        m_simulationSettingsAction->setEnabled(!m_editingLocked);
    if (m_recentMenu)
        m_recentMenu->setEnabled(!m_editingLocked && !m_recentFiles.files().isEmpty());
    if (QAction *formula = findChild<QAction *>(QStringLiteral("formulaEditorAction")))
        formula->setEnabled(m_scene->selectedModelElement() != nullptr);
    const QVector<qds::core::EntityId> selection = m_scene->selectedElementIds();
    if (QAction *display = findChild<QAction *>(QStringLiteral("displayPropertiesAction"))) {
        display->setEnabled(!m_editingLocked && selection.size() == 1
            && !dynamic_cast<RoutedItem *>(m_scene->item(selection.front())));
    }
    if (m_lockAction) {
        const QSignalBlocker blocker(m_lockAction);
        m_lockAction->setChecked(m_editingLocked);
        m_lockAction->setText(m_editingLocked ? tr("Unlock model") : tr("Lock model"));
        m_lockAction->setEnabled(!m_simulation->isBusy());
    }
}

void MainWindow::updateRunNameChoices()
{
    const QString current = m_runName->currentText();
    const QSignalBlocker blocker(m_runName);
    m_runName->clear();
    for (const SimulationRun &run : m_simulation->runs())
        m_runName->addItem(run.name());
    m_runName->setCurrentText(current);
}

QString MainWindow::nextAvailableRunName() const
{
    int number = 1;
    while (m_simulation->hasRunName(QStringLiteral("Run%1").arg(number)))
        ++number;
    return QStringLiteral("Run%1").arg(number);
}

void MainWindow::showCompilationIssues(const QVector<qds::core::ModelIssue> &issues)
{
    if (!m_issueList)
        return;
    m_issueList->clear();
    for (const qds::core::ModelIssue &issue : issues) {
        const auto *element = dynamic_cast<const qds::core::ModelElement *>(m_controller->document().find(issue.entityId));
        const QString name = element ? element->displayName() : tr("Model");
        auto *item = new QListWidgetItem(tr("%1: %2").arg(name, diagnosticSentence(issue.message)), m_issueList);
        item->setData(Qt::UserRole, static_cast<qulonglong>(issue.entityId));
    }
    if (!issues.isEmpty()) {
        m_issueList->setCurrentRow(0);
        if (QDockWidget *dock = qobject_cast<QDockWidget *>(m_issueList->parentWidget())) {
            dock->show();
            dock->raise();
        }
    }
    statusBar()->showMessage(tr("Simulation compilation failed"), 10000);
}

void MainWindow::newFile()
{
    if (m_editingLocked)
        return;
    if (!maybeSave())
        return;
    m_controller->replaceDocument(qds::core::Document());
    setCurrentFile(QString(), nextUntitledTitle());
    setDirty(false);
}

void MainWindow::open()
{
    if (!maybeSave())
        return;
    const QString fileName = QFileDialog::getOpenFileName(
        this,
        tr("Open model"),
        QString(),
        tr("QDS documents (*.qds);;XMILE models (*.xmile *.xml);;Vensim models (*.mdl);;All files (*)"));
    if (!fileName.isEmpty())
        openFile(fileName);
}

bool MainWindow::save()
{
    return m_fileName.isEmpty() ? saveAs() : saveFile(m_fileName);
}

bool MainWindow::saveAs()
{
    QString fileName = QFileDialog::getSaveFileName(
        this,
        tr("Save QDS document"),
        m_fileName.isEmpty() ? m_documentTitle + QStringLiteral(".qds") : m_fileName,
        tr("QDS documents (*.qds);;All files (*)"));
    if (fileName.isEmpty())
        return false;
    if (QFileInfo(fileName).suffix().isEmpty())
        fileName += QStringLiteral(".qds");
    return saveFile(fileName);
}

bool MainWindow::exportXmile()
{
    QString fileName = QFileDialog::getSaveFileName(
        this,
        tr("Export XMILE model"),
        QString(),
        tr("XMILE models (*.xmile);;All files (*)"));
    if (fileName.isEmpty())
        return false;
    if (QFileInfo(fileName).suffix().isEmpty())
        fileName += QStringLiteral(".xmile");
    QString error;
    if (!qds::io::XmileFile::exportFile(fileName, m_controller->document(), &error)) {
        QMessageBox::warning(this, tr("Export failed"), error);
        return false;
    }
    statusBar()->showMessage(tr("Exported %1").arg(QFileInfo(fileName).fileName()), 5000);
    return true;
}

bool MainWindow::exportPng()
{
    QString fileName = QFileDialog::getSaveFileName(
        this,
        tr("Export PNG image"),
        QString(),
        tr("PNG images (*.png);;All files (*)"));
    if (fileName.isEmpty())
        return false;
    if (QFileInfo(fileName).suffix().isEmpty())
        fileName += QStringLiteral(".png");
    return exportPng(fileName);
}

bool MainWindow::exportPng(const QString &fileName)
{
    if (!m_scene->renderImage().save(fileName, "PNG")) {
        QMessageBox::warning(this, tr("Export failed"), tr("Could not write the PNG image."));
        return false;
    }
    statusBar()->showMessage(tr("Exported %1").arg(QFileInfo(fileName).fileName()), 5000);
    return true;
}

void MainWindow::copyPng()
{
    const QImage image = m_scene->renderImage(true);
    if (image.isNull()) {
        statusBar()->showMessage(tr("Select one or more elements to copy as PNG"), 5000);
        return;
    }
    QApplication::clipboard()->setImage(image);
}

bool MainWindow::saveFile(const QString &fileName)
{
    QString error;
    if (!qds::io::DocumentFile::save(fileName, m_controller->document(), currentWorkspace(), &error)) {
        QMessageBox::warning(this, tr("Save failed"), error);
        return false;
    }
    setCurrentFile(fileName);
    m_controller->undoStack().setClean();
    setDirty(false);
    m_recentFiles.add(fileName);
    updateRecentFiles();
    QFile::remove(recoveryFileName());
    statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(fileName).fileName()), 5000);
    return true;
}

bool MainWindow::maybeSave()
{
    if (!m_dirty)
        return true;
    const QMessageBox::StandardButton choice = QMessageBox::warning(
        this,
        tr("Unsaved changes"),
        tr("The current model has been modified. Save it?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save);
    if (choice == QMessageBox::Save)
        return save();
    return choice == QMessageBox::Discard;
}

void MainWindow::setCurrentFile(const QString &fileName, const QString &documentTitle)
{
    m_fileName = fileName;
    m_documentTitle = fileName.isEmpty() ? documentTitle : QFileInfo(fileName).completeBaseName();
    setWindowTitle(tr("%1[*] - ZhiChangSim").arg(m_documentTitle));
    setWindowModified(false);
}

QString MainWindow::nextUntitledTitle()
{
    static int number = 0;
    return tr("Untitled %1").arg(++number);
}

void MainWindow::setDirty(bool dirty)
{
    m_dirty = dirty;
    setWindowModified(dirty);
}

void MainWindow::setTool(DiagramScene::Tool tool)
{
    if (m_editingLocked && tool != DiagramScene::Tool::Select)
        return;
    m_scene->setTool(tool);
    m_view->setDragMode(tool == DiagramScene::Tool::Select ? QGraphicsView::RubberBandDrag : QGraphicsView::NoDrag);
    switch (tool) {
    case DiagramScene::Tool::Select:
        statusBar()->showMessage(tr("Drag to move, rubber-band to select, Delete to remove"));
        break;
    case DiagramScene::Tool::AddStock:
        statusBar()->showMessage(tr("Click on the canvas to create a stock"));
        break;
    case DiagramScene::Tool::AddFlow:
        statusBar()->showMessage(tr("Drag from a stock, cloud, or blank point to create a flow"));
        break;
    case DiagramScene::Tool::AddVariable:
        statusBar()->showMessage(tr("Click on the canvas to create a variable"));
        break;
    case DiagramScene::Tool::AddCloud:
        statusBar()->showMessage(tr("Click on the canvas to create a source/sink cloud"));
        break;
    case DiagramScene::Tool::AddComment:
        statusBar()->showMessage(tr("Click on the canvas to create a comment"));
        break;
    case DiagramScene::Tool::Connect:
        statusBar()->showMessage(tr("Drag from source to target to create an arrow; right-click to cancel"));
        break;
    }
}

void MainWindow::updateRecentFiles()
{
    if (!m_recentMenu)
        return;
    m_recentMenu->clear();
    for (const QString &fileName : m_recentFiles.files()) {
        QAction *action = new QAction(actionIcon("open"), QFileInfo(fileName).fileName(), m_recentMenu);
        action->setToolTip(fileName);
        connect(action, &QAction::triggered, this, [this, fileName]() {
            if (maybeSave())
                openFile(fileName);
        });
        m_recentMenu->addAction(action);
    }
    m_recentMenu->setEnabled(!m_editingLocked && !m_recentFiles.files().isEmpty());
    QSettings settings;
    settings.setValue(QStringLiteral("recentFiles"), m_recentFiles.files());
}

QString MainWindow::recoveryFileName() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/recovery.qds");
}

void MainWindow::autoSave()
{
    if (!m_dirty)
        return;
    const QString path = recoveryFileName();
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return;
    QString error;
    if (!qds::io::DocumentFile::save(path, m_controller->document(), currentWorkspace(), &error))
        statusBar()->showMessage(tr("Auto-save failed: %1").arg(error), 5000);
}

void MainWindow::offerRecovery()
{
    if (m_editingLocked)
        return;
    const QString path = recoveryFileName();
    if (!QFile::exists(path))
        return;
    const auto choice = QMessageBox::question(
        this, tr("Restore model"), tr("An auto-saved copy from the previous session was found. Restore it?"));
    if (choice != QMessageBox::Yes)
        return;
    qds::core::Document document;
    qds::io::Workspace workspace;
    QString error;
    if (!qds::io::DocumentFile::open(path, document, workspace, &error)) {
        QMessageBox::warning(this, tr("Restore failed"), error);
        return;
    }
    m_controller->replaceDocument(std::move(document));
    applyWorkspace(workspace);
    setCurrentFile(QString(), nextUntitledTitle());
    setDirty(true);
}


void MainWindow::refreshValidation()
{
    if (!m_issueList)
        return;
    m_issueList->clear();
    const auto issues = qds::core::validateDocument(m_controller->document());
    for (const auto &issue : issues) {
        const auto *variable = dynamic_cast<const qds::core::ModelElement *>(m_controller->document().find(issue.entityId));
        const QString name = variable ? (variable->displayName()) : tr("Model");
        const QString severity = issue.severity == qds::core::IssueSeverity::Error ? tr("Error") : tr("Warning");
        QListWidgetItem *item = new QListWidgetItem(
            tr("%1 [%2]: %3").arg(name, severity, diagnosticSentence(issue.message)), m_issueList);
        item->setData(Qt::UserRole, static_cast<qulonglong>(issue.entityId));
    }
}
