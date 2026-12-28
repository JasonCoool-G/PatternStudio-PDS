#pragma once

#include "pds_ui/ui_export.hpp"
#include <QObject>
#include <functional>

class QApplication;
class QWidget;

namespace pds::ui {

class PDS_UI_API UiAnimationManager : public QObject {
    Q_OBJECT
public:
    static UiAnimationManager& instance();

    void installOnApp(QApplication* app);

    static void animateMaxHeight(QWidget* w, int fromH, int toH, int ms = 160,
                                 std::function<void()> onDone = {});
    static void animateMaxWidth(QWidget* w, int fromW, int toW, int ms = 180,
                                std::function<void()> onDone = {});

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    explicit UiAnimationManager(QObject* parent = nullptr);
    bool installed_ = false;
};

} // namespace pds::ui
