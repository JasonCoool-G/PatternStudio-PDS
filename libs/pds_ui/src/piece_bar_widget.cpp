#include "pds_ui/piece_bar_widget.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/pds_icons.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

namespace pds::ui {

using pds::geo::EntityId;
using pds::geo::Piece;
using pds::guide::RichTooltipManager;

// ============================================================================
// PieceThumbCard — HiDPI Vector Preview Card for a Single Pattern Piece
// ============================================================================
class PieceThumbCard : public QWidget {
public:
    PieceThumbCard(const Piece& piece, const QColor& fabricColor, bool selected,
                   bool dark, bool libraryOnly, QWidget* parent = nullptr)
        : QWidget(parent),
          pieceId_(piece.id),
          pieceCopy_(piece),
          fabricColor_(fabricColor),
          selected_(selected),
          dark_(dark),
          libraryOnly_(libraryOnly) {
        setFixedSize(118, 90);
        setCursor(Qt::PointingHandCursor);
        setMouseTracking(true);
        setAttribute(Qt::WA_Hover, true);

        const QString statusText = libraryOnly_ || !pieceCopy_.inWorkspace
            ? QStringLiteral("纸样库")
            : (pieceCopy_.visible ? QStringLiteral("工作区") : QStringLiteral("隐藏空间"));
        setToolTip(QStringLiteral("%1\n面料: %2  |  数量: ×%3%4  |  状态: %5\n单击选中 · 双击调入聚焦 · 右键更新纸样")
                       .arg(QString::fromStdString(pieceCopy_.name))
                       .arg(QString::fromStdString(pieceCopy_.fabricType))
                       .arg(pieceCopy_.quantityPerSet)
                       .arg(pieceCopy_.isPairMirrored ? QStringLiteral(" (L/R)") : QString())
                       .arg(statusText));
    }

    EntityId pieceId() const { return pieceId_; }
    bool isLibraryOnly() const { return libraryOnly_; }

    void setSelected(bool sel) {
        if (selected_ != sel) {
            selected_ = sel;
            update();
        }
    }

    void setDarkTheme(bool dark) {
        if (dark_ != dark) {
            dark_ = dark;
            update();
        }
    }

    std::function<void(EntityId, bool)> onClicked;
    std::function<void(EntityId)> onDoubleClicked;
    std::function<void(EntityId, bool, const QPoint&)> onContextMenu;

protected:
    void enterEvent(QEnterEvent* event) override {
        hovered_ = true;
        update();
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        hovered_ = false;
        update();
        QWidget::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            if (onClicked) {
                onClicked(pieceId_, event->modifiers().testFlag(Qt::ControlModifier) ||
                                        event->modifiers().testFlag(Qt::ShiftModifier));
            }
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton) {
            if (onContextMenu) {
                onContextMenu(pieceId_, libraryOnly_, event->globalPosition().toPoint());
            }
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            if (onDoubleClicked) {
                onDoubleClicked(pieceId_);
            }
            event->accept();
            return;
        }
        QWidget::mouseDoubleClickEvent(event);
    }

    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF cardRect = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        const bool inWs = !libraryOnly_ && pieceCopy_.inWorkspace;

        // Card background & border
        QColor bg, border;
        if (dark_) {
            bg = selected_ ? QColor("#1D324D") : (hovered_ ? QColor("#2C3442") : QColor("#212731"));
            border = selected_ ? QColor("#3AA0FF") : (hovered_ ? QColor("#536278") : QColor("#343D4B"));
        } else {
            bg = selected_ ? QColor("#E4F1FD") : (hovered_ ? QColor("#F3F6FA") : QColor("#FFFFFF"));
            border = selected_ ? QColor("#0F6CBD") : (hovered_ ? QColor("#A5B4C8") : QColor("#D5DCE4"));
        }
        if (!inWs) {
            bg.setAlpha(dark_ ? 215 : 230);
        }

        QPainterPath cardPath;
        cardPath.addRoundedRect(cardRect, 7.0, 7.0);
        p.fillPath(cardPath, bg);

        // Top fabric accent color bar clipped inside rounded card
        p.save();
        p.setClipPath(cardPath);
        p.fillRect(QRectF(cardRect.left(), cardRect.top(), cardRect.width(), 3.5), fabricColor_);
        p.restore();

        // Border stroke
        p.setPen(QPen(border, selected_ ? 1.8 : 1.0));
        p.drawPath(cardPath);

        // Vector preview region
        const QRectF drawArea(cardRect.left() + 7.0, cardRect.top() + 18.0,
                              cardRect.width() - 14.0, cardRect.height() - 40.0);
        paintPieceVector(p, drawArea, inWs);

        // Top-left status badges (Lock / Half / Hidden)
        qreal leftX = cardRect.left() + 5.0;
        const qreal badgeY = cardRect.top() + 5.5;
        QFont badgeFont = font();
        badgeFont.setPointSizeF(7.2);
        badgeFont.setWeight(QFont::DemiBold);
        p.setFont(badgeFont);

        auto drawPill = [&](const QString& txt, const QColor& pillBg, const QColor& pillFg, bool alignRight) {
            const QFontMetricsF fm(badgeFont);
            const qreal w = fm.horizontalAdvance(txt) + 7.0;
            const qreal h = 13.0;
            QRectF br = alignRight
                ? QRectF(cardRect.right() - 5.0 - w, badgeY, w, h)
                : QRectF(leftX, badgeY, w, h);
            p.setPen(Qt::NoPen);
            p.setBrush(pillBg);
            p.drawRoundedRect(br, 3.5, 3.5);
            p.setPen(pillFg);
            p.drawText(br, Qt::AlignCenter, txt);
            if (!alignRight) leftX += w + 3.0;
        };

        if (pieceCopy_.locked) {
            drawPill(QStringLiteral("锁"), dark_ ? QColor("#4A2B2B") : QColor("#FDE8E8"),
                     dark_ ? QColor("#FF8080") : QColor("#C53030"), false);
        }
        if (pieceCopy_.isHalfFolded) {
            drawPill(QStringLiteral("½"), dark_ ? QColor("#3B2852") : QColor("#F3E8FF"),
                     dark_ ? QColor("#D6A8FF") : QColor("#7C3AED"), false);
        }

        // Top-right workspace / library badge
        if (inWs && pieceCopy_.visible) {
            drawPill(QStringLiteral("工作区"),
                     dark_ ? QColor("#173B2D") : QColor("#E1F7EC"),
                     dark_ ? QColor("#4EC994") : QColor("#047857"), true);
        } else if (inWs && !pieceCopy_.visible) {
            drawPill(QStringLiteral("隐藏"),
                     dark_ ? QColor("#363D49") : QColor("#ECEEF2"),
                     dark_ ? QColor("#A0AEC0") : QColor("#4A5568"), true);
        } else {
            drawPill(QStringLiteral("纸样库"),
                     dark_ ? QColor("#433418") : QColor("#FEF3C7"),
                     dark_ ? QColor("#F2B84B") : QColor("#B45309"), true);
        }

        // Footer divider & piece name + qty
        const qreal footerTop = cardRect.bottom() - 20.0;
        p.setPen(QPen(dark_ ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 18), 1.0));
        p.drawLine(QPointF(cardRect.left() + 5.0, footerTop), QPointF(cardRect.right() - 5.0, footerTop));

        QFont nameFont = font();
        nameFont.setPointSizeF(8.3);
        nameFont.setWeight(selected_ ? QFont::DemiBold : QFont::Normal);
        p.setFont(nameFont);
        const QFontMetricsF nfm(nameFont);

        QString qtyStr = QStringLiteral("×%1").arg(pieceCopy_.quantityPerSet);
        if (pieceCopy_.isPairMirrored) qtyStr += QStringLiteral("双");
        const qreal qtyW = nfm.horizontalAdvance(qtyStr) + 4.0;

        const QRectF nameRect(cardRect.left() + 6.0, footerTop + 1.0,
                              cardRect.width() - 12.0 - qtyW, 18.0);
        const QRectF qtyRect(cardRect.right() - 6.0 - qtyW, footerTop + 1.0, qtyW, 18.0);

        const QString elidedName = nfm.elidedText(QString::fromStdString(pieceCopy_.name),
                                                  Qt::ElideRight, nameRect.width());
        p.setPen(dark_ ? QColor("#E6EAF0") : QColor("#1E242B"));
        p.drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft, elidedName);

        p.setPen(dark_ ? QColor("#8D9BAE") : QColor("#64748B"));
        p.drawText(qtyRect, Qt::AlignVCenter | Qt::AlignRight, qtyStr);
    }

private:
    void paintPieceVector(QPainter& p, const QRectF& target, bool inWs) {
        const auto netPts = pds::geo::tessellateBoundary(pieceCopy_.boundary, true, 2.0);
        if (netPts.size() < 3) return;

        pds::geo::BBox bb;
        for (const auto& pt : netPts) bb.expand(pt);
        if (pieceCopy_.seamVisible) {
            for (const auto& pt : pieceCopy_.cachedSeamOutline) bb.expand(pt);
        }
        if (!bb.valid()) return;

        const double bw = std::max(1.0, bb.width());
        const double bh = std::max(1.0, bb.height());
        const double scale = std::min(target.width() / bw, target.height() / bh) * 0.92;
        const double cx = (bb.minX + bb.maxX) * 0.5;
        const double cy = (bb.minY + bb.maxY) * 0.5;

        auto toCard = [&](const pds::geo::Vec2& v) -> QPointF {
            return QPointF(target.center().x() + (v.x - cx) * scale,
                           target.center().y() - (v.y - cy) * scale);
        };

        // Seam outline (dashed)
        if (pieceCopy_.seamVisible && pieceCopy_.cachedSeamOutline.size() >= 3) {
            QPolygonF seamPoly;
            seamPoly.reserve(static_cast<int>(pieceCopy_.cachedSeamOutline.size()));
            for (const auto& v : pieceCopy_.cachedSeamOutline) seamPoly << toCard(v);
            QColor seamCol = dark_ ? QColor("#F2B84B") : QColor("#D97706");
            seamCol.setAlpha(inWs ? 165 : 105);
            QPen sp(seamCol, 0.9, Qt::DashLine);
            p.setPen(sp);
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(seamPoly);
        }

        // Net boundary polygon
        QPolygonF netPoly;
        netPoly.reserve(static_cast<int>(netPts.size()));
        for (const auto& v : netPts) netPoly << toCard(v);

        QColor fillCol = fabricColor_;
        fillCol.setAlpha(inWs ? (selected_ ? 72 : 44) : 24);
        QColor strokeCol = selected_
            ? (dark_ ? QColor("#7CC4FF") : QColor("#0F6CBD"))
            : (dark_ ? QColor("#DCE4EE") : QColor("#334155"));
        if (!inWs) strokeCol.setAlpha(150);

        p.setBrush(fillCol);
        p.setPen(QPen(strokeCol, selected_ ? 1.45 : 1.15));
        p.drawPolygon(netPoly);

        // Internal lines & darts (subtle)
        if (!pieceCopy_.internals.empty()) {
            QColor intCol = dark_ ? QColor("#9BB0C8") : QColor("#64748B");
            intCol.setAlpha(155);
            p.setPen(QPen(intCol, 0.8));
            p.setBrush(Qt::NoBrush);
            for (const auto& in : pieceCopy_.internals) {
                const auto pts = pds::geo::tessellateBoundary(in.points, in.closed, 3.0);
                if (pts.size() < 2) continue;
                QPolygonF poly;
                poly.reserve(static_cast<int>(pts.size()));
                for (const auto& v : pts) poly << toCard(v);
                if (in.closed) p.drawPolygon(poly);
                else p.drawPolyline(poly);
            }
        }

        // Grainline subtle indicator
        if (pieceCopy_.grainline.visible) {
            const QPointF g1 = toCard(pieceCopy_.grainline.start);
            const QPointF g2 = toCard(pieceCopy_.grainline.end);
            QColor gCol = dark_ ? QColor("#4EC994") : QColor("#059669");
            gCol.setAlpha(170);
            p.setPen(QPen(gCol, 0.9));
            p.drawLine(g1, g2);
        }
    }

    EntityId pieceId_ = pds::geo::kInvalidId;
    Piece pieceCopy_;
    QColor fabricColor_;
    bool selected_ = false;
    bool hovered_ = false;
    bool dark_ = true;
    bool libraryOnly_ = false;
};

// ============================================================================
// PieceBarWidget
// ============================================================================
PieceBarWidget::PieceBarWidget(pds::history::HistoryManager& history,
                               pds::tools::ToolManager& tools,
                               QWidget* parent)
    : QWidget(parent), history_(history), tools_(tools) {
    setObjectName("PieceBarWidget");
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedHeight(106);

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(6, 4, 6, 4);
    root->setSpacing(6);

    // Compact Left Control Rail
    headerRail_ = new QWidget(this);
    headerRail_->setObjectName("PieceBarHeader");
    headerRail_->setFixedWidth(104);
    auto* rl = new QVBoxLayout(headerRail_);
    rl->setContentsMargins(4, 3, 4, 3);
    rl->setSpacing(4);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(4);
    titleLabel_ = new QLabel(QStringLiteral("裁片栏"), headerRail_);
    titleLabel_->setObjectName("PieceBarTitle");
    countLabel_ = new QLabel(QStringLiteral("0 片"), headerRail_);
    countLabel_->setObjectName("BadgeBlue");
    topRow->addWidget(titleLabel_);
    topRow->addStretch(1);
    topRow->addWidget(countLabel_);
    rl->addLayout(topRow);

    filterCombo_ = new QComboBox(headerRail_);
    filterCombo_->setObjectName("PieceBarFilter");
    filterCombo_->addItem(QStringLiteral("全部裁片"), 0);
    filterCombo_->addItem(QStringLiteral("工作区"), 1);
    filterCombo_->addItem(QStringLiteral("纸样库"), 2);
    filterCombo_->setFixedHeight(22);
    RichTooltipManager::instance().attach(filterCombo_, "panel_piece_bar");
    connect(filterCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        filterMode_ = idx;
        rebuildCards();
    });
    rl->addWidget(filterCombo_);

    bringAllBtn_ = new QToolButton(headerRail_);
    bringAllBtn_->setObjectName("PieceBarBringAllBtn");
    bringAllBtn_->setText(QStringLiteral("全部调入"));
    bringAllBtn_->setIcon(PdsIconRegistry::icon("library_sync", dark_, 14));
    bringAllBtn_->setIconSize(QSize(14, 14));
    bringAllBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    bringAllBtn_->setFixedHeight(22);
    bringAllBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    bringAllBtn_->setCursor(Qt::PointingHandCursor);
    RichTooltipManager::instance().attach(bringAllBtn_, "lib_move_all_in");
    connect(bringAllBtn_, &QToolButton::clicked, this, [this]() {
        emit actionTriggered(QStringLiteral("lib_move_all_in"));
    });
    rl->addWidget(bringAllBtn_);
    rl->addStretch(1);

    root->addWidget(headerRail_);

    // Horizontal Scrollable Card Strip
    scrollArea_ = new QScrollArea(this);
    scrollArea_->setObjectName("PieceBarScroll");
    scrollArea_->setWidgetResizable(true);
    scrollArea_->setFrameShape(QFrame::NoFrame);
    scrollArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scrollArea_->viewport()->installEventFilter(this);

    stripHost_ = new QWidget(scrollArea_);
    stripHost_->setObjectName("PieceBarStripHost");
    stripLayout_ = new QHBoxLayout(stripHost_);
    stripLayout_->setContentsMargins(2, 2, 6, 2);
    stripLayout_->setSpacing(7);
    stripLayout_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    emptyHintLabel_ = new QLabel(QStringLiteral("当前工作区与纸样库暂无裁片，可新建原型或加载示例样板。"), stripHost_);
    emptyHintLabel_->setObjectName("PieceBarEmptyHint");
    stripLayout_->addWidget(emptyHintLabel_);

    scrollArea_->setWidget(stripHost_);
    root->addWidget(scrollArea_, 1);

    applyThemeStyle();
    refresh();
}

void PieceBarWidget::refresh() {
    rebuildCards();
}

void PieceBarWidget::syncSelection() {
    const auto& sel = tools_.selection().pieceIds;
    for (auto* card : cards_) {
        if (card) {
            card->setSelected(sel.count(card->pieceId()) > 0);
        }
    }
}

void PieceBarWidget::setDarkTheme(bool dark) {
    dark_ = dark;
    applyThemeStyle();
    if (bringAllBtn_) {
        bringAllBtn_->setIcon(PdsIconRegistry::icon("library_sync", dark_, 14));
    }
    for (auto* card : cards_) {
        if (card) card->setDarkTheme(dark_);
    }
}

void PieceBarWidget::applyThemeStyle() {
    if (dark_) {
        setStyleSheet(QStringLiteral(
            "#PieceBarWidget { background-color: #1A2029; border-bottom: 1px solid #323C4A; }"
            "#PieceBarHeader { background-color: #212731; border: 1px solid #323C4A; border-radius: 7px; }"
            "#PieceBarTitle { color: #E6EAF0; font-weight: 700; font-size: 11.5px; }"
            "#PieceBarScroll, #PieceBarStripHost { background: transparent; border: none; }"
            "#PieceBarEmptyHint { color: #7F8FA4; font-size: 11.5px; padding-left: 12px; }"
            "#PieceBarBringAllBtn { background: #2A3240; border: 1px solid #3E4A5C; border-radius: 5px; color: #DCE4EE; font-size: 10.5px; }"
            "#PieceBarBringAllBtn:hover { background: #1E3A5F; border-color: #3AA0FF; color: #FFFFFF; }"
        ));
    } else {
        setStyleSheet(QStringLiteral(
            "#PieceBarWidget { background-color: #EEF1F5; border-bottom: 1px solid #D1D8E0; }"
            "#PieceBarHeader { background-color: #FFFFFF; border: 1px solid #D1D8E0; border-radius: 7px; }"
            "#PieceBarTitle { color: #1E242B; font-weight: 700; font-size: 11.5px; }"
            "#PieceBarScroll, #PieceBarStripHost { background: transparent; border: none; }"
            "#PieceBarEmptyHint { color: #64748B; font-size: 11.5px; padding-left: 12px; }"
            "#PieceBarBringAllBtn { background: #F5F7FA; border: 1px solid #CBD5E1; border-radius: 5px; color: #1E242B; font-size: 10.5px; }"
            "#PieceBarBringAllBtn:hover { background: #E3F0FC; border-color: #0F6CBD; color: #0A4D86; }"
        ));
    }
}

void PieceBarWidget::rebuildCards() {
    for (auto* c : cards_) {
        stripLayout_->removeWidget(c);
        c->deleteLater();
    }
    cards_.clear();

    const auto& doc = history_.document();
    const auto& sel = tools_.selection().pieceIds;

    std::set<EntityId> representedLibIds;
    int totalCount = 0;

    auto appendCard = [&](const Piece& pc, bool libraryOnly) {
        const bool inWs = !libraryOnly && pc.inWorkspace;
        if (filterMode_ == 1 && !inWs) return;
        if (filterMode_ == 2 && inWs) return;

        const QColor fabCol = FabricColorPalette::resolve(doc, pc.fabricType);
        auto* card = new PieceThumbCard(pc, fabCol, sel.count(pc.id) > 0, dark_, libraryOnly, stripHost_);
        card->onClicked = [this](EntityId pid, bool multi) {
            emit pieceSelected(pid, multi);
        };
        card->onDoubleClicked = [this](EntityId pid) {
            emit pieceActivated(pid);
        };
        card->onContextMenu = [this](EntityId pid, bool libOnly, const QPoint& gp) {
            showCardContextMenu(pid, libOnly, gp);
        };
        stripLayout_->addWidget(card);
        cards_.push_back(card);
    };

    for (const auto& pc : doc.pieces) {
        ++totalCount;
        if (pc.librarySourceId != pds::geo::kInvalidId) {
            representedLibIds.insert(pc.librarySourceId);
        }
        representedLibIds.insert(pc.id);
        appendCard(pc, false);
    }

    for (const auto& libPc : doc.libraryPieces) {
        if (representedLibIds.count(libPc.id) > 0) continue;
        ++totalCount;
        appendCard(libPc, true);
    }

    if (countLabel_) {
        countLabel_->setText(QStringLiteral("%1 片").arg(totalCount));
    }
    if (emptyHintLabel_) {
        emptyHintLabel_->setVisible(cards_.empty());
    }
}

void PieceBarWidget::showCardContextMenu(EntityId pieceId, bool isLibraryOnly, const QPoint& globalPos) {
    emit pieceSelected(pieceId, false);

    QMenu menu(this);
    const auto* pc = history_.document().findPiece(pieceId);
    const bool inWs = !isLibraryOnly && pc && pc->inWorkspace;

    auto addLibAct = [&](const QString& text, const QString& iconId, const QString& actionId, bool enabled = true) {
        auto* act = menu.addAction(PdsIconRegistry::icon(iconId, dark_, 16), text);
        act->setEnabled(enabled);
        connect(act, &QAction::triggered, this, [this, actionId, pieceId]() {
            emit libraryActionRequested(actionId, pieceId);
        });
    };

    // Core 6-action Optitex "Update Piece" workflow
    addLibAct(QStringLiteral("以工作区替换纸样库"), "library_replace", "lib_replace", inWs);
    addLibAct(QStringLiteral("刷新纸样库（保留工作区）"), "library_refresh", "lib_refresh", inWs);
    addLibAct(QStringLiteral("从纸样库还原工作区"), "library_revert", "lib_revert", inWs);
    addLibAct(QStringLiteral("另存为新纸样"), "library_save_new", "lib_save_new", pc != nullptr);
    addLibAct(QStringLiteral("与纸样库分离 (F9)"), "library_separate", "lib_separate", inWs);
    if (inWs) {
        addLibAct(QStringLiteral("从工作区移出至纸样库"), "library_swap", "lib_remove_workspace", true);
    } else {
        addLibAct(QStringLiteral("调入工作区并居中"), "library_sync", "lib_bring_in", true);
    }

    menu.addSeparator();
    auto* focusAct = menu.addAction(PdsIconRegistry::icon("fit_all", dark_, 16), QStringLiteral("居中聚焦裁片"));
    connect(focusAct, &QAction::triggered, this, [this, pieceId]() { emit pieceActivated(pieceId); });

    if (pc) {
        auto* lockAct = menu.addAction(
            PdsIconRegistry::icon("lock_piece", dark_, 16),
            pc->locked ? QStringLiteral("解锁裁片 (F3)") : QStringLiteral("锁定裁片 (F3)"));
        connect(lockAct, &QAction::triggered, this, [this]() {
            emit actionTriggered(QStringLiteral("toggle_lock_piece"));
        });

        auto* propAct = menu.addAction(
            PdsIconRegistry::icon("layers", dark_, 16),
            QStringLiteral("编辑裁片属性..."));
        connect(propAct, &QAction::triggered, this, [this]() {
            emit actionTriggered(QStringLiteral("piece_props"));
        });
    }

    menu.exec(globalPos);
}

bool PieceBarWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == scrollArea_->viewport()) {
        if (event->type() == QEvent::Wheel) {
            auto* we = static_cast<QWheelEvent*>(event);
            auto* hbar = scrollArea_->horizontalScrollBar();
            if (hbar) {
                const int delta = we->angleDelta().y() != 0 ? we->angleDelta().y() : we->angleDelta().x();
                hbar->setValue(hbar->value() - delta / 2);
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::MiddleButton) {
                draggingScroll_ = true;
                dragStartX_ = static_cast<int>(me->globalPosition().x());
                dragStartScrollVal_ = scrollArea_->horizontalScrollBar()->value();
                scrollArea_->viewport()->setCursor(Qt::ClosedHandCursor);
                return true;
            }
        } else if (event->type() == QEvent::MouseMove && draggingScroll_) {
            auto* me = static_cast<QMouseEvent*>(event);
            const int dx = static_cast<int>(me->globalPosition().x()) - dragStartX_;
            scrollArea_->horizontalScrollBar()->setValue(dragStartScrollVal_ - dx);
            return true;
        } else if (event->type() == QEvent::MouseButtonRelease && draggingScroll_) {
            draggingScroll_ = false;
            scrollArea_->viewport()->unsetCursor();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace pds::ui
