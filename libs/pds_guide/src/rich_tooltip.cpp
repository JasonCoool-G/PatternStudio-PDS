#include "pds_guide/rich_tooltip.hpp"
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDoubleSpinBox>
#include <QEasingCurve>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

namespace pds::guide {

class RichTooltipPopup : public QWidget {
public:
    explicit RichTooltipPopup(QWidget* parent = nullptr)
        : QWidget(parent, Qt::ToolTip | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint) {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);

        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(10, 10, 12, 12);

        card_ = new QFrame(this);
        card_->setObjectName("pdsRichTooltipCard");
        shadow_ = new QGraphicsDropShadowEffect(card_);
        shadow_->setBlurRadius(18);
        shadow_->setOffset(0, 4);
        card_->setGraphicsEffect(shadow_);

        auto* lay = new QVBoxLayout(card_);
        lay->setContentsMargins(14, 12, 14, 11);
        lay->setSpacing(6);

        // Header row: title + shortcut pill
        auto* header = new QHBoxLayout();
        header->setSpacing(8);
        titleLabel_ = new QLabel(card_);
        shortcutLabel_ = new QLabel(card_);
        header->addWidget(titleLabel_, 1);
        header->addWidget(shortcutLabel_, 0);
        lay->addLayout(header);

        // English name
        enLabel_ = new QLabel(card_);
        lay->addWidget(enLabel_);

        // Divider
        divider_ = new QFrame(card_);
        divider_->setFixedHeight(1);
        lay->addWidget(divider_);

        // Summary
        summaryLabel_ = new QLabel(card_);
        summaryLabel_->setWordWrap(true);
        lay->addWidget(summaryLabel_);

        // Steps
        stepsLabel_ = new QLabel(card_);
        stepsLabel_->setWordWrap(true);
        lay->addWidget(stepsLabel_);

        // Tip box
        tipLabel_ = new QLabel(card_);
        tipLabel_->setWordWrap(true);
        lay->addWidget(tipLabel_);

        // Footer hint
        footerLabel_ = new QLabel(QStringLiteral("按 F1 查看详细使用指南"), card_);
        lay->addWidget(footerLabel_);

        outer->addWidget(card_);
        setFixedWidth(316);
        applyTheme(true);
    }

    void applyTheme(bool dark) {
        if (dark) {
            card_->setStyleSheet(
                "QFrame#pdsRichTooltipCard {"
                "  background: #222832;"
                "  border: 1px solid #3E4A5C;"
                "  border-radius: 8px;"
                "}"
                "QLabel { background: transparent; border: none; }"
            );
            shadow_->setColor(QColor(0, 0, 0, 120));
            shadow_->setBlurRadius(18);
            shadow_->setOffset(0, 4);
            titleLabel_->setStyleSheet("font-size: 13px; font-weight: 700; color: #F0F4F8;");
            shortcutLabel_->setStyleSheet(
                "font-size: 11px; font-weight: 600; color: #7CC4FF;"
                "background: #1E3A5F; border: 1px solid #3AA0FF;"
                "border-radius: 4px; padding: 1px 6px;"
            );
            enLabel_->setStyleSheet("font-size: 11px; color: #98A6B8;");
            divider_->setStyleSheet("background: #364152; border: none;");
            summaryLabel_->setStyleSheet("font-size: 12px; color: #DCE3EC;");
            stepsLabel_->setStyleSheet("font-size: 11px; color: #C7D1DE;");
            tipLabel_->setStyleSheet(
                "font-size: 11px; color: #7CC4FF; background: #1B2C42;"
                "border-left: 3px solid #3AA0FF; border-radius: 3px; padding: 4px 7px;"
            );
            footerLabel_->setStyleSheet("font-size: 10px; color: #7E8C9E; padding-top: 2px;");
        } else {
            card_->setStyleSheet(
                "QFrame#pdsRichTooltipCard {"
                "  background: #FFFFFF;"
                "  border: 1px solid #D1D5DB;"
                "  border-radius: 8px;"
                "}"
                "QLabel { background: transparent; border: none; }"
            );
            shadow_->setColor(QColor(0, 0, 0, 42));
            shadow_->setBlurRadius(18);
            shadow_->setOffset(0, 4);
            titleLabel_->setStyleSheet("font-size: 13px; font-weight: 700; color: #1B1A19;");
            shortcutLabel_->setStyleSheet(
                "font-size: 11px; font-weight: 600; color: #0F6CBD;"
                "background: #EBF3FC; border: 1px solid #CFE4FA;"
                "border-radius: 4px; padding: 1px 6px;"
            );
            enLabel_->setStyleSheet("font-size: 11px; color: #605E5C;");
            divider_->setStyleSheet("background: #EDEBE9; border: none;");
            summaryLabel_->setStyleSheet("font-size: 12px; color: #323130;");
            stepsLabel_->setStyleSheet("font-size: 11px; color: #3B3A39;");
            tipLabel_->setStyleSheet(
                "font-size: 11px; color: #0F6CBD; background: #F3F9FD;"
                "border-left: 3px solid #0F6CBD; border-radius: 3px; padding: 4px 7px;"
            );
            footerLabel_->setStyleSheet("font-size: 10px; color: #8A8886; padding-top: 2px;");
        }
        update();
    }

    void stopAnimation() {
        if (anim_) {
            anim_->stop();
            anim_->deleteLater();
            anim_ = nullptr;
        }
    }

    void showAnimated(const QPoint& anchor) {
        stopAnimation();
        const QPoint startPos = anchor + QPoint(0, 6);
        setWindowOpacity(0.0);
        move(startPos);
        show();
        raise();

        auto* group = new QParallelAnimationGroup(this);
        auto* fade = new QPropertyAnimation(this, "windowOpacity", group);
        fade->setDuration(140);
        fade->setStartValue(0.0);
        fade->setEndValue(1.0);
        fade->setEasingCurve(QEasingCurve::OutCubic);

        auto* slide = new QPropertyAnimation(this, "pos", group);
        slide->setDuration(140);
        slide->setStartValue(startPos);
        slide->setEndValue(anchor);
        slide->setEasingCurve(QEasingCurve::OutCubic);

        group->addAnimation(fade);
        group->addAnimation(slide);
        connect(group, &QParallelAnimationGroup::finished, this, [this, anchor]() {
            setWindowOpacity(1.0);
            move(anchor);
            anim_ = nullptr;
        });
        anim_ = group;
        group->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void setHelpItem(const ToolHelpItem& item) {
        titleLabel_->setText(QString::fromStdString(item.titleZh));
        if (item.shortcut.empty()) {
            shortcutLabel_->hide();
        } else {
            shortcutLabel_->setText(QString::fromStdString(item.shortcut));
            shortcutLabel_->show();
        }

        if (item.titleEn.empty() && item.category.empty()) {
            enLabel_->hide();
        } else {
            QString sub = QString::fromStdString(item.titleEn);
            if (!item.category.empty()) {
                sub = QString::fromStdString(item.category) + (sub.isEmpty() ? "" : QStringLiteral("  ·  ") + sub);
            }
            enLabel_->setText(sub);
            enLabel_->show();
        }

        summaryLabel_->setText(QString::fromStdString(item.summary));

        if (item.steps.empty()) {
            stepsLabel_->hide();
        } else {
            QString html;
            for (size_t i = 0; i < item.steps.size(); ++i) {
                if (i > 0) html += "<br/>";
                html += QStringLiteral("<b>%1.</b> %2")
                            .arg(i + 1)
                            .arg(QString::fromStdString(item.steps[i]).toHtmlEscaped());
            }
            stepsLabel_->setText(html);
            stepsLabel_->show();
        }

        if (item.tips.empty()) {
            tipLabel_->hide();
        } else {
            tipLabel_->setText(QStringLiteral("提示：") + QString::fromStdString(item.tips));
            tipLabel_->show();
        }
        adjustSize();
    }

private:
    QFrame* card_ = nullptr;
    QGraphicsDropShadowEffect* shadow_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* shortcutLabel_ = nullptr;
    QLabel* enLabel_ = nullptr;
    QFrame* divider_ = nullptr;
    QLabel* summaryLabel_ = nullptr;
    QLabel* stepsLabel_ = nullptr;
    QLabel* tipLabel_ = nullptr;
    QLabel* footerLabel_ = nullptr;
    QPointer<QParallelAnimationGroup> anim_;
};

RichTooltipManager& RichTooltipManager::instance() {
    static RichTooltipManager inst;
    return inst;
}

RichTooltipManager::RichTooltipManager(QObject* parent)
    : QObject(parent) {
    showTimer_.setSingleShot(true);
    showTimer_.setInterval(320);
    connect(&showTimer_, &QTimer::timeout, this, [this]() {
        if (hoveredWidget_ && !hoveredHelpId_.empty() && hoveredWidget_->isVisible()) {
            showTooltipFor(hoveredWidget_, hoveredHelpId_);
        }
    });
}

void RichTooltipManager::attach(QWidget* widget, const std::string& helpId) {
    if (!widget) return;
    widget->setProperty("pdsHelpId", QString::fromStdString(helpId));

    if (const auto* item = ToolHelpRegistry::instance().find(helpId)) {
        QString tip = QString::fromStdString(item->titleZh);
        if (!item->shortcut.empty()) {
            tip += QStringLiteral(" (%1)").arg(QString::fromStdString(item->shortcut));
        }
        if (!item->summary.empty()) {
            tip += QStringLiteral("\n") + QString::fromStdString(item->summary);
        }
        widget->setToolTip(tip);
    } else if (widget->toolTip().isEmpty()) {
        widget->setToolTip(QString::fromStdString(helpId));
    }
    // Suppress native Qt tooltip popup when global filter is installed; fallback tooltip stays readable for audit
    widget->installEventFilter(this);
}

void RichTooltipManager::installOnApp(QObject* app) {
    if (!app) return;
    app->installEventFilter(this);
}

void RichTooltipManager::hideTooltip() {
    showTimer_.stop();
    if (popup_) {
        popup_->stopAnimation();
        popup_->hide();
    }
}

void RichTooltipManager::setDarkTheme(bool dark) {
    dark_ = dark;
    if (popup_) {
        popup_->applyTheme(dark_);
    }
}

QWidget* RichTooltipManager::popupWidget() const {
    return popup_.data();
}

void RichTooltipManager::showTooltipFor(QWidget* widget, const std::string& helpId) {
    if (!widget) return;
    const auto* item = ToolHelpRegistry::instance().find(helpId);
    ToolHelpItem fallback;
    if (!item) {
        if (widget->toolTip().isEmpty()) return;
        fallback.id = helpId;
        fallback.titleZh = widget->objectName().isEmpty() ? helpId : widget->objectName().toStdString();
        fallback.summary = widget->toolTip().toStdString();
        item = &fallback;
    }

    if (!popup_) {
        popup_ = new RichTooltipPopup();
    }
    popup_->applyTheme(dark_);
    popup_->setHelpItem(*item);

    QPoint anchor = widget->mapToGlobal(QPoint(0, widget->height() + 4));
    QScreen* screen = QGuiApplication::screenAt(anchor);
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (screen) {
        QRect avail = screen->availableGeometry();
        int x = qBound(avail.left() + 8, anchor.x(), avail.right() - popup_->width() - 8);
        int y = anchor.y();
        if (y + popup_->height() > avail.bottom() - 8) {
            y = widget->mapToGlobal(QPoint(0, -popup_->height() - 2)).y();
        }
        y = qBound(avail.top() + 8, y, avail.bottom() - popup_->height() - 8);
        anchor = QPoint(x, y);
    }
    popup_->showAnimated(anchor);
}

bool RichTooltipManager::eventFilter(QObject* obj, QEvent* event) {
    if (!event) return false;
    auto* w = qobject_cast<QWidget*>(obj);
    if (!w) return QObject::eventFilter(obj, event);

    const QEvent::Type t = event->type();
    if (t == QEvent::Enter) {
        QVariant prop = w->property("pdsHelpId");
        if (prop.isValid() && !prop.toString().isEmpty()) {
            hoveredWidget_ = w;
            hoveredHelpId_ = prop.toString().toStdString();
            showTimer_.start();
        }
    } else if (t == QEvent::ToolTip) {
        QVariant prop = w->property("pdsHelpId");
        if (prop.isValid() && !prop.toString().isEmpty()) {
            showTooltipFor(w, prop.toString().toStdString());
            return true; // Suppress ugly native yellow tooltip
        }
    } else if (t == QEvent::Leave || t == QEvent::MouseButtonPress ||
               t == QEvent::Wheel || t == QEvent::FocusOut || t == QEvent::Hide) {
        if (hoveredWidget_ == w || t == QEvent::MouseButtonPress || t == QEvent::Wheel) {
            hideTooltip();
            hoveredWidget_ = nullptr;
            hoveredHelpId_.clear();
        }
    } else if (t == QEvent::KeyPress && hoveredWidget_ && !hoveredHelpId_.empty()) {
        // Let parent handle F1, hide popup on any key
        hideTooltip();
    }
    return QObject::eventFilter(obj, event);
}

bool RichTooltipManager::auditWidgetTree(QWidget* root, std::vector<std::string>& outMissingNames) {
    outMissingNames.clear();
    if (!root) return true;

    auto isInternalChrome = [](const QWidget* w) -> bool {
        if (!w) return true;
        const QString name = w->objectName();
        if (name.startsWith("qt_")) return true;
        const char* cls = w->metaObject()->className();
        if (qstrcmp(cls, "QTabBar") == 0) return true;
        if (qstrcmp(cls, "QScrollBar") == 0) return true;
        // Skip internal buttons living directly inside QAbstractSpinBox / QComboBox / QMenu / QTabBar
        QWidget* p = w->parentWidget();
        if (p) {
            if (qobject_cast<QAbstractSpinBox*>(p) || qobject_cast<QComboBox*>(p) ||
                qobject_cast<QTabBar*>(p)) {
                return true;
            }
        }
        return false;
    };

    auto checkOne = [&](QWidget* w) {
        if (!w || isInternalChrome(w)) return;
        bool isInteractive = qobject_cast<QAbstractButton*>(w) != nullptr ||
                             qobject_cast<QComboBox*>(w) != nullptr ||
                             qobject_cast<QSpinBox*>(w) != nullptr ||
                             qobject_cast<QDoubleSpinBox*>(w) != nullptr;
        if (!isInteractive) return;

        // Skip dialog box standard chrome only if unnamed? No, check everything user sees.
        QString helpId = w->property("pdsHelpId").toString().trimmed();
        QString tip = w->toolTip().trimmed();
        if (helpId.isEmpty() && tip.isEmpty()) {
            QString label = w->objectName();
            if (auto* btn = qobject_cast<QAbstractButton*>(w)) {
                if (!btn->text().isEmpty()) {
                    label = QStringLiteral("%1(%2)").arg(w->metaObject()->className(), btn->text());
                }
            }
            if (label.isEmpty()) {
                label = QString::fromLatin1(w->metaObject()->className());
            }
            outMissingNames.push_back(label.toStdString());
        }
    };

    const auto widgets = root->findChildren<QWidget*>();
    for (QWidget* w : widgets) {
        checkOne(w);
    }
    return outMissingNames.empty();
}

} // namespace pds::guide
