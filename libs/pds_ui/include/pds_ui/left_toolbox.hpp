#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_tools/tool_ids.hpp"
#include <QHash>
#include <QWidget>

class QToolButton;

namespace pds::ui {

class PDS_UI_API LeftToolboxBar : public QWidget {
    Q_OBJECT
public:
    explicit LeftToolboxBar(QWidget* parent = nullptr);

    void setActiveTool(pds::tools::ToolId id);
    void setPiecePanelExpanded(bool expanded);

signals:
    void toolSelected(pds::tools::ToolId id);
    void actionTriggered(const QString& actionId);

private:
    QToolButton* makeToolBtn(const QString& iconName, const QString& helpId,
                             pds::tools::ToolId toolId, QWidget* parent);
    QToolButton* makeActionBtn(const QString& iconName, const QString& helpId,
                               const QString& actionId, bool checkable, QWidget* parent);
    QWidget* makeHLine(QWidget* parent);

    QHash<int, QToolButton*> toolButtons_;
    QToolButton* togglePanelBtn_ = nullptr;
};

} // namespace pds::ui
