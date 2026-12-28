#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_tools/tool_ids.hpp"
#include <QHash>
#include <QWidget>
#include <vector>

class QHBoxLayout;
class QLabel;
class QMenu;
class QStackedWidget;
class QToolButton;

namespace pds::ui {

// Unified single-row Window Title Bar + QAT + 9-tab Collapsible Office Ribbon
class PDS_UI_API FluentRibbon : public QWidget {
    Q_OBJECT
public:
    explicit FluentRibbon(QWidget* parent = nullptr);

    void setActiveTool(pds::tools::ToolId id);
    void setUndoRedoEnabled(bool canUndo, bool canRedo);
    void setToggleState(const QString& actionId, bool checked);
    void setTabIndex(int idx);
    void setRibbonCollapsed(bool collapsed, bool animate = true);
    bool isRibbonCollapsed() const { return collapsed_; }
    void setDarkTheme(bool dark);
    void setDocumentTitle(const QString& title);
    void setMaximizedState(bool maximized);
    bool isHeaderDraggableAt(const QPoint& globalPos) const;
    QMenu* catiaToolbarsMenu() const { return catiaMenu_; }
    QToolButton* actionButton(const QString& actionId) const { return actionButtons_.value(actionId, nullptr); }

signals:
    void toolSelected(pds::tools::ToolId id);
    void actionTriggered(const QString& actionId);
    void collapsedChanged(bool collapsed);
    void windowMinimizeRequested();
    void windowMaximizeToggleRequested();
    void windowCloseRequested();

private:
    struct IconRef {
        QToolButton* btn = nullptr;
        QString iconName;
        int px = 20;
        bool inHeader = false;
    };

    QWidget* buildUnifiedTitleBar();
    QWidget* makeTabPage();
    QWidget* makeGroup(const QString& title, const std::vector<QWidget*>& widgets);
    QToolButton* makeLargeToolBtn(const QString& text, const QString& iconName,
                                  const QString& helpId, pds::tools::ToolId toolId,
                                  bool checkable = true);
    QToolButton* makeLargeActionBtn(const QString& text, const QString& iconName,
                                    const QString& helpId, const QString& actionId,
                                    bool checkable = false);
    QWidget* makeSeparator();
    void registerTab(const QString& title, QWidget* page);

    QWidget* headerBar_ = nullptr;
    QWidget* tabInsertAnchor_ = nullptr;
    QHBoxLayout* tabInlineLayout_ = nullptr;
    QLabel* docTitleLabel_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    QToolButton* collapseBtn_ = nullptr;
    QToolButton* minBtn_ = nullptr;
    QToolButton* maxBtn_ = nullptr;
    QToolButton* closeBtn_ = nullptr;
    QMenu* catiaMenu_ = nullptr;
    std::vector<QToolButton*> tabButtons_;
    QHash<int, QToolButton*> toolButtons_;
    QHash<QString, QToolButton*> actionButtons_;
    std::vector<IconRef> iconRefs_;
    QToolButton* undoBtn_ = nullptr;
    QToolButton* redoBtn_ = nullptr;
    QToolButton* qatUndoBtn_ = nullptr;
    QToolButton* qatRedoBtn_ = nullptr;
    bool collapsed_ = false;
    bool dark_ = true;
    bool maximized_ = false;
};

} // namespace pds::ui
