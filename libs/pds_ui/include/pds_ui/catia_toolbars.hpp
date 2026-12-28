#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_tools/tool_ids.hpp"
#include <QHash>
#include <QObject>
#include <QStringList>
#include <vector>

class QMainWindow;
class QMenu;
class QToolBar;
class QToolButton;

namespace pds::ui {

// 12 Independent movable/floatable/dockable CATIA-style perimeter QToolBars
// (one per Optitex PDS 19 category, allowing ALL 4 dock areas + QSettings persistence).
class PDS_UI_API CatiaToolbarManager : public QObject {
    Q_OBJECT
public:
    explicit CatiaToolbarManager(QMainWindow* mainWindow);

    const std::vector<QToolBar*>& toolbars() const { return toolbars_; }
    QStringList toolbarTitles() const { return titles_; }
    int count() const { return static_cast<int>(toolbars_.size()); }

    void setActiveTool(pds::tools::ToolId id);
    void setDarkTheme(bool dark);
    void resetLayout();
    void saveLayout();
    void restoreLayout();
    void populateVisibilityMenu(QMenu* menu);

signals:
    void toolSelected(pds::tools::ToolId id);
    void actionTriggered(const QString& actionId);

private:
    struct BtnEntry {
        QToolButton* btn = nullptr;
        QString iconName;
        int toolId = -1;
        QString actionId;
    };

    QToolBar* createBar(int idx, const QString& title, const QString& objName,
                        const QString& helpId, Qt::ToolBarArea defaultArea, bool initiallyVisible);
    void addToolBtn(QToolBar* bar, const QString& icon, const QString& helpId, pds::tools::ToolId id);
    void addActionBtn(QToolBar* bar, const QString& icon, const QString& helpId, const QString& actId);

    QMainWindow* win_ = nullptr;
    std::vector<QToolBar*> toolbars_;
    std::vector<Qt::ToolBarArea> defaultAreas_;
    std::vector<bool> defaultVisible_;
    QStringList titles_;
    std::vector<BtnEntry> buttons_;
    QHash<int, std::vector<QToolButton*>> toolBtnMap_;
    bool dark_ = true;
};

} // namespace pds::ui
