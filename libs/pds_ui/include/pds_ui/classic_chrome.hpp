#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_tools/tool_ids.hpp"
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <vector>

class QAction;
class QMainWindow;
class QMenu;
class QMenuBar;
class QToolBar;
class QToolButton;
class QWidget;

namespace pds::ui {

struct ClassicMenuContextState {
    bool canUndo = false;
    bool canRedo = false;
    bool hasDocumentPieces = false;
    bool hasPieceSelection = false;
    bool hasSegmentSelection = false;
    bool hasPointSelection = false;
    bool hasInternalSelection = false;
    bool hasClipboard = false;
    bool walkActive = false;
    bool viewingHiddenSpace = false;
    bool showSeamAllowance = true;
    bool showSegmentLengths = false;
    bool showOriginalDiff = false;
    bool showCursorHint = true;
    bool darkTheme = true;
    bool pieceBarVisible = true;
    bool toolboxVisible = true;
    bool compareVisible = false;
    bool pieceTableVisible = false;
    bool viewF10Visible = false;
    bool pomVisible = false;
    bool constraintsVisible = false;
    bool inspectorVisible = false;
};

// Builds and maintains the strict 7-menu Classic PDS 2D Menu Bar
// (文件 / 编辑 / 纸样 / 设计 / 工具 / 视图 / 说明) — zero Grading, zero 3D, zero PLM, zero Digitizer.
class PDS_UI_API ClassicMenuBarBuilder : public QObject {
    Q_OBJECT
public:
    explicit ClassicMenuBarBuilder(QMainWindow* mainWindow, QObject* parent = nullptr);

    QMenuBar* menuBar() const { return menuBar_; }
    QMenu* toolbarsSubMenu() const { return toolbarsMenu_; }
    QToolButton* cornerSwitchUiButton() const { return cornerSwitchBtn_; }

    void setDarkTheme(bool dark);
    void updateContextStates(const ClassicMenuContextState& st);
    QAction* findAction(const QString& actionId) const;
    int topLevelMenuCount() const;

signals:
    void toolSelected(pds::tools::ToolId id);
    void actionTriggered(const QString& actionId);

private:
    QAction* addToolAction(QMenu* menu, const QString& text, const QString& iconId,
                           pds::tools::ToolId id, const QString& shortcutHint = QString());
    QAction* addCmdAction(QMenu* menu, const QString& text, const QString& iconId,
                          const QString& actionId, const QString& shortcutHint = QString(),
                          bool checkable = false);

    struct IconActionRef {
        QAction* action = nullptr;
        QString iconId;
    };

    QMainWindow* win_ = nullptr;
    QMenuBar* menuBar_ = nullptr;
    QMenu* toolbarsMenu_ = nullptr;
    QToolButton* cornerSwitchBtn_ = nullptr;
    QToolButton* cornerThemeBtn_ = nullptr;
    bool dark_ = true;

    QHash<QString, QAction*> actionMap_;
    QHash<int, QAction*> toolActionMap_;
    std::vector<IconActionRef> iconActions_;
};

// Manages the 9 independently toggleable Modernized Classic PDS Toolbars:
// 一般 / 图形 / 纸样 / 插入 / 编辑 / 省道与褶皱 / 基本轮廓 / 视图 / 工艺与测量
class PDS_UI_API ClassicToolbarManager : public QObject {
    Q_OBJECT
public:
    explicit ClassicToolbarManager(QMainWindow* mainWindow, QObject* parent = nullptr);

    int toolbarCount() const { return static_cast<int>(toolbars_.size()); }
    QToolBar* toolbar(int index) const;
    QStringList toolbarTitles() const { return titles_; }
    QToolButton* switchModernUiButton() const { return switchModernBtn_; }

    void setActiveTool(pds::tools::ToolId id);
    void setDarkTheme(bool dark);
    void setUndoRedoEnabled(bool canUndo, bool canRedo);
    void setActionChecked(const QString& actionId, bool checked);

    // Hot-switch helper: hides all classic toolbars cleanly when entering Modern UI
    // while remembering each toolbar's individual user visibility for Classic mode.
    void setClassicModeVisible(bool visible);
    bool isClassicModeVisible() const { return classicModeVisible_; }

    void populateVisibilityMenu(QMenu* menu);
    void resetLayout();
    void saveLayout();
    void restoreLayout();

signals:
    void toolSelected(pds::tools::ToolId id);
    void actionTriggered(const QString& actionId);

private:
    QToolBar* createBar(int index, const QString& title, const QString& objName,
                        const QString& helpId, Qt::ToolBarArea defaultArea,
                        bool initiallyVisible, bool breakBefore = false);
    QToolButton* addToolBtn(QToolBar* bar, const QString& iconId, const QString& helpId,
                            pds::tools::ToolId id);
    QToolButton* addActionBtn(QToolBar* bar, const QString& iconId, const QString& helpId,
                              const QString& actionId, bool checkable = false,
                              const QString& textLabel = QString());

    struct BtnRef {
        QToolButton* btn = nullptr;
        QString iconId;
        int toolId = -1;
        QString actionId;
    };

    QMainWindow* win_ = nullptr;
    bool dark_ = true;
    bool classicModeVisible_ = true;

    std::vector<QToolBar*> toolbars_;
    std::vector<Qt::ToolBarArea> defaultAreas_;
    std::vector<bool> defaultVisible_;
    std::vector<bool> userVisible_;
    std::vector<bool> breakBefore_;
    QStringList titles_;

    std::vector<BtnRef> buttons_;
    QHash<int, QList<QToolButton*>> toolBtnMap_;
    QHash<QString, QList<QToolButton*>> actionBtnMap_;
    QToolButton* undoBtn_ = nullptr;
    QToolButton* redoBtn_ = nullptr;
    QToolButton* switchModernBtn_ = nullptr;
};

} // namespace pds::ui
