#pragma once

#include "pds_guide/guide_export.hpp"
#include "pds_guide/tool_help_registry.hpp"
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <string>

namespace pds::guide {

class RichTooltipPopup;

// Office Fluent-style rich tooltip card attached to any QWidget.
// Also sets standard toolTip + "pdsHelpId" dynamic property for automated 100% coverage audit.
class PDS_GUIDE_API RichTooltipManager : public QObject {
    Q_OBJECT
public:
    static RichTooltipManager& instance();

    void attach(QWidget* widget, const std::string& helpId);
    void installOnApp(QObject* app);
    void hideTooltip();
    void showTooltipFor(QWidget* widget, const std::string& helpId);
    void setDarkTheme(bool dark);
    bool isDarkTheme() const { return dark_; }
    QWidget* popupWidget() const;

    static bool auditWidgetTree(QWidget* root, std::vector<std::string>& outMissingNames);

signals:
    void guideRequested(const QString& helpId);

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    explicit RichTooltipManager(QObject* parent = nullptr);
    QPointer<RichTooltipPopup> popup_;
    QPointer<QWidget> hoveredWidget_;
    std::string hoveredHelpId_;
    QTimer showTimer_;
    bool dark_ = true;
};

} // namespace pds::guide
