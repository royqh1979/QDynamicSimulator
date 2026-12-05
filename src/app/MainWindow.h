#pragma once

#include "DiagramScene.h"
#include "RecentFiles.h"
#include <core/Validation.h>

#include <QMainWindow>

class QAction;
class QActionGroup;
class QCloseEvent;
class QComboBox;
class QDockWidget;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QTimer;
class QToolBar;
class DiagramView;
class DocumentController;
class ConstantsTable;
class SimulationController;
class SimulationResultsWidget;
struct AppearanceSettings;

namespace qds::io {
struct Workspace;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    bool openFile(const QString &fileName);
    bool exportPng(const QString &fileName);
    void copyPng();
    bool saveFile(const QString &fileName);
    void offerRecovery();

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void createActions();
    QAction *addToolAction(QActionGroup *toolGroup, QMenu *editMenu, QToolBar *editToolBar,
        const QString &text, DiagramScene::Tool tool, const char *iconName);
    void addAlignAction(QMenu *editMenu, const QString &text, Qt::Alignment alignment, const char *iconName);
    void addViewAction(QMenu *viewMenu, const QString &text, const QKeySequence &shortcut,
        void (DiagramView::*method)(), const char *iconName);
    void addRouteMode(QMenu *routeMenu, const QString &text, qds::core::RouteMode mode, const char *iconName);
    void createDockWidgets();
    void editFormula(qds::core::EntityId id);
    void editDisplayProperties(qds::core::EntityId id);
    void restoreWindowLayout();
    void saveWindowLayout();
    void newFile();
    void open();
    bool save();
    bool saveAs();
    bool exportXmile();
    bool exportPng();
    bool maybeSave();
    void setCurrentFile(const QString &fileName, const QString &documentTitle = QString());
    QString nextUntitledTitle();
    void setDirty(bool dirty);
    void setTool(DiagramScene::Tool tool);
    void setEditingLocked(bool locked);
    void updateEditingControls();
    void updateSelectionLinks();
    void refreshValidation();
    void updateRecentFiles();
    void updateCursorStatus();
    enum class SimulationResultView {
        Graph,
        Table,
        CausesStrip,
        RunsCompare
    };

    void runSimulation();
    void showSimulationResults(SimulationResultView view);
    void openSimulationSettings();
    void openAppSettings();
    void applyAppearanceSettings(const AppearanceSettings &settings);
    void updateSimulationControls();
    void updateRunNameChoices();
    QString nextAvailableRunName() const;
    void showCompilationIssues(const QVector<qds::core::ModelIssue> &issues);
    qds::io::Workspace currentWorkspace() const;
    void applyWorkspace(const qds::io::Workspace &workspace);
    void autoSave();
    QString recoveryFileName() const;

    DocumentController *m_controller;
    SimulationController *m_simulation;
    ConstantsTable *m_constantsTable = nullptr;
    SimulationResultsWidget *m_results = nullptr;
    QDockWidget *m_resultsDock = nullptr;
    DiagramScene *m_scene;
    DiagramView *m_view;
    QListWidget *m_issueList = nullptr;
    QMenu *m_recentMenu = nullptr;
    QAction *m_selectAction = nullptr;
    QAction *m_undoAction = nullptr;
    QAction *m_redoAction = nullptr;
    QTimer *m_autoSaveTimer = nullptr;
    QLabel *m_cursorPosition = nullptr;
    QAction *m_runAction = nullptr;
    QAction *m_cancelAction = nullptr;
    QAction *m_simulationSettingsAction = nullptr;
    QAction *m_lockAction = nullptr;
    QVector<QAction *> m_editingActions;
    QVector<QAction *> m_creationToolActions;
    QComboBox *m_runName = nullptr;
    QPointF m_cursorScenePosition;
    RecentFiles m_recentFiles;
    QString m_fileName;
    QString m_documentTitle;
    bool m_dirty = false;
    bool m_editingLocked = false;
};
