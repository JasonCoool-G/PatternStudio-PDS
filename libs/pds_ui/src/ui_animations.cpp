#include "pds_ui/ui_animations.hpp"
#include "pds_ui/macos_liquid_glass.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QApplication>
#include <QEasingCurve>
#include <QEvent>
#include <QHash>
#include <QMenu>
#include <QParallelAnimationGroup>
#include <QPointer>
#include <QPropertyAnimation>
#include <QWidget>

namespace pds::ui {

namespace {

QHash<QWidget*, QPointer<QAbstractAnimation>>& activeAnims() {
    static QHash<QWidget*, QPointer<QAbstractAnimation>> map;
    return map;
}

void cancelActiveAnim(QWidget* w) {
    auto it = activeAnims().find(w);
    if (it != activeAnims().end()) {
        if (it.value()) {
            it.value()->stop();
            it.value()->deleteLater();
        }
        activeAnims().erase(it);
    }
}

} // namespace

UiAnimationManager::UiAnimationManager(QObject* parent) : QObject(parent) {}

UiAnimationManager& UiAnimationManager::instance() {
    static UiAnimationManager inst;
    return inst;
}

void UiAnimationManager::installOnApp(QApplication* app) {
    if (!app || installed_) return;
    app->installEventFilter(this);
    installed_ = true;
}

bool UiAnimationManager::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::Show) {
        if (auto* menu = qobject_cast<QMenu*>(obj)) {
#ifdef Q_OS_MACOS
            macos::applyLiquidGlassToPopup(menu, pds::guide::RichTooltipManager::instance().isDarkTheme(), 12.0);
#endif
            if (!menu->property("_pdsAnimating").toBool()) {
                menu->setProperty("_pdsAnimating", true);
                cancelActiveAnim(menu);

                const QPoint endPos = menu->pos();
                const QPoint startPos = endPos + QPoint(0, 6);
                menu->setWindowOpacity(0.0);
                menu->move(startPos);

                auto* group = new QParallelAnimationGroup(menu);
                auto* opAnim = new QPropertyAnimation(menu, "windowOpacity", group);
                opAnim->setDuration(140);
                opAnim->setStartValue(0.0);
                opAnim->setEndValue(1.0);
                opAnim->setEasingCurve(QEasingCurve::OutCubic);

                auto* posAnim = new QPropertyAnimation(menu, "pos", group);
                posAnim->setDuration(140);
                posAnim->setStartValue(startPos);
                posAnim->setEndValue(endPos);
                posAnim->setEasingCurve(QEasingCurve::OutCubic);

                group->addAnimation(opAnim);
                group->addAnimation(posAnim);
                activeAnims()[menu] = group;

                QPointer<QMenu> guard(menu);
                connect(group, &QAbstractAnimation::finished, menu, [guard, endPos]() {
                    if (!guard) return;
                    guard->setWindowOpacity(1.0);
                    guard->move(endPos);
                    guard->setProperty("_pdsAnimating", false);
                    activeAnims().remove(guard.data());
                });
                group->start(QAbstractAnimation::DeleteWhenStopped);
            }
        }
    } else if (event->type() == QEvent::Hide) {
        if (auto* menu = qobject_cast<QMenu*>(obj)) {
            cancelActiveAnim(menu);
            menu->setWindowOpacity(1.0);
            menu->setProperty("_pdsAnimating", false);
        }
    }
    return QObject::eventFilter(obj, event);
}

void UiAnimationManager::animateMaxHeight(QWidget* w, int fromH, int toH, int ms,
                                          std::function<void()> onDone) {
    if (!w) return;
    cancelActiveAnim(w);
    w->setMaximumHeight(fromH);
    w->show();

    auto* anim = new QPropertyAnimation(w, "maximumHeight", w);
    anim->setDuration(ms);
    anim->setStartValue(fromH);
    anim->setEndValue(toH);
    anim->setEasingCurve(QEasingCurve::OutCubic);
    activeAnims()[w] = anim;

    QPointer<QWidget> guard(w);
    QObject::connect(anim, &QAbstractAnimation::finished, w, [guard, toH, onDone]() {
        if (guard) {
            guard->setMaximumHeight(toH);
            activeAnims().remove(guard.data());
        }
        if (onDone) onDone();
    });
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

void UiAnimationManager::animateMaxWidth(QWidget* w, int fromW, int toW, int ms,
                                         std::function<void()> onDone) {
    if (!w) return;
    cancelActiveAnim(w);
    w->setMaximumWidth(fromW);
    w->show();

    auto* anim = new QPropertyAnimation(w, "maximumWidth", w);
    anim->setDuration(ms);
    anim->setStartValue(fromW);
    anim->setEndValue(toW);
    anim->setEasingCurve(QEasingCurve::OutCubic);
    activeAnims()[w] = anim;

    QPointer<QWidget> guard(w);
    QObject::connect(anim, &QAbstractAnimation::finished, w, [guard, toW, onDone]() {
        if (guard) {
            guard->setMaximumWidth(toW);
            activeAnims().remove(guard.data());
        }
        if (onDone) onDone();
    });
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

} // namespace pds::ui
