#include "pds_ui/cad_canvas_widget.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QSpinBox>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace pds::ui {

using pds::geo::BBox;
using pds::geo::EntityId;
using pds::geo::InternalKind;
using pds::geo::NotchType;
using pds::geo::Piece;
using pds::geo::Vec2;

namespace {

double niceGridStepMm(double pxPerMm) {
    // Target ~60-120 px between major grid lines
    const double targetMm = 80.0 / std::max(1e-5, pxPerMm);
    const double pow10 = std::pow(10.0, std::floor(std::log10(targetMm)));
    const double norm = targetMm / pow10;
    if (norm < 1.5) return 1.0 * pow10;
    if (norm < 3.5) return 2.0 * pow10;
    if (norm < 7.5) return 5.0 * pow10;
    return 10.0 * pow10;
}

QPolygonF toQPoly(const std::vector<Vec2>& pts) {
    QPolygonF qp;
    qp.reserve(static_cast<int>(pts.size()));
    for (const auto& pt : pts) qp.append(QPointF(pt.x, pt.y));
    return qp;
}

void drawCosmeticText(QPainter& p, const QPointF& screenPos, const QString& text,
                      const QColor& fg, const QColor& bg = QColor(), bool pill = false) {
    const QFontMetricsF fm(p.font());
    const qreal w = fm.horizontalAdvance(text) + (pill ? 10.0 : 2.0);
    const qreal h = fm.height() + (pill ? 4.0 : 0.0);
    const QRectF r(screenPos.x() - w * 0.5, screenPos.y() - h * 0.5, w, h);
    if (pill && bg.isValid()) {
        p.setPen(QColor(0, 0, 0, 28));
        p.setBrush(bg);
        p.drawRoundedRect(r, 4.0, 4.0);
    }
    p.setPen(fg);
    p.drawText(r, Qt::AlignCenter, text);
}

} // namespace

CadCanvasWidget::CadCanvasWidget(pds::history::HistoryManager& history,
                                 pds::tools::ToolManager& tools,
                                 QWidget* parent)
    : QWidget(parent), history_(history), tools_(tools) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setMinimumSize(420, 320);

    moveCoalesceTimer_.setInterval(16);
    moveCoalesceTimer_.setSingleShot(true);
    connect(&moveCoalesceTimer_, &QTimer::timeout, this, &CadCanvasWidget::flushCoalescedMove);

    buildFloatingNumericBar();
}

void CadCanvasWidget::buildFloatingNumericBar() {
    numericBar_ = new QWidget(this);
    numericBar_->setObjectName("NumericBar");
    numericBar_->setAttribute(Qt::WA_StyledBackground, true);
    auto* lay = new QHBoxLayout(numericBar_);
    lay->setContentsMargins(10, 5, 8, 5);
    lay->setSpacing(6);

    auto* badge = new QLabel(QStringLiteral("精确输入"), numericBar_);
    badge->setStyleSheet("color:#0F6CBD;font-weight:600;font-size:11px;");
    lay->addWidget(badge);

    numLabel1_ = new QLabel(QStringLiteral("ΔX:"), numericBar_);
    numLabel1_->setStyleSheet("color:#605E5C;font-size:11px;");
    lay->addWidget(numLabel1_);

    numInput1_ = new QDoubleSpinBox(numericBar_);
    numInput1_->setRange(-10000.0, 10000.0);
    numInput1_->setDecimals(2);
    numInput1_->setSingleStep(1.0);
    numInput1_->setSuffix(" mm");
    numInput1_->setFixedWidth(108);
    pds::guide::RichTooltipManager::instance().attach(numInput1_, "numeric_input_x");
    lay->addWidget(numInput1_);

    numLabel2_ = new QLabel(QStringLiteral("ΔY:"), numericBar_);
    numLabel2_->setStyleSheet("color:#605E5C;font-size:11px;");
    lay->addWidget(numLabel2_);

    numInput2_ = new QDoubleSpinBox(numericBar_);
    numInput2_->setRange(-10000.0, 10000.0);
    numInput2_->setDecimals(2);
    numInput2_->setSingleStep(1.0);
    numInput2_->setSuffix(" mm");
    numInput2_->setFixedWidth(108);
    pds::guide::RichTooltipManager::instance().attach(numInput2_, "numeric_input_y");
    lay->addWidget(numInput2_);

    numApplyBtn_ = new QPushButton(QStringLiteral("应用"), numericBar_);
    numApplyBtn_->setProperty("primary", true);
    numApplyBtn_->setFixedHeight(24);
    pds::guide::RichTooltipManager::instance().attach(numApplyBtn_, "numeric_apply");
    lay->addWidget(numApplyBtn_);

    auto submit = [this]() {
        emit numericSubmitted(numInput1_->value(), numInput2_->value());
    };
    connect(numApplyBtn_, &QPushButton::clicked, this, submit);
    connect(numInput1_, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (numInput1_->hasFocus()) emit numericSubmitted(numInput1_->value(), numInput2_->value());
    });
    connect(numInput2_, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (numInput2_->hasFocus()) emit numericSubmitted(numInput1_->value(), numInput2_->value());
    });

    numericBar_->adjustSize();
    positionFloatingNumericBar();
}

void CadCanvasWidget::positionFloatingNumericBar() {
    if (!numericBar_) return;
    numericBar_->adjustSize();
    const int x = (width() - numericBar_->width()) / 2;
    const int y = height() - numericBar_->height() - 12;
    numericBar_->move(std::max(8, x), std::max(8, y));
}

void CadCanvasWidget::setNumericBarHint(const QString& label1, const QString& label2, double def1, double def2) {
    if (!numericBar_) return;
    numLabel1_->setText(label1);
    numInput1_->setValue(def1);
    const bool show2 = !label2.isEmpty();
    numLabel2_->setVisible(show2);
    numInput2_->setVisible(show2);
    if (show2) {
        numLabel2_->setText(label2);
        numInput2_->setValue(def2);
    }
    positionFloatingNumericBar();
}

void CadCanvasWidget::setDarkCanvas(bool dark) {
    darkCanvas_ = dark;
    ++sceneVersion_;
    update();
}

void CadCanvasWidget::setShowSeamAllowance(bool on) {
    showSeam_ = on;
    viewFlags_.showSeam = on;
    ++sceneVersion_;
    update();
}

void CadCanvasWidget::setShowSegmentLengths(bool on) {
    showSegLengths_ = on;
    viewFlags_.showSegmentLengths = on;
    ++sceneVersion_;
    update();
}

void CadCanvasWidget::setShowOriginalDiff(bool on) {
    showOriginalDiff_ = on;
    diffDirty_ = true;
    ++sceneVersion_;
    update();
}

void CadCanvasWidget::setShowCursorToolHint(bool on) {
    showCursorToolHint_ = on;
    update();
}

void CadCanvasWidget::setLineStyleConfig(const CadLineStyleConfig& cfg) {
    lineStyleConfig_ = cfg;
    ++sceneVersion_;
    update();
}

void CadCanvasWidget::setViewVisibilityFlags(const ViewVisibilityFlags& flags) {
    viewFlags_ = flags;
    showSeam_ = flags.showSeam;
    showSegLengths_ = flags.showSegmentLengths;
    ++sceneVersion_;
    update();
}

void CadCanvasWidget::setHighlightedSegments(const std::vector<pds::geo::SegmentTarget>& targets) {
    highlightedSegments_ = targets;
    ++sceneVersion_;
    update();
}

void CadCanvasWidget::setSyntheticCursorPos(const QPointF& screenPos) {
    hasSyntheticCursor_ = true;
    cursorInside_ = true;
    cursorScreenPos_ = screenPos;
    update();
}

void CadCanvasWidget::clearSyntheticCursorPos() {
    hasSyntheticCursor_ = false;
    update();
}

void CadCanvasWidget::invalidateCache() {
    cacheDirty_ = true;
    diffDirty_ = true;
    ++sceneVersion_;
    update();
}

double CadCanvasWidget::p95FrameMs() const {
    if (frameTimesMs_.empty()) return 0.0;
    std::vector<double> sorted(frameTimesMs_.begin(), frameTimesMs_.end());
    std::sort(sorted.begin(), sorted.end());
    const size_t idx = std::min(sorted.size() - 1, static_cast<size_t>(std::floor(0.95 * (sorted.size() - 1))));
    return sorted[idx];
}

QPointF CadCanvasWidget::worldToScreen(const Vec2& w) const {
    return QPointF(width() * 0.5 + (w.x - camCenter_.x) * zoom_,
                   height() * 0.5 - (w.y - camCenter_.y) * zoom_);
}

Vec2 CadCanvasWidget::screenToWorld(const QPointF& s) const {
    return Vec2{camCenter_.x + (s.x() - width() * 0.5) / zoom_,
                camCenter_.y - (s.y() - height() * 0.5) / zoom_};
}

void CadCanvasWidget::fitAll(double marginPx) {
    const auto& doc = history_.document();
    const bool showHidden = tools_.viewingHiddenSpace();
    BBox bb;
    for (const auto& pc : doc.pieces) {
        if (pc.visible == showHidden) continue;
        if (!showHidden && !pc.inWorkspace) continue;
        bb.expand(pds::geo::pieceWorldBBox(pc));
    }
    if (!bb.valid() || bb.width() < 1e-3 || bb.height() < 1e-3) {
        camCenter_ = {0.0, 0.0};
        zoom_ = 0.55;
        update();
        return;
    }
    const double usableW = std::max(80.0, width() - marginPx * 2.0 - 24.0);
    const double usableH = std::max(80.0, height() - marginPx * 2.0 - 52.0);
    const double zx = usableW / bb.width();
    const double zy = usableH / bb.height();
    zoom_ = std::clamp(std::min(zx, zy), 0.02, 20.0);
    camCenter_ = bb.center();
    // Slight upward shift to clear floating numeric bar
    camCenter_.y -= 16.0 / zoom_;
    update();
}

void CadCanvasWidget::focusPiece(pds::geo::EntityId pieceId) {
    const auto* pc = history_.document().findPiece(pieceId);
    if (!pc) return;
    zoomToWorldRect(pds::geo::pieceWorldBBox(*pc), 56.0);
}

void CadCanvasWidget::zoomToWorldRect(const BBox& worldRect, double marginPx) {
    if (!worldRect.valid() || worldRect.width() < 1e-3 || worldRect.height() < 1e-3) return;
    const double usableW = std::max(60.0, width() - marginPx * 2.0 - 24.0);
    const double usableH = std::max(60.0, height() - marginPx * 2.0 - 50.0);
    zoom_ = std::clamp(std::min(usableW / worldRect.width(), usableH / worldRect.height()), 0.02, 25.0);
    camCenter_ = worldRect.center();
    update();
}

void CadCanvasWidget::zoomAt(const QPointF& screenPos, double factor) {
    const Vec2 before = screenToWorld(screenPos);
    zoom_ = std::clamp(zoom_ * factor, 0.02, 25.0);
    const Vec2 after = screenToWorld(screenPos);
    camCenter_ += (before - after);
    update();
}

void CadCanvasWidget::ensureCacheValid(double chordTolMm) {
    const bool tolChanged = (cachedChordTol_ < 0.0) ||
                            (chordTolMm < cachedChordTol_ * 0.65) ||
                            (chordTolMm > cachedChordTol_ * 1.55);
    if (!cacheDirty_ && !tolChanged) return;

    const auto& doc = history_.document();
    cachedPieces_.clear();
    cachedPieces_.reserve(doc.pieces.size());
    cacheIndexById_.clear();
    cacheIndexById_.reserve(doc.pieces.size());

    for (const auto& piece : doc.pieces) {
        CachedPiece cp;
        cp.id = piece.id;
        cp.builtChordTol = chordTolMm;
        auto sewW = pds::geo::pieceWorldSewPolygon(piece, chordTolMm);
        auto cutW = pds::geo::pieceWorldCutPolygon(piece, chordTolMm);
        cp.worldSewPoly = toQPoly(sewW);
        cp.worldCutPoly = toQPoly(cutW);
        if (cp.worldCutPoly.size() > 48) {
            const int step = std::max(2, static_cast<int>(cp.worldCutPoly.size() / 40));
            cp.worldCutLod.reserve(cp.worldCutPoly.size() / step + 2);
            for (int vi = 0; vi < cp.worldCutPoly.size(); vi += step) {
                cp.worldCutLod.append(cp.worldCutPoly[vi]);
            }
        } else {
            cp.worldCutLod = cp.worldCutPoly;
        }

        BBox bb;
        for (const auto& v : sewW) bb.expand(v);
        for (const auto& v : cutW) bb.expand(v);
        if (!bb.valid()) bb = pds::geo::pieceWorldBBox(piece);
        cp.worldBBox = bb;
        if (!sewW.empty()) {
            Vec2 c = pds::geo::polygonCentroid(sewW);
            if (!c.isFinite()) c = bb.center();
            cp.worldCentroid = QPointF(c.x, c.y);
        } else {
            Vec2 c = bb.center();
            cp.worldCentroid = QPointF(c.x, c.y);
        }

        cp.worldInternals.reserve(piece.internals.size());
        cp.internalKinds.reserve(piece.internals.size());
        cp.internalSeamPrimWorld.resize(piece.internals.size());
        cp.internalSeamSecWorld.resize(piece.internals.size());
        for (size_t ik = 0; ik < piece.internals.size(); ++ik) {
            const auto& in = piece.internals[ik];
            if (in.points.empty()) continue;
            auto localPts = pds::geo::tessellateBoundary(in.points, in.closed, chordTolMm);
            std::vector<Vec2> worldPts;
            worldPts.reserve(localPts.size());
            for (const auto& lp : localPts) {
                worldPts.push_back(piece.transform.apply(lp));
            }
            cp.worldInternals.push_back(toQPoly(worldPts));
            cp.internalKinds.push_back(in.kind);
            if (in.closed && in.seamVisible && in.cachedSeamOutline.size() >= 3) {
                QPolygonF primW, secW;
                primW.reserve(static_cast<int>(worldPts.size()));
                for (const auto& wp : worldPts) primW.append(QPointF(wp.x, wp.y));
                secW.reserve(static_cast<int>(in.cachedSeamOutline.size()));
                for (const auto& lp : in.cachedSeamOutline) {
                    const auto wp = piece.transform.apply(lp);
                    secW.append(QPointF(wp.x, wp.y));
                }
                cp.internalSeamPrimWorld[ik] = std::move(primW);
                cp.internalSeamSecWorld[ik] = std::move(secW);
            }
        }

        cacheIndexById_[piece.id] = cachedPieces_.size();
        cachedPieces_.push_back(std::move(cp));
    }

    cachedChordTol_ = chordTolMm;
    cacheDirty_ = false;
}

QColor CadCanvasWidget::fabricFillColor(const std::string& fabricType, bool selected) const {
    const QColor base = FabricColorPalette::resolve(history_.document(), fabricType);
    if (darkCanvas_) {
        QColor c = base;
        c.setAlpha(selected ? 88 : (FabricColorPalette::isUnassigned(fabricType) ? 46 : 42));
        return c;
    }
    QColor c = base.lighter(145);
    c.setAlpha(selected ? 180 : 150);
    return c;
}

void CadCanvasWidget::drawGridAndAxes(QPainter& p, const BBox& viewWorld) {
    const double stepMm = niceGridStepMm(zoom_);
    const double minorMm = stepMm * 0.25;

    const QColor minorCol = darkCanvas_ ? QColor("#232A35") : QColor(240, 242, 245);
    const QColor majorCol = darkCanvas_ ? QColor("#2F3847") : QColor(222, 226, 232);
    const QColor axisCol  = darkCanvas_ ? QColor("#3D5B7A") : QColor(15, 108, 189, 95);

    const double startXMinor = std::floor(viewWorld.minX / minorMm) * minorMm;
    const double startYMinor = std::floor(viewWorld.minY / minorMm) * minorMm;
    if ((viewWorld.width() / minorMm) < 160 && (viewWorld.height() / minorMm) < 160) {
        QPen pen(minorCol, 1.0);
        pen.setCosmetic(true);
        p.setPen(pen);
        for (double x = startXMinor; x <= viewWorld.maxX; x += minorMm) {
            const qreal sx = width() * 0.5 + (x - camCenter_.x) * zoom_;
            p.drawLine(QPointF(sx, 20), QPointF(sx, height()));
        }
        for (double y = startYMinor; y <= viewWorld.maxY; y += minorMm) {
            const qreal sy = height() * 0.5 - (y - camCenter_.y) * zoom_;
            p.drawLine(QPointF(24, sy), QPointF(width(), sy));
        }
    }

    const double startX = std::floor(viewWorld.minX / stepMm) * stepMm;
    const double startY = std::floor(viewWorld.minY / stepMm) * stepMm;
    QPen majPen(majorCol, 1.0);
    majPen.setCosmetic(true);
    p.setPen(majPen);
    for (double x = startX; x <= viewWorld.maxX; x += stepMm) {
        const qreal sx = width() * 0.5 + (x - camCenter_.x) * zoom_;
        p.drawLine(QPointF(sx, 20), QPointF(sx, height()));
    }
    for (double y = startY; y <= viewWorld.maxY; y += stepMm) {
        const qreal sy = height() * 0.5 - (y - camCenter_.y) * zoom_;
        p.drawLine(QPointF(24, sy), QPointF(width(), sy));
    }

    // Origin axes
    const QPointF origin = worldToScreen({0, 0});
    QPen axPen(axisCol, 1.25);
    axPen.setCosmetic(true);
    p.setPen(axPen);
    if (origin.x() >= 24 && origin.x() <= width())
        p.drawLine(QPointF(origin.x(), 20), QPointF(origin.x(), height()));
    if (origin.y() >= 20 && origin.y() <= height())
        p.drawLine(QPointF(24, origin.y()), QPointF(width(), origin.y()));
}

void CadCanvasWidget::drawRulers(QPainter& p) {
    const int rulerTopH = 20;
    const int rulerLeftW = 24;
    const QColor rulerBg = darkCanvas_ ? QColor(34, 38, 45) : QColor(246, 246, 246);
    const QColor borderCol = darkCanvas_ ? QColor(62, 68, 78) : QColor(220, 220, 220);
    const QColor textCol = darkCanvas_ ? QColor(170, 178, 190) : QColor(110, 110, 110);

    p.fillRect(0, 0, width(), rulerTopH, rulerBg);
    p.fillRect(0, 0, rulerLeftW, height(), rulerBg);
    p.setPen(borderCol);
    p.drawLine(0, rulerTopH, width(), rulerTopH);
    p.drawLine(rulerLeftW, 0, rulerLeftW, height());

    const double stepMm = niceGridStepMm(zoom_);
    const Vec2 topLeftW = screenToWorld(QPointF(rulerLeftW, rulerTopH));
    const Vec2 botRightW = screenToWorld(QPointF(width(), height()));

    QFont rf = font();
    rf.setPointSizeF(8.0);
    p.setFont(rf);
    p.setPen(textCol);

    const double sx0 = std::floor(topLeftW.x / stepMm) * stepMm;
    for (double x = sx0; x <= botRightW.x; x += stepMm) {
        const qreal px = width() * 0.5 + (x - camCenter_.x) * zoom_;
        if (px < rulerLeftW) continue;
        p.drawLine(QPointF(px, rulerTopH - 5), QPointF(px, rulerTopH));
        p.drawText(QPointF(px + 2, 13), QString::number(qRound(x)));
    }
    const double sy0 = std::floor(botRightW.y / stepMm) * stepMm;
    for (double y = sy0; y <= topLeftW.y; y += stepMm) {
        const qreal py = height() * 0.5 - (y - camCenter_.y) * zoom_;
        if (py < rulerTopH) continue;
        p.drawLine(QPointF(rulerLeftW - 5, py), QPointF(rulerLeftW, py));
        p.save();
        p.translate(10, py - 2);
        p.rotate(-90);
        p.drawText(QPointF(0, 0), QString::number(qRound(y)));
        p.restore();
    }
    p.fillRect(0, 0, rulerLeftW, rulerTopH, rulerBg);
    p.setPen(textCol);
    p.drawText(QRect(0, 0, rulerLeftW, rulerTopH), Qt::AlignCenter, "mm");
}

void CadCanvasWidget::drawOriginalDiffOverlay(QPainter& p, const BBox& viewWorld) {
    if (diffDirty_) {
        cachedDiffs_ = history_.computeOriginalDiff();
        diffDirty_ = false;
    }
    QPen ghostPen(QColor(232, 93, 4, 210), 1.4, Qt::DashLine);
    ghostPen.setCosmetic(true);
    p.setPen(ghostPen);
    p.setBrush(QColor(232, 93, 4, 22));

    QTransform worldToScr;
    worldToScr.translate(width() * 0.5, height() * 0.5);
    worldToScr.scale(zoom_, -zoom_);
    worldToScr.translate(-camCenter_.x, -camCenter_.y);

    p.save();
    p.setTransform(worldToScr);
    for (const auto& d : cachedDiffs_) {
        if (d.originalWorldPoly.size() < 2) continue;
        BBox bb = pds::geo::computeBBox(d.originalWorldPoly);
        if (!bb.intersects(viewWorld)) continue;
        p.drawPolygon(toQPoly(d.originalWorldPoly));
    }
    p.restore();

    // Displacement badges
    QFont bf = font();
    bf.setPointSizeF(8.5);
    bf.setBold(true);
    p.setFont(bf);
    for (const auto& d : cachedDiffs_) {
        if (d.maxDisplacementMm < 0.05 || d.currentWorldPoly.empty()) continue;
        BBox bb = pds::geo::computeBBox(d.currentWorldPoly);
        if (!bb.intersects(viewWorld)) continue;
        QPointF sp = worldToScreen(bb.center());
        drawCosmeticText(p, QPointF(sp.x(), sp.y() + 20),
                         QStringLiteral("Δ%1mm").arg(d.maxDisplacementMm, 0, 'f', 1),
                         QColor("#A33800"), QColor(255, 240, 224, 230), true);
    }
}

void CadCanvasWidget::drawPieceDetails(QPainter& p, const Piece& piece, const CachedPiece& cache) {
    const double screenW = cache.worldBBox.width() * zoom_;
    const double screenH = cache.worldBBox.height() * zoom_;
    const bool detailed = (screenW > 28.0 || screenH > 28.0);
    if (!detailed) return;

    const auto& sel = tools_.selection();

    // Grainline
    if (viewFlags_.showGrainline && piece.grainline.visible) {
        const QPointF gs = worldToScreen(piece.transform.apply(piece.grainline.start));
        const QPointF ge = worldToScreen(piece.transform.apply(piece.grainline.end));
        const QColor gCol = darkCanvas_ ? QColor(124, 196, 255, 190) : QColor(15, 108, 189, 170);
        p.setPen(buildCosmeticPen(gCol, lineStyleConfig_.grainline, lineStyleConfig_.dashScale));
        p.drawLine(gs, ge);
        const QPointF dir = ge - gs;
        const double len = std::hypot(dir.x(), dir.y());
        if (len > 14.0) {
            const QPointF u = dir / len;
            const QPointF n(-u.y(), u.x());
            const double ah = 6.5;
            p.drawLine(ge, ge - u * ah + n * 3.5);
            p.drawLine(ge, ge - u * ah - n * 3.5);
            if (piece.grainline.constraint != pds::geo::GrainConstraint::Lock0) {
                p.drawLine(gs, gs + u * ah + n * 3.5);
                p.drawLine(gs, gs + u * ah - n * 3.5);
            }
        }
    }

    // Track line comparison ghosts (Alt+T snapshots)
    if (viewFlags_.showTrackLines && !piece.trackLines.empty()) {
        QPen trackPen(darkCanvas_ ? QColor(56, 217, 192, 185) : QColor(15, 118, 110, 175),
                      1.25, Qt::DashDotLine);
        trackPen.setCosmetic(true);
        p.setPen(trackPen);
        p.setBrush(Qt::NoBrush);
        for (const auto& tr : piece.trackLines) {
            if (tr.localPolyline.size() < 2) continue;
            QPolygonF poly;
            poly.reserve(static_cast<int>(tr.localPolyline.size()));
            for (const auto& lp : tr.localPolyline) {
                poly.append(worldToScreen(piece.transform.apply(lp)));
            }
            if (tr.closed && poly.size() >= 3) p.drawPolygon(poly);
            else p.drawPolyline(poly);
        }
    }

    // Parameterized Darts: cap fold lines + apex stop drill highlight
    if (viewFlags_.showDarts && !piece.darts.empty()) {
        auto findPtPos = [&](EntityId ptId, Vec2& out) -> bool {
            for (const auto& cp : piece.boundary) {
                if (cp.id == ptId) { out = cp.pos; return true; }
            }
            return false;
        };
        QPen dartFoldPen(darkCanvas_ ? QColor("#C084FC") : QColor("#7E22CE"), 1.35, Qt::DashLine);
        dartFoldPen.setCosmetic(true);
        QPen dartCapPen(darkCanvas_ ? QColor("#F2B84B") : QColor("#B45309"), 1.65, Qt::SolidLine);
        dartCapPen.setCosmetic(true);

        for (const auto& d : piece.darts) {
            const QPointF apexS = worldToScreen(piece.transform.apply(d.apexLocal));
            Vec2 l1{}, l2{}, cap{};
            const bool hasL1 = findPtPos(d.leg1PointId, l1);
            const bool hasL2 = findPtPos(d.leg2PointId, l2);
            const bool hasCap = findPtPos(d.capPointId, cap);

            p.setPen(dartFoldPen);
            if (hasL1) p.drawLine(apexS, worldToScreen(piece.transform.apply(l1)));
            if (hasL2) p.drawLine(apexS, worldToScreen(piece.transform.apply(l2)));
            if (d.hasCap && hasCap) {
                const QPointF capS = worldToScreen(piece.transform.apply(cap));
                p.setPen(dartCapPen);
                if (hasL1) p.drawLine(worldToScreen(piece.transform.apply(l1)), capS);
                if (hasL2) p.drawLine(capS, worldToScreen(piece.transform.apply(l2)));
                p.setPen(dartFoldPen);
                p.drawLine(apexS, capS);
            }
            // Apex stop drill ring
            p.setPen(QPen(darkCanvas_ ? QColor("#F472B6") : QColor("#BE185D"), 1.4));
            p.setBrush(darkCanvas_ ? QColor(244, 114, 182, 55) : QColor(190, 24, 93, 35));
            p.drawEllipse(apexS, 4.0, 4.0);
        }
        p.setBrush(Qt::NoBrush);
    }

    // Parameterized Pleats: zigzag cap highlight & fold crease dashed lines
    if (viewFlags_.showPleats && !piece.pleats.empty()) {
        QPen creasePen(darkCanvas_ ? QColor("#38BDF8") : QColor("#0284C7"), 1.25, Qt::DashLine);
        creasePen.setCosmetic(true);
        QPen capPen(darkCanvas_ ? QColor("#F59E0B") : QColor("#D97706"), 1.75, Qt::SolidLine);
        capPen.setCosmetic(true);
        for (const auto& pl : piece.pleats) {
            const QPointF topS = worldToScreen(piece.transform.apply(pl.topAnchorLocal));
            const QPointF botS = worldToScreen(piece.transform.apply(pl.bottomAnchorLocal));
            p.setPen(creasePen);
            p.drawLine(topS, botS);
            // Direction arrow at top anchor showing fold direction
            const QPointF dir = topS - botS;
            const double dlen = std::hypot(dir.x(), dir.y());
            if (dlen > 8.0) {
                const QPointF u = dir / dlen;
                const QPointF n(-u.y(), u.x());
                const double sgn = pl.foldRight ? 1.0 : -1.0;
                const QPointF mid = (topS + botS) * 0.5;
                p.setPen(capPen);
                if (pl.kind == pds::geo::PleatKind::Box) {
                    p.drawLine(mid, mid + n * 7.0);
                    p.drawLine(mid, mid - n * 7.0);
                } else if (pl.kind == pds::geo::PleatKind::InvertedBox) {
                    p.drawLine(mid + n * 7.0, mid);
                    p.drawLine(mid - n * 7.0, mid);
                } else {
                    const QPointF tip = mid + n * (sgn * 8.0);
                    p.drawLine(mid - n * (sgn * 4.0), tip);
                    p.drawLine(tip, tip - n * (sgn * 3.0) + u * 3.0);
                    p.drawLine(tip, tip - n * (sgn * 3.0) - u * 3.0);
                }
            }
            // Highlight zigzag pleat cap polyline on contour when open
            if (pl.isOpen && pl.capPointIds.size() >= 2) {
                QPolygonF capPoly;
                for (EntityId cid : pl.capPointIds) {
                    for (const auto& cp : piece.boundary) {
                        if (cp.id == cid) {
                            capPoly.append(worldToScreen(piece.transform.apply(cp.pos)));
                            break;
                        }
                    }
                }
                if (capPoly.size() >= 2) {
                    p.setPen(capPen);
                    p.drawPolyline(capPoly);
                }
            }
        }
    }

    // Notches (all 6 types: V / U / BOX / T / I / L)
    if (viewFlags_.showNotches) {
        const QColor notchCol = darkCanvas_ ? QColor(255, 179, 71) : QColor(202, 80, 16);
        p.setPen(buildCosmeticPen(notchCol, lineStyleConfig_.notchLine, lineStyleConfig_.dashScale));
        p.setBrush(Qt::NoBrush);
        for (const auto& nt : piece.notches) {
            const auto localPolys = pds::geo::notchLocalPolylines(piece, nt, false);
            for (const auto& lp : localPolys) {
                if (lp.size() < 2) continue;
                QPainterPath path;
                path.moveTo(worldToScreen(piece.transform.apply(lp.front())));
                for (size_t i = 1; i < lp.size(); ++i) {
                    path.lineTo(worldToScreen(piece.transform.apply(lp[i])));
                }
                p.drawPath(path);
            }
        }
    }

    // Drill holes
    if (viewFlags_.showDrills) {
        const QColor drillCol = darkCanvas_ ? QColor(255, 118, 117) : QColor(196, 43, 28);
        p.setPen(buildCosmeticPen(drillCol, lineStyleConfig_.drillLine, lineStyleConfig_.dashScale));
        p.setBrush(Qt::NoBrush);
        for (const auto& dh : piece.drillHoles) {
            const QPointF c = worldToScreen(piece.transform.apply(dh.pos));
            const double r = std::clamp(dh.radiusMm * zoom_, 3.0, 12.0);
            p.drawEllipse(c, r, r);
            p.drawLine(c + QPointF(-r - 2, 0), c + QPointF(r + 2, 0));
            p.drawLine(c + QPointF(0, -r - 2), c + QPointF(0, r + 2));
        }
    }

    // Segment selection highlight & CompareLength highlighted segments
    for (const auto& sr : sel.segments) {
        if (sr.pieceId != piece.id) continue;
        if (sr.segIdx < 0 || sr.segIdx >= static_cast<int>(piece.boundary.size())) continue;
        const int n = static_cast<int>(piece.boundary.size());
        const Vec2 a = piece.transform.apply(piece.boundary[sr.segIdx].pos);
        const Vec2 b = piece.transform.apply(piece.boundary[(sr.segIdx + 1) % n].pos);
        p.setPen(buildCosmeticPen(QColor("#0F6CBD"), lineStyleConfig_.primaryOutline, lineStyleConfig_.dashScale, true, 1.4));
        p.drawLine(worldToScreen(a), worldToScreen(b));
    }
    for (const auto& ht : highlightedSegments_) {
        if (ht.pieceId != piece.id) continue;
        if (ht.segIdx < 0 || ht.segIdx >= static_cast<int>(piece.boundary.size())) continue;
        const int n = static_cast<int>(piece.boundary.size());
        const Vec2 a = piece.transform.apply(piece.boundary[ht.segIdx].pos);
        const Vec2 b = piece.transform.apply(piece.boundary[(ht.segIdx + 1) % n].pos);
        p.setPen(QPen(QColor("#10B981"), 3.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(worldToScreen(a), worldToScreen(b));
    }

    // Segment length badges (F8)
    if ((showSegLengths_ || viewFlags_.showSegmentLengths) && screenW > 55.0) {
        QFont lf = font();
        lf.setPointSizeF(8.0);
        p.setFont(lf);
        const int n = static_cast<int>(piece.boundary.size());
        for (int i = 0; i < n && i < 64; ++i) {
            const Vec2 a = piece.transform.apply(piece.boundary[i].pos);
            const Vec2 b = piece.transform.apply(piece.boundary[(i + 1) % n].pos);
            const double len = pds::geo::segmentArcLength(piece, i);
            if (len < 12.0) continue;
            const QPointF mid = worldToScreen((a + b) * 0.5);
            drawCosmeticText(p, mid, QString::number(len, 'f', 1),
                             darkCanvas_ ? QColor("#E5F0FA") : QColor("#0A4D86"),
                             darkCanvas_ ? QColor(28, 36, 48, 220) : QColor(255, 255, 255, 225), true);
        }
    }

    // Control points (only when piece is reasonably sized or selected)
    const bool showPts = (screenW > 65.0 || sel.pieceIds.count(piece.id));
    if (showPts && piece.boundary.size() <= 160) {
        QFont nf = font();
        nf.setPointSizeF(7.2);
        for (size_t pi = 0; pi < piece.boundary.size(); ++pi) {
            const auto& cp = piece.boundary[pi];
            const bool isSel = sel.points.count({piece.id, cp.id}) > 0;
            const QPointF sp = worldToScreen(piece.transform.apply(cp.pos));
            if (isSel) {
                p.setPen(QPen(QColor("#FFFFFF"), 1.6));
                p.setBrush(QColor("#0F6CBD"));
                if (cp.isCurve) {
                    p.drawEllipse(sp, 5.0, 5.0);
                } else {
                    p.drawRect(QRectF(sp.x() - 4.6, sp.y() - 4.6, 9.2, 9.2));
                }
            } else if (cp.isCurve) {
                p.setPen(QPen(QColor("#0F6CBD"), 1.1));
                p.setBrush(darkCanvas_ ? QColor("#1E2228") : QColor("#FFFFFF"));
                p.drawEllipse(sp, 2.7, 2.7);
            } else {
                p.setPen(QPen(darkCanvas_ ? QColor("#D0D7DE") : QColor("#323130"), 1.1));
                p.setBrush(darkCanvas_ ? QColor("#2D333B") : QColor("#FFFFFF"));
                p.drawRect(QRectF(sp.x() - 2.6, sp.y() - 2.6, 5.2, 5.2));
            }
            if (viewFlags_.showPointNumbers && screenW > 90.0) {
                p.setFont(nf);
                p.setPen(darkCanvas_ ? QColor("#94A3B8") : QColor("#475569"));
                p.drawText(sp + QPointF(5.0, -4.0), QString::number(pi + 1));
            }
        }
    }

    // Piece label at centroid with crisp translucent pill background so grainlines never obscure text
    if (screenW > 40.0) {
        const QPointF c = worldToScreen({cache.worldCentroid.x(), cache.worldCentroid.y()});
        const QString title = QString::fromStdString(piece.name) + (piece.locked ? QStringLiteral(" [锁]") : QString());
        const QString modeTag = piece.seamVisible
            ? (piece.isCutLinePrimary ? QStringLiteral(" · 毛样·内缝") : QStringLiteral(" · 净样·外缝"))
            : QString();
        const QString sub = QString("%1 ×%2%3%4")
                                .arg(QString::fromStdString(piece.fabricType))
                                .arg(piece.quantityPerSet)
                                .arg(piece.isPairMirrored ? QStringLiteral(" 对称") : QString())
                                .arg(modeTag);
        const bool showSub = (screenH > 38.0);
        QFont tf = font();
        tf.setPointSizeF(std::clamp(screenW * 0.055, 8.5, 11.0));
        tf.setBold(true);
        QFont sf = font();
        sf.setPointSizeF(7.6);
        const QFontMetricsF fmT(tf);
        const QFontMetricsF fmS(sf);
        const qreal pw = std::max(fmT.horizontalAdvance(title), showSub ? fmS.horizontalAdvance(sub) : 0.0) + 12.0;
        const qreal ph = showSub ? (fmT.height() + fmS.height() + 4.0) : (fmT.height() + 4.0);
        const QRectF pillRect(c.x() - pw * 0.5, c.y() - ph * 0.5, pw, ph);
        p.setPen(Qt::NoPen);
        const QColor pillBg = piece.isCutLinePrimary
            ? (darkCanvas_ ? QColor(20, 46, 74, 220) : QColor(229, 240, 250, 232))
            : (darkCanvas_ ? QColor(30, 34, 40, 210) : QColor(255, 255, 255, 218));
        p.setBrush(pillBg);
        p.drawRoundedRect(pillRect, 4.0, 4.0);

        p.setFont(tf);
        p.setPen(darkCanvas_ ? QColor("#E6EDF3") : QColor("#1B1A19"));
        p.drawText(QRectF(pillRect.x(), pillRect.y() + 1, pw, fmT.height()), Qt::AlignCenter, title);
        if (showSub) {
            p.setFont(sf);
            p.setPen(piece.isCutLinePrimary
                ? (darkCanvas_ ? QColor("#7CC4FF") : QColor("#0F6CBD"))
                : (darkCanvas_ ? QColor("#9BA3B0") : QColor("#605E5C")));
            p.drawText(QRectF(pillRect.x(), pillRect.y() + fmT.height() + 1, pw, fmS.height()), Qt::AlignCenter, sub);
        }
    }

    // Piece text annotations
    if (viewFlags_.showTexts && screenW > 45.0) {
        for (const auto& tx : piece.texts) {
            const QPointF sp = worldToScreen(piece.transform.apply(tx.pos));
            QFont af = font();
            af.setPointSizeF(std::clamp(tx.fontSizeMm * zoom_ * 0.65, 7.5, 14.0));
            p.setFont(af);
            p.setPen(darkCanvas_ ? QColor("#A5D6FF") : QColor("#2B579A"));
            p.drawText(sp, QString::fromStdString(tx.text));
        }
    }
}

void CadCanvasWidget::drawConstraintsOverlay(QPainter& p, const BBox& viewWorld) {
    Q_UNUSED(viewWorld);
    if (!viewFlags_.showConstraints) return;
    const auto& doc = history_.document();
    if (doc.equalConstraints.empty() && doc.pointConnections.empty()) return;

    p.save();
    QFont cf = font();
    cf.setPointSizeF(8.0);
    cf.setBold(true);
    p.setFont(cf);

    // 1. Equal Segment Constraints (emerald dashed bridge + "=" badge)
    QPen eqPen(darkCanvas_ ? QColor("#4EC994") : QColor("#059669"), 1.5, Qt::DashLine);
    eqPen.setCosmetic(true);
    for (const auto& ec : doc.equalConstraints) {
        if (!ec.enabled || ec.targets.size() < 2) continue;
        std::vector<QPointF> mids;
        for (const auto& t : ec.targets) {
            const auto* pc = doc.findPiece(t.pieceId);
            if (!pc || !pc->visible || !pc->inWorkspace) continue;
            if (t.segIdx < 0 || t.segIdx >= static_cast<int>(pc->boundary.size())) continue;
            const int n = static_cast<int>(pc->boundary.size());
            const Vec2 a = pc->transform.apply(pc->boundary[t.segIdx].pos);
            const Vec2 b = pc->transform.apply(pc->boundary[(t.segIdx + 1) % n].pos);
            mids.push_back(worldToScreen((a + b) * 0.5));
        }
        for (size_t i = 1; i < mids.size(); ++i) {
            p.setPen(eqPen);
            p.drawLine(mids[0], mids[i]);
            const QPointF mid = (mids[0] + mids[i]) * 0.5;
            drawCosmeticText(p, mid, QStringLiteral("="),
                             darkCanvas_ ? QColor("#A7F3D0") : QColor("#065F46"),
                             darkCanvas_ ? QColor(16, 62, 46, 225) : QColor(209, 250, 229, 238), true);
        }
    }

    // 2. Cross-Piece Point Connections (cyan solid/dash link + anchor rings)
    QPen ptPen(darkCanvas_ ? QColor("#38BDF8") : QColor("#0284C7"), 1.5, Qt::DotLine);
    ptPen.setCosmetic(true);
    for (const auto& pc : doc.pointConnections) {
        if (!pc.enabled) continue;
        const auto* pA = doc.findPiece(pc.pieceA);
        const auto* pB = doc.findPiece(pc.pieceB);
        if (!pA || !pB || !pA->visible || !pB->visible || !pA->inWorkspace || !pB->inWorkspace) continue;
        Vec2 posA{}, posB{};
        bool fA = false, fB = false;
        for (const auto& cp : pA->boundary) if (cp.id == pc.pointA) { posA = pA->transform.apply(cp.pos); fA = true; break; }
        for (const auto& cp : pB->boundary) if (cp.id == pc.pointB) { posB = pB->transform.apply(cp.pos); fB = true; break; }
        if (!fA || !fB) continue;
        const QPointF sA = worldToScreen(posA);
        const QPointF sB = worldToScreen(posB);
        p.setPen(ptPen);
        p.drawLine(sA, sB);
        p.setPen(QPen(darkCanvas_ ? QColor("#7DD3FC") : QColor("#0369A1"), 1.6));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(sA, 5.5, 5.5);
        p.drawEllipse(sB, 5.5, 5.5);
    }
    p.restore();
}

void CadCanvasWidget::drawToolOverlays(QPainter& p) {
    const auto& prev = tools_.preview();

    // Explicit unmistakable long-dash pattern {7, 5} for secondary seam/sew outline
    static const QVector<qreal> kLongDash{7.0, 5.0};

    // Authentic Continuous Walk ghost piece + trails + contact crosshair + floating HUD
    if (prev.hasWalkGhost && prev.walkPieceId != pds::geo::kInvalidId) {
        const auto* piece = history_.document().findPiece(prev.walkPieceId);
        if (piece) {
            auto localSew = pds::geo::tessellateBoundary(piece->boundary, true, 0.7);
            auto localCut = piece->cachedSeamOutline.empty() ? localSew : piece->cachedSeamOutline;
            if (piece->isCutLinePrimary) {
                std::swap(localSew, localCut);
            }
            QPolygonF ghostCut, ghostSew;
            ghostCut.reserve(static_cast<int>(localCut.size()));
            for (const auto& lp : localCut) ghostCut.append(worldToScreen(prev.walkTransform.apply(lp)));
            ghostSew.reserve(static_cast<int>(localSew.size()));
            for (const auto& lp : localSew) ghostSew.append(worldToScreen(prev.walkTransform.apply(lp)));

            if (ghostCut.size() >= 3) {
                p.setBrush(QColor(15, 108, 189, 44));
                if (piece->isCutLinePrimary) {
                    QPen cp(QColor("#1B1A19"), 2.0, Qt::SolidLine);
                    p.setPen(cp);
                } else {
                    QPen cp(QColor("#D83B01"), 1.6, Qt::CustomDashLine);
                    cp.setDashPattern(kLongDash);
                    p.setPen(cp);
                }
                p.drawPolygon(ghostCut);
            }
            if (ghostSew.size() >= 3) {
                p.setBrush(Qt::NoBrush);
                if (piece->isCutLinePrimary) {
                    QPen sp(QColor("#0F6CBD"), 1.6, Qt::CustomDashLine);
                    sp.setDashPattern(kLongDash);
                    p.setPen(sp);
                } else {
                    QPen sp(QColor("#0F4C81"), 2.0, Qt::SolidLine);
                    p.setPen(sp);
                }
                p.drawPolygon(ghostSew);
            }

            // Transformed grainline
            if (piece->grainline.visible) {
                const QPointF gs = worldToScreen(prev.walkTransform.apply(piece->grainline.start));
                const QPointF ge = worldToScreen(prev.walkTransform.apply(piece->grainline.end));
                p.setPen(QPen(QColor(15, 108, 189, 175), 1.3));
                p.drawLine(gs, ge);
            }

            // Transformed notches (all 6 types)
            p.setPen(QPen(QColor("#CA5010"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            for (const auto& nt : piece->notches) {
                const auto localPolys = pds::geo::notchLocalPolylines(*piece, nt, false);
                for (const auto& lp : localPolys) {
                    if (lp.size() < 2) continue;
                    QPainterPath path;
                    path.moveTo(worldToScreen(prev.walkTransform.apply(lp.front())));
                    for (size_t i = 1; i < lp.size(); ++i) {
                        path.lineTo(worldToScreen(prev.walkTransform.apply(lp[i])));
                    }
                    p.drawPath(path);
                }
            }
        }

        // Bright green trail along stationary piece contour
        if (prev.walkTrailStationary.size() >= 2) {
            QPolygonF trailS;
            trailS.reserve(static_cast<int>(prev.walkTrailStationary.size()));
            for (const auto& pt : prev.walkTrailStationary) trailS.append(worldToScreen(pt));
            p.setPen(QPen(QColor("#10B981"), 3.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(trailS);
        }

        // Bright orange trail along walking piece contour
        if (prev.walkTrailWalking.size() >= 2) {
            QPolygonF trailW;
            trailW.reserve(static_cast<int>(prev.walkTrailWalking.size()));
            for (const auto& pt : prev.walkTrailWalking) trailW.append(worldToScreen(pt));
            p.setPen(QPen(QColor("#F97316"), 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(trailW);
        }

        // Authentic Optitex PDS contact marker:
        // - Click 2 (walkShowRedX == false): bright RED DOT (●)
        // - Click 3+ (walkShowRedX == true): BIG RED X (like real PDS 19!)
        const QPointF cp = worldToScreen(prev.walkContactWorld);
        if (prev.walkShowRedX) {
            p.setPen(QPen(QColor(255, 255, 255, 225), 5.6, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(cp + QPointF(-12, -12), cp + QPointF(12, 12));
            p.drawLine(cp + QPointF(-12, 12), cp + QPointF(12, -12));
            p.setPen(QPen(QColor("#E11D48"), 3.0, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(cp + QPointF(-12, -12), cp + QPointF(12, 12));
            p.drawLine(cp + QPointF(-12, 12), cp + QPointF(12, -12));
        } else {
            p.setPen(QPen(QColor("#FFFFFF"), 2.0));
            p.setBrush(QColor("#DC2626"));
            p.drawEllipse(cp, 6.2, 6.2);
        }

        // Crisp floating HUD pill showing walked arc & shortcuts
        const QString hud = QString::fromStdString(prev.walkHudText.empty() ? prev.statusMessage : prev.walkHudText);
        if (!hud.isEmpty()) {
            QFont hf = font();
            hf.setBold(true);
            hf.setPointSizeF(9.0);
            p.setFont(hf);
            const QFontMetricsF fm(hf);
            const qreal hw = fm.horizontalAdvance(hud) + 20.0;
            const qreal hh = fm.height() + 10.0;
            const qreal hx = std::clamp(cp.x() - hw * 0.5, 32.0, std::max(32.0, width() - hw - 12.0));
            const qreal hy = std::clamp(cp.y() - hh - 20.0, 28.0, std::max(28.0, height() - hh - 56.0));
            const QRectF hr(hx, hy, hw, hh);
            p.setPen(QPen(QColor("#0F6CBD"), 1.4));
            p.setBrush(QColor(255, 255, 255, 244));
            p.drawRoundedRect(hr, 6.0, 6.0);
            p.setPen(QColor("#0A4D86"));
            p.drawText(hr, Qt::AlignCenter, hud);
        }
    }

    // Rubber band line/polygon
    if (prev.hasRubberBand && !prev.rubberPoints.empty()) {
        QPolygonF rb;
        rb.reserve(static_cast<int>(prev.rubberPoints.size()));
        for (const auto& pt : prev.rubberPoints) rb.append(worldToScreen(pt));
        p.setPen(QPen(QColor("#0F6CBD"), 1.8, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        if (prev.rubberClosed && rb.size() >= 3) p.drawPolygon(rb);
        else p.drawPolyline(rb);
        for (const auto& sp : rb) {
            p.setBrush(QColor("#0F6CBD"));
            p.drawEllipse(sp, 3.0, 3.0);
        }
    }

    // Measure line
    if (prev.hasMeasureLine) {
        const QPointF a = worldToScreen(prev.measureA);
        const QPointF b = worldToScreen(prev.measureB);
        p.setPen(QPen(QColor("#107C10"), 2.0));
        p.drawLine(a, b);
        p.setBrush(QColor("#107C10"));
        p.drawEllipse(a, 3.5, 3.5);
        p.drawEllipse(b, 3.5, 3.5);
        QFont mf = font();
        mf.setBold(true);
        mf.setPointSizeF(9.5);
        p.setFont(mf);
        drawCosmeticText(p, (a + b) * 0.5 + QPointF(0, -14),
                         QString::fromStdString(prev.measureLabel),
                         QColor("#107C10"), QColor(255, 255, 255, 240), true);
    }

    // Walk Click-1 anchor marker (bright RED DOT ● matching real Optitex PDS 19!)
    if (prev.hasWalkPick1) {
        const QPointF p1 = worldToScreen(prev.walkPick1PosWorld);
        p.setPen(QPen(QColor("#FFFFFF"), 2.0));
        p.setBrush(QColor("#DC2626"));
        p.drawEllipse(p1, 6.5, 6.5);
        QFont bf = font();
        bf.setBold(true);
        bf.setPointSizeF(8.5);
        p.setFont(bf);
        drawCosmeticText(p, p1 + QPointF(0, -18), QStringLiteral("移动片起点"),
                         QColor("#991B1B"), QColor(254, 242, 242, 244), true);
    }

    // Hover / Snap preview
    if (prev.hasHover && !prev.hasWalkGhost) {
        const auto& doc = history_.document();
        const auto* hPiece = doc.findPiece(prev.hoverPieceId);
        if (hPiece && prev.hoverKind == pds::geo::HitKind::Segment && prev.hoverSegIdx >= 0 &&
            prev.hoverSegIdx < static_cast<int>(hPiece->boundary.size())) {
            const int n = static_cast<int>(hPiece->boundary.size());
            const QPointF sa = worldToScreen(hPiece->transform.apply(hPiece->boundary[prev.hoverSegIdx].pos));
            const QPointF sb = worldToScreen(hPiece->transform.apply(hPiece->boundary[(prev.hoverSegIdx + 1) % n].pos));
            p.setPen(QPen(QColor(15, 108, 189, 195), 3.2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(sa, sb);
        }
        const QPointF hp = worldToScreen(prev.hoverPosWorld);
        if (prev.hoverKind == pds::geo::HitKind::Point) {
            p.setPen(QPen(QColor("#0F6CBD"), 2.0));
            p.setBrush(QColor(15, 108, 189, 48));
            p.drawEllipse(hp, 8.0, 8.0);
        } else {
            p.setPen(QPen(QColor("#EA580C"), 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawLine(hp + QPointF(-6, 0), hp + QPointF(6, 0));
            p.drawLine(hp + QPointF(0, -6), hp + QPointF(0, 6));
            p.drawEllipse(hp, 3.5, 3.5);
        }
        if (!prev.hoverLabel.empty()) {
            QFont hf = font();
            hf.setBold(true);
            hf.setPointSizeF(8.3);
            p.setFont(hf);
            drawCosmeticText(p, hp + QPointF(0, -18), QString::fromStdString(prev.hoverLabel),
                             QColor("#0A4D86"), QColor(255, 255, 255, 240), true);
        }
    }

    // Live Move HUD (ΔX, ΔY, L) + orange rubber-band vector during MovePoint click-move
    if (prev.hasMoveHud && !prev.moveHudText.empty()) {
        if (tools_.isClickMoveActive() && !tools_.selection().points.empty()) {
            const auto& pr = *tools_.selection().points.begin();
            if (const auto* pc = history_.document().findPiece(pr.pieceId)) {
                const int n = static_cast<int>(pc->boundary.size());
                for (int i = 0; i < n; ++i) {
                    if (pc->boundary[i].id == pr.pointId) {
                        const QPointF pPrev = worldToScreen(pc->transform.apply(pc->boundary[(i + n - 1) % n].pos));
                        const QPointF pCur = worldToScreen(pc->transform.apply(pc->boundary[i].pos));
                        const QPointF pNext = worldToScreen(pc->transform.apply(pc->boundary[(i + 1) % n].pos));
                        p.setPen(QPen(QColor("#E05A00"), 1.9, Qt::SolidLine));
                        p.drawLine(pPrev, pCur);
                        p.drawLine(pCur, pNext);
                        break;
                    }
                }
            }
        }
        const QPointF mp = worldToScreen(prev.moveHudPosWorld);
        QFont mf = font();
        mf.setBold(true);
        mf.setPointSizeF(8.6);
        p.setFont(mf);
        const QString txt = QString::fromStdString(prev.moveHudText);
        const QFontMetricsF fm(mf);
        const qreal mw = fm.horizontalAdvance(txt) + 16.0;
        const qreal mh = fm.height() + 8.0;
        const qreal mx = std::clamp(mp.x() + 14.0, 30.0, std::max(30.0, width() - mw - 12.0));
        const qreal my = std::clamp(mp.y() - mh - 12.0, 26.0, std::max(26.0, height() - mh - 52.0));
        const QRectF mr(mx, my, mw, mh);
        p.setPen(QPen(QColor("#0F6CBD"), 1.3));
        p.setBrush(QColor(255, 255, 255, 244));
        p.drawRoundedRect(mr, 5.0, 5.0);
        p.setPen(QColor("#0A4D86"));
        p.drawText(mr, Qt::AlignCenter, txt);
    }

    // Marquee selection box (blue solid = window, green dashed = crossing)
    if (prev.hasMarquee && prev.marqueeRect.valid()) {
        const QPointF p1 = worldToScreen({prev.marqueeRect.minX, prev.marqueeRect.maxY});
        const QPointF p2 = worldToScreen({prev.marqueeRect.maxX, prev.marqueeRect.minY});
        const QRectF r = QRectF(p1, p2).normalized();
        if (prev.marqueeCrossing) {
            p.setPen(QPen(QColor("#107C10"), 1.5, Qt::DashLine));
            p.setBrush(QColor(16, 124, 16, 28));
        } else {
            p.setPen(QPen(QColor("#0F6CBD"), 1.5, Qt::SolidLine));
            p.setBrush(QColor(15, 108, 189, 28));
        }
        p.drawRect(r);
    }
}

void CadCanvasWidget::drawSeamLegend(QPainter& p) {
    // Sleek compact top-right canvas legend pill with color swatch ticks
    const bool anyCutPrimary = std::any_of(
        history_.document().pieces.begin(), history_.document().pieces.end(),
        [](const Piece& pc) { return pc.visible && pc.isCutLinePrimary; });
    const QString text = anyCutPrimary
        ? QStringLiteral("实线=毛样主边   虚线=内缝份   F5切换")
        : QStringLiteral("实线=净样主边   虚线=外缝份   F5切换");
    const QColor solidCol = anyCutPrimary
        ? (darkCanvas_ ? QColor("#E6EDF3") : QColor("#1B1A19"))
        : (darkCanvas_ ? QColor("#A5D6FF") : QColor("#0F4C81"));
    const QColor dashCol = anyCutPrimary
        ? (darkCanvas_ ? QColor("#58A6FF") : QColor("#0F6CBD"))
        : (darkCanvas_ ? QColor("#FF8C5A") : QColor("#D83B01"));

    QFont f = font();
    f.setPointSizeF(8.3);
    f.setBold(true);
    p.setFont(f);
    const QFontMetricsF fm(f);
    const qreal w = fm.horizontalAdvance(text) + 54.0;
    const qreal h = 24.0;
    const QRectF r(width() - w - 12.0, 26.0, w, h);

    p.save();
    p.setPen(QPen(darkCanvas_ ? QColor("#4A5568") : QColor("#D1D1D1"), 1.0));
    p.setBrush(darkCanvas_ ? QColor(30, 34, 40, 232) : QColor(255, 255, 255, 238));
    p.drawRoundedRect(r, 12.0, 12.0);

    // Solid swatch
    const qreal yMid = r.center().y();
    CadLineSpec solidSwatchSpec = lineStyleConfig_.primaryOutline;
    solidSwatchSpec.widthPx = std::clamp(solidSwatchSpec.widthPx, 0.8, 2.6);
    p.setPen(buildCosmeticPen(solidCol, solidSwatchSpec, lineStyleConfig_.dashScale));
    p.drawLine(QPointF(r.left() + 10.0, yMid), QPointF(r.left() + 26.0, yMid));

    // Dash swatch
    CadLineSpec seamSwatchSpec = lineStyleConfig_.seamLine;
    seamSwatchSpec.widthPx = std::clamp(seamSwatchSpec.widthPx, 0.8, 2.4);
    p.setPen(buildCosmeticPen(dashCol, seamSwatchSpec, lineStyleConfig_.dashScale));
    p.drawLine(QPointF(r.left() + 30.0, yMid), QPointF(r.left() + 46.0, yMid));

    p.setPen(darkCanvas_ ? QColor("#E6EDF3") : QColor("#323130"));
    p.drawText(QRectF(r.left() + 50.0, r.top(), w - 56.0, h), Qt::AlignVCenter | Qt::AlignLeft, text);
    p.restore();
}

void CadCanvasWidget::drawCursorToolCompanion(QPainter& p) {
    if (!showCursorToolHint_ || (!cursorInside_ && !hasSyntheticCursor_)) return;

    const auto& info = pds::tools::toolInfo(tools_.activeTool());
    QString iconName = (info.iconId && info.iconId[0] != '\0') ? QString::fromLatin1(info.iconId) : QStringLiteral("select");

    const QString hint = QString::fromStdString(tools_.activeToolCursorHint());
    const QPointF anchor = cursorScreenPos_ + QPointF(18.0, 10.0);
    QFont f = font();
    f.setPointSizeF(8.3);
    p.setFont(f);
    const QFontMetricsF fm(f);
    const qreal pillW = 24.0 + (hint.isEmpty() ? 0.0 : fm.horizontalAdvance(hint) + 12.0);
    const qreal pillH = 24.0;
    const qreal px = std::clamp(anchor.x(), 28.0, std::max(28.0, width() - pillW - 10.0));
    const qreal py = std::clamp(anchor.y(), 26.0, std::max(26.0, height() - pillH - 48.0));
    const QRectF r(px, py, pillW, pillH);

    p.save();
    p.setPen(QPen(darkCanvas_ ? QColor("#3AA0FF") : QColor("#0F6CBD"), 1.0));
    p.setBrush(darkCanvas_ ? QColor(27, 32, 40, 224) : QColor(255, 255, 255, 236));
    p.drawRoundedRect(r, 6.0, 6.0);
    const QIcon ic = FluentTheme::makeSvgIcon(iconName, darkCanvas_ ? "#E6EAF0" : "#1B1A19", 16);
    ic.paint(&p, QRect(qRound(r.left() + 4), qRound(r.top() + 4), 16, 16));
    if (!hint.isEmpty()) {
        p.setPen(darkCanvas_ ? QColor("#E6EAF0") : QColor("#1B1A19"));
        p.drawText(QRectF(r.left() + 24.0, r.top(), pillW - 28.0, pillH), Qt::AlignVCenter | Qt::AlignLeft, hint);
    }
    p.restore();
}

void CadCanvasWidget::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QElapsedTimer timer;
    timer.start();

    const Vec2 topLeftW = screenToWorld(QPointF(0, 0));
    const Vec2 botRightW = screenToWorld(QPointF(width(), height()));
    BBox viewWorld;
    viewWorld.expand(topLeftW);
    viewWorld.expand(botRightW);

    const auto& doc = history_.document();
    const auto& sel = tools_.selection();
    const bool walkActive = tools_.preview().hasWalkGhost;
    const EntityId walkingOriginId = walkActive ? tools_.preview().walkPieceId : pds::geo::kInvalidId;

    // Fast cheap hash of dynamic scene state so cache is never stale even on direct doc/selection mutations
    uint64_t stateHash = 14695981039346656037ull;
    auto mix = [&](uint64_t v) {
        stateHash ^= v;
        stateHash *= 1099511628211ull;
    };
    mix(static_cast<uint64_t>(history_.cursor()));
    mix(static_cast<uint64_t>(history_.entries().size()));
    mix(static_cast<uint64_t>(doc.pieces.size()));
    mix(static_cast<uint64_t>(showSeam_ ? 1 : 0));
    mix(static_cast<uint64_t>(showSegLengths_ ? 1 : 0));
    mix(static_cast<uint64_t>(showOriginalDiff_ ? 1 : 0));
    mix(static_cast<uint64_t>(tools_.viewingHiddenSpace() ? 1 : 0));
    mix(static_cast<uint64_t>(
        (viewFlags_.showBoundary ? 1ull : 0ull) | (viewFlags_.showSeam ? 2ull : 0ull) |
        (viewFlags_.showInternals ? 4ull : 0ull) | (viewFlags_.showNotches ? 8ull : 0ull) |
        (viewFlags_.showDrills ? 16ull : 0ull) | (viewFlags_.showDarts ? 32ull : 0ull) |
        (viewFlags_.showPleats ? 64ull : 0ull) | (viewFlags_.showGrainline ? 128ull : 0ull) |
        (viewFlags_.showTexts ? 256ull : 0ull) | (viewFlags_.showTrackLines ? 512ull : 0ull) |
        (viewFlags_.showConstraints ? 1024ull : 0ull) | (viewFlags_.showPointNumbers ? 2048ull : 0ull) |
        (viewFlags_.showSegmentLengths ? 4096ull : 0ull) | (viewFlags_.showGrid ? 8192ull : 0ull)));
    mix(static_cast<uint64_t>(highlightedSegments_.size()));
    for (const auto& ht : highlightedSegments_) { mix(ht.pieceId); mix(static_cast<uint64_t>(ht.segIdx)); }
    mix(static_cast<uint64_t>(doc.equalConstraints.size()));
    mix(static_cast<uint64_t>(doc.pointConnections.size()));
    mix(lineStyleConfig_.hash());
    mix(static_cast<uint64_t>(walkActive ? 1 : 0));
    mix(static_cast<uint64_t>(walkingOriginId));
    mix(static_cast<uint64_t>(sel.pieceIds.size()));
    mix(static_cast<uint64_t>(sel.points.size()));
    mix(static_cast<uint64_t>(sel.segments.size()));
    mix(static_cast<uint64_t>(sel.internals.size()));
    for (const auto& pid : sel.pieceIds) mix(static_cast<uint64_t>(pid));
    for (const auto& pr : sel.points) { mix(pr.pieceId); mix(pr.pointId); }
    for (const auto& sr : sel.segments) { mix(sr.pieceId); mix(static_cast<uint64_t>(sr.segIdx)); }
    for (const auto& ir : sel.internals) { mix(ir.first); mix(ir.second); }
    for (const auto& pc : doc.pieces) {
        mix(pc.id);
        mix((pc.visible ? 1ull : 0ull) | (pc.seamVisible ? 2ull : 0ull) |
            (pc.isCutLinePrimary ? 4ull : 0ull) | (pc.inWorkspace ? 8ull : 0ull) |
            (pc.locked ? 16ull : 0ull) | (static_cast<uint64_t>(pc.trackLines.size()) << 8) |
            (static_cast<uint64_t>(pc.darts.size()) << 16) | (static_cast<uint64_t>(pc.pleats.size()) << 24));
    }

    const double dpr = devicePixelRatioF();
    const bool sceneStale = bgCache_.isNull() || cacheDirty_ ||
                            bgCacheSize_ != size() ||
                            std::fabs(bgCacheDpr_ - dpr) > 1e-3 ||
                            std::fabs(bgCacheZoom_ - zoom_) > 1e-6 ||
                            std::fabs(bgCacheCenter_.x - camCenter_.x) > 1e-4 ||
                            std::fabs(bgCacheCenter_.y - camCenter_.y) > 1e-4 ||
                            bgCacheDark_ != darkCanvas_ ||
                            cachedSceneVersion_ != sceneVersion_ ||
                            cachedSceneStateHash_ != stateHash;

    if (sceneStale) {
        bgCacheSize_ = size();
        bgCacheDpr_ = dpr;
        bgCacheCenter_ = camCenter_;
        bgCacheZoom_ = zoom_;
        bgCacheDark_ = darkCanvas_;
        cachedSceneVersion_ = sceneVersion_;
        cachedSceneStateHash_ = stateHash;

        bgCache_ = QPixmap(qRound(width() * dpr), qRound(height() * dpr));
        bgCache_.setDevicePixelRatio(dpr);
        const bool viewingHidden = tools_.viewingHiddenSpace();
        const QColor bg = viewingHidden
            ? (darkCanvas_ ? QColor("#14232B") : QColor("#E4EEF2"))
            : (darkCanvas_ ? QColor("#1B2028") : QColor("#FFFFFF"));
        bgCache_.fill(bg);

        QPainter sp(&bgCache_);
        if (viewFlags_.showGrid) {
            drawGridAndAxes(sp, viewWorld);
        }

        // Adaptive chord tolerance from current zoom level (sharp smooth curves even when zoomed in)
        const double chordTol = std::clamp(0.30 / std::max(0.01, zoom_), 0.05, 4.0);
        ensureCacheValid(chordTol);

        if (showOriginalDiff_) {
            drawOriginalDiffOverlay(sp, viewWorld);
        }

        // Fast world-space polygon pass with cosmetic pens & viewport BBox culling
        QTransform worldToScr;
        worldToScr.translate(width() * 0.5, height() * 0.5);
        worldToScr.scale(zoom_, -zoom_);
        worldToScr.translate(-camCenter_.x, -camCenter_.y);

        int visibleCount = 0;
        size_t totalVerts = 0;
        for (const auto& pc : doc.pieces) totalVerts += pc.boundary.size();
        const bool denseScene = (doc.pieces.size() > 40 || totalVerts > 5000) && (zoom_ <= 0.65);
        sp.setRenderHint(QPainter::Antialiasing, !denseScene);

        sp.save();
        sp.setTransform(worldToScr);

        QPen cutSecondaryPen = buildCosmeticPen(
            darkCanvas_ ? QColor("#FF8C5A") : QColor("#D83B01"),
            lineStyleConfig_.seamLine, lineStyleConfig_.dashScale, denseScene);
        QPen sewSecondaryPen = buildCosmeticPen(
            darkCanvas_ ? QColor("#58A6FF") : QColor("#0F6CBD"),
            lineStyleConfig_.seamLine, lineStyleConfig_.dashScale, denseScene);
        QPen primarySelectedPen = buildCosmeticPen(
            QColor("#0F6CBD"), lineStyleConfig_.primaryOutline, lineStyleConfig_.dashScale, false, 0.65);
        QPen intLinePen = buildCosmeticPen(
            darkCanvas_ ? QColor("#7CC4FF") : QColor("#2B6CB0"),
            lineStyleConfig_.internalLine, lineStyleConfig_.dashScale, denseScene);
        QPen dartPen = buildCosmeticPen(
            darkCanvas_ ? QColor("#D2A8FF") : QColor("#7A3E9D"),
            lineStyleConfig_.dartLine, lineStyleConfig_.dashScale, denseScene);

        std::vector<size_t> visibleIndices;
        visibleIndices.reserve(doc.pieces.size());

        const bool viewingHiddenSpace = tools_.viewingHiddenSpace();
        for (size_t i = 0; i < doc.pieces.size(); ++i) {
            const auto& piece = doc.pieces[i];
            if (piece.visible == viewingHiddenSpace) continue;
            if (!viewingHiddenSpace && !piece.inWorkspace) continue;
            auto it = cacheIndexById_.find(piece.id);
            if (it == cacheIndexById_.end()) continue;
            const auto& cp = cachedPieces_[it->second];
            if (!cp.worldBBox.intersects(viewWorld)) continue;

            ++visibleCount;
            visibleIndices.push_back(i);
            const bool isSel = sel.pieceIds.count(piece.id) > 0;
            const bool isWalkOrigin = (piece.id == walkingOriginId);
            const bool pieceHasNonZeroSeam = std::any_of(
                piece.boundary.begin(), piece.boundary.end(),
                [](const pds::geo::ContourPoint& cp) { return cp.seamAllowance > 1e-4; });
            const bool hasSeam = showSeam_ && viewFlags_.showSeam && piece.seamVisible && pieceHasNonZeroSeam &&
                                 cp.worldCutPoly.size() >= 3 && cp.worldSewPoly.size() >= 3;
            const double scrSpan = std::max(cp.worldBBox.width(), cp.worldBBox.height()) * zoom_;
            const bool drawSecondary = !(denseScene && scrSpan < 260.0);

            QColor fabCol = FabricColorPalette::resolve(doc, piece.fabricType);
            QColor fill = fabricFillColor(piece.fabricType, isSel);
            if (isWalkOrigin) fill.setAlpha(45);
            sp.setBrush(fill);

            QPen fabPrimaryPen = buildCosmeticPen(
                isSel ? QColor("#3AA0FF") : fabCol,
                lineStyleConfig_.primaryOutline, lineStyleConfig_.dashScale, false, isSel ? 0.55 : 0.0);
            QPen fabCutPrimaryPen = buildCosmeticPen(
                isSel ? QColor("#3AA0FF") : (darkCanvas_ ? QColor("#E6EAF0") : QColor("#1B1A19")),
                lineStyleConfig_.primaryOutline, lineStyleConfig_.dashScale, false, isSel ? 0.55 : 0.0);

            if (isWalkOrigin) sp.setOpacity(0.42);
            if (viewFlags_.showBoundary) {
                if (hasSeam) {
                    const QPolygonF& cutDraw = (denseScene && scrSpan < 260.0) ? cp.worldCutLod : cp.worldCutPoly;
                    if (piece.isCutLinePrimary) {
                        sp.setPen(fabCutPrimaryPen);
                        sp.drawPolygon(cutDraw);
                        if (drawSecondary) {
                            sp.setBrush(Qt::NoBrush);
                            sp.setPen(sewSecondaryPen);
                            sp.drawPolygon(cp.worldSewPoly);
                        }
                    } else {
                        sp.setPen(cutSecondaryPen);
                        sp.drawPolygon(cutDraw);
                        if (drawSecondary) {
                            sp.setBrush(Qt::NoBrush);
                            sp.setPen(fabPrimaryPen);
                            sp.drawPolygon(cp.worldSewPoly);
                        }
                    }
                } else if (cp.worldSewPoly.size() >= 3) {
                    sp.setPen(piece.isCutLinePrimary ? fabCutPrimaryPen : fabPrimaryPen);
                    sp.drawPolygon(cp.worldSewPoly);
                }
            }
            if (isWalkOrigin) sp.setOpacity(1.0);

            if (viewFlags_.showInternals && !piece.internals.empty()) {
                sp.setBrush(Qt::NoBrush);
                for (size_t k = 0; k < piece.internals.size(); ++k) {
                    const auto& in = piece.internals[k];
                    if (in.points.empty()) continue;
                    if (in.kind == InternalKind::Dart && !viewFlags_.showDarts) continue;
                    if (in.kind == InternalKind::PleatLine && !viewFlags_.showPleats) continue;
                    const bool inSel = sel.internals.count({piece.id, in.id}) > 0;
                    if (in.closed && in.seamVisible && in.cachedSeamOutline.size() >= 3 &&
                        k < cp.internalSeamPrimWorld.size() && !cp.internalSeamPrimWorld[k].isEmpty()) {
                        const QPolygonF& primW = cp.internalSeamPrimWorld[k];
                        const QPolygonF& secW = cp.internalSeamSecWorld[k];
                        if (in.isCutLinePrimary) {
                            sp.setPen(inSel ? primarySelectedPen : fabCutPrimaryPen);
                            sp.drawPolygon(primW);
                            sp.setPen(sewSecondaryPen);
                            sp.drawPolygon(secW);
                        } else {
                            sp.setPen(cutSecondaryPen);
                            sp.drawPolygon(secW);
                            sp.setPen(inSel ? primarySelectedPen : intLinePen);
                            sp.drawPolygon(primW);
                        }
                    } else if (k < cp.worldInternals.size()) {
                        const auto kind = cp.internalKinds[k];
                        sp.setPen(inSel ? primarySelectedPen : (kind == InternalKind::Dart ? dartPen : intLinePen));
                        if (in.closed) sp.drawPolygon(cp.worldInternals[k]);
                        else sp.drawPolyline(cp.worldInternals[k]);
                    }
                }
            }
        }
        sp.restore();

        if (visibleCount <= 80 || zoom_ > 0.45) {
            sp.setRenderHint(QPainter::Antialiasing, true);
            for (size_t idx : visibleIndices) {
                const auto& piece = doc.pieces[idx];
                const auto& cp = cachedPieces_[cacheIndexById_[piece.id]];
                const bool isWalkOrig = (piece.id == walkingOriginId);
                if (isWalkOrig) sp.setOpacity(0.45);
                drawPieceDetails(sp, piece, cp);
                if (isWalkOrig) sp.setOpacity(1.0);
            }
        }

        sp.setRenderHint(QPainter::Antialiasing, true);
        drawConstraintsOverlay(sp, viewWorld);
        drawRulers(sp);
        drawSeamLegend(sp);
        if (tools_.viewingHiddenSpace()) {
            size_t hidCount = 0;
            for (const auto& pc : doc.pieces) {
                if (!pc.visible) ++hidCount;
            }
            const QString msg = QStringLiteral("隐藏空间（共 %1 片） · 点击底部「显示空间」可切回").arg(hidCount);
            QFont bf = sp.font();
            bf.setPointSize(11);
            bf.setBold(true);
            sp.setFont(bf);
            const QFontMetrics fm(bf);
            const int bw = fm.horizontalAdvance(msg) + 28;
            const QRectF banner((width() - bw) * 0.5, 26.0, bw, 28.0);
            sp.setPen(QPen(darkCanvas_ ? QColor("#45C4B0") : QColor("#0F766E"), 1.2));
            sp.setBrush(darkCanvas_ ? QColor(20, 48, 56, 228) : QColor(224, 244, 242, 238));
            sp.drawRoundedRect(banner, 14.0, 14.0);
            sp.setPen(darkCanvas_ ? QColor("#A7F3E6") : QColor("#0F524C"));
            sp.drawText(banner, Qt::AlignCenter, msg);
        }
        sp.end();
        lastVisiblePieces_ = visibleCount;
    }

    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawPixmap(0, 0, bgCache_);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);

    p.setRenderHint(QPainter::Antialiasing, true);
    drawToolOverlays(p);
    drawCursorToolCompanion(p);

    const double ms = timer.nsecsElapsed() / 1e6;
    lastFrameMs_ = ms;
    frameTimesMs_.push_back(ms);
    if (frameTimesMs_.size() > 120) frameTimesMs_.pop_front();
    emit frameRendered(ms);
}

void CadCanvasWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    positionFloatingNumericBar();
}

void CadCanvasWidget::mousePressEvent(QMouseEvent* event) {
    setFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::MiddleButton ||
        (event->button() == Qt::LeftButton && spaceDown_)) {
        panning_ = true;
        panLastScreen_ = event->position();
        if (event->button() == Qt::MiddleButton) {
            midClickCandidate_ = true;
            midDragged_ = false;
            midPressScreen_ = event->position();
        }
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton) {
        if (pendingMove_) flushCoalescedMove();
        showContextMenu(event->globalPosition().toPoint());
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        if (pendingMove_) flushCoalescedMove();
        const Vec2 w = screenToWorld(event->position());
        const double hitRadius = std::clamp(10.0 / zoom_, 3.0, 25.0);
        const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
        const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
        const bool changed = tools_.onMousePress(w, hitRadius, shift, ctrl);
        if (changed) {
            invalidateCache();
            emit documentModified();
        }
        emit selectionChanged();
        emit walkStateChanged();
        if (tools_.pendingMoveConfirm().active && !tools_.skipMovePointDialog) {
            emit moveConfirmRequested();
        }
        if (tools_.pendingNotchConfirm().active && !tools_.skipNotchDialog) {
            emit notchConfirmRequested();
        }
        emit statusHintChanged(QString::fromStdString(tools_.preview().statusMessage));
        update();
        event->accept();
    }
}

void CadCanvasWidget::showContextMenu(const QPoint& globalPos) {
    QMenu menu(this);
    auto addTool = [&](QMenu* m, const QString& label, pds::tools::ToolId tid) {
        auto* a = m->addAction(label);
        connect(a, &QAction::triggered, this, [this, tid]() { emit toolChangeRequested(tid); });
    };
    auto addAct = [&](QMenu* m, const QString& label, const QString& id) {
        auto* a = m->addAction(label);
        connect(a, &QAction::triggered, this, [this, id]() { emit contextActionRequested(id); });
    };

    const auto& sel = tools_.selection();

    if (tools_.isWalkPairActive()) {
        addAct(&menu, QStringLiteral("步行状态及选项 (Ctrl+W)"), "walk_options_ctrl_w");
        addAct(&menu, QStringLiteral("切换走边方向 (F11)"), "walk_direction");
        menu.addSeparator();
        addAct(&menu, QStringLiteral("双片打眼刀 (F12)"), "walk_notch_f12");
        addAct(&menu, QStringLiteral("固定片眼刀 (Ctrl+F12)"), "walk_notch_stat");
        addAct(&menu, QStringLiteral("移动片眼刀 (Shift+F12)"), "walk_notch_walk");
        menu.addSeparator();
        addAct(&menu, QStringLiteral("保留移动片当前位置"), "walk_commit");
        addAct(&menu, QStringLiteral("结束走边并复位"), "walk_cancel");
    } else if ((tools_.activeTool() == pds::tools::ToolId::InternalLine ||
                tools_.activeTool() == pds::tools::ToolId::TracePiece) &&
               (tools_.preview().hasRubberBand || !tools_.pendingTraceChain().empty())) {
        auto* fin = menu.addAction(QStringLiteral("完成当前绘制/描绘"));
        connect(fin, &QAction::triggered, this, [this]() {
            if (tools_.onRightClickFinish()) {
                invalidateCache();
                emit documentModified();
                emit selectionChanged();
            }
            update();
        });
        addAct(&menu, QStringLiteral("取消当前操作 (Esc)"), "escape_select");
    } else if (!sel.points.empty()) {
        // Context 1: Selected Point(s)
        addTool(&menu, QStringLiteral("移动点 (M)"), pds::tools::ToolId::MovePoint);
        addTool(&menu, QStringLiteral("沿线滑动点 (Shift+M)"), pds::tools::ToolId::SlidePoint);
        addTool(&menu, QStringLiteral("切换弧线/尖角 (Shift+O)"), pds::tools::ToolId::ToggleCurve);
        menu.addSeparator();
        addTool(&menu, QStringLiteral("圆角倒角 (Ctrl+R)"), pds::tools::ToolId::RoundCorner);
        addTool(&menu, QStringLiteral("切角倒角"), pds::tools::ToolId::ChamferCorner);
        addAct(&menu, QStringLiteral("13 种工业缝角... (Alt+S)"), "seam_corner_dlg");
        addTool(&menu, QStringLiteral("点上加刀口 (Shift+N)"), pds::tools::ToolId::AddNotchOnPoint);
        menu.addSeparator();
        addAct(&menu, QStringLiteral("水平对齐点"), "align_points_h");
        addAct(&menu, QStringLiteral("垂直对齐点"), "align_points_v");
        addTool(&menu, QStringLiteral("沿参考线对齐 (Shift+G)"), pds::tools::ToolId::AlignByLine);
        addTool(&menu, QStringLiteral("跨片点连接约束 (Alt+C)"), pds::tools::ToolId::PointConnection);
        menu.addSeparator();
        addAct(&menu, QStringLiteral("删除选中点 (Del)"), "delete_selection");
        addAct(&menu, QStringLiteral("返回选择工具 (Z)"), "escape_select");
    } else if (!sel.segments.empty()) {
        // Context 2: Selected Segment(s)
        addTool(&menu, QStringLiteral("线上加点 (O)"), pds::tools::ToolId::AddPoint);
        addTool(&menu, QStringLiteral("精确修改段长"), pds::tools::ToolId::SegmentLength);
        addTool(&menu, QStringLiteral("平行移动边 (Ctrl+Shift+M)"), pds::tools::ToolId::MoveParallel);
        menu.addSeparator();
        addTool(&menu, QStringLiteral("加改缝份 (S)"), pds::tools::ToolId::SeamAllowance);
        addTool(&menu, QStringLiteral("匹配/复制缝份"), pds::tools::ToolId::MatchSeam);
        addTool(&menu, QStringLiteral("加刀口 (N)"), pds::tools::ToolId::AddNotch);
        addTool(&menu, QStringLiteral("沿线均布刀口 (Ctrl+Shift+N)"), pds::tools::ToolId::NotchAlongSeg);
        addTool(&menu, QStringLiteral("沿线均布钮位"), pds::tools::ToolId::ButtonAlongSeg);
        menu.addSeparator();
        addAct(&menu, QStringLiteral("参数化建省/转省..."), "dart_param_dlg");
        addAct(&menu, QStringLiteral("参数化生褶/多褶..."), "pleat_param_dlg");
        addTool(&menu, QStringLiteral("设为对称半片 (H)"), pds::tools::ToolId::HalfFold);
        addAct(&menu, QStringLiteral("边转水平"), "seg_horiz");
        addAct(&menu, QStringLiteral("边转垂直"), "seg_vert");
        menu.addSeparator();
        addTool(&menu, QStringLiteral("长度比对 (5)"), pds::tools::ToolId::CompareSegments);
        addTool(&menu, QStringLiteral("相等线段约束 (Alt+E)"), pds::tools::ToolId::EqualSegments);
        addTool(&menu, QStringLiteral("拼合走边 (W)"), pds::tools::ToolId::WalkPiece);
        addTool(&menu, QStringLiteral("多段连续步行 (Alt+Shift+W)"), pds::tools::ToolId::WalkSegments);
        menu.addSeparator();
        addAct(&menu, QStringLiteral("返回选择工具 (Z)"), "escape_select");
    } else if (!sel.internals.empty()) {
        // Context 3: Selected Internal(s)
        addTool(&menu, QStringLiteral("延伸内部线 (E)"), pds::tools::ToolId::ExtendInternal);
        addTool(&menu, QStringLiteral("修剪内部线 (Shift+E)"), pds::tools::ToolId::TrimInternal);
        addTool(&menu, QStringLiteral("沿内部线剪开 (Ctrl+Shift+C)"), pds::tools::ToolId::CutByInternal);
        addTool(&menu, QStringLiteral("提取内部建新片 (B)"), pds::tools::ToolId::BuildPiece);
        menu.addSeparator();
        addTool(&menu, QStringLiteral("内部转缝份"), pds::tools::ToolId::ConvertInternalToSeam);
        addAct(&menu, QStringLiteral("切换内部图形内外缝 (F5)"), "toggle_internal_seam_f5");
        menu.addSeparator();
        addAct(&menu, QStringLiteral("删除选中内部线 (Del)"), "delete_selection");
        addAct(&menu, QStringLiteral("返回选择工具 (Z)"), "escape_select");
    } else if (!sel.pieceIds.empty()) {
        // Context 4: Selected Piece(s)
        addAct(&menu, QStringLiteral("裁片属性..."), "piece_props");
        addAct(&menu, QStringLiteral("锁定/解锁裁片 (F3)"), "toggle_lock_piece");
        menu.addSeparator();
        addAct(&menu, QStringLiteral("基本缝份设置..."), "basic_seam_dlg");
        addAct(&menu, QStringLiteral("13 种工业缝角... (Alt+S)"), "seam_corner_dlg");
        addAct(&menu, QStringLiteral("切换内外缝边 (F5)"), "toggle_sew_cut_f5");
        addAct(&menu, QStringLiteral("交换净/毛几何 (Shift+F5)"), "swap_sew_cut");
        menu.addSeparator();
        addAct(&menu, QStringLiteral("缩水率/比例缩放..."), "scale_piece_dlg");
        addAct(&menu, QStringLiteral("水平翻转 (=)"), "flip_h");
        addAct(&menu, QStringLiteral("垂直翻转 (Shift+=)"), "flip_v");
        addAct(&menu, QStringLiteral("逆旋 15°"), "rotate_ccw_step");
        addAct(&menu, QStringLiteral("顺旋 15°"), "rotate_cw_step");
        addAct(&menu, QStringLiteral("保存痕迹线对比 (Alt+T)"), "track_line_save");
        menu.addSeparator();
        auto* libMenu = menu.addMenu(QStringLiteral("纸样库双缓冲更新"));
        addAct(libMenu, QStringLiteral("回存覆盖纸样库"), "lib_replace");
        addAct(libMenu, QStringLiteral("刷新纸样库副本"), "lib_refresh");
        addAct(libMenu, QStringLiteral("从纸样库还原工作区"), "lib_revert");
        addAct(libMenu, QStringLiteral("另存为新纸样库裁片"), "lib_save_new");
        addAct(libMenu, QStringLiteral("分离为独立裁片 (F9)"), "lib_separate");
        addAct(libMenu, QStringLiteral("从工作区收起至缩略栏"), "lib_remove_workspace");
        menu.addSeparator();
        addAct(&menu, QStringLiteral("复制裁片 (Ctrl+C)"), "edit_copy");
        addAct(&menu, QStringLiteral("粘贴裁片 (Ctrl+V)"), "edit_paste");
        if (tools_.viewingHiddenSpace()) {
            addAct(&menu, QStringLiteral("移回显示空间"), "show_selected_pieces");
        } else {
            addAct(&menu, QStringLiteral("移入隐藏空间"), "hide_selected_pieces");
        }
        addAct(&menu, QStringLiteral("删除裁片 (Del)"), "delete_selection");
    } else {
        // Context 5: Empty Canvas
        addAct(&menu, QStringLiteral("全图适应 (Home)"), "view_fit");
        addAct(&menu, QStringLiteral("按排工作区 (Ctrl+K)"), "arrange_workspace");
        addAct(&menu, QStringLiteral("散开裁片"), "spread_pieces");
        addAct(&menu, QStringLiteral("聚拢裁片"), "gather_pieces");
        menu.addSeparator();
        addAct(&menu, QStringLiteral("粘贴裁片 (Ctrl+V)"), "edit_paste");
        addAct(&menu, QStringLiteral("纸样库全部调入工作区"), "lib_move_all_in");
        addAct(&menu, QStringLiteral("保存固定摆放位置"), "save_placement");
        addAct(&menu, QStringLiteral("恢复固定摆放位置"), "restore_placement");
        menu.addSeparator();
        auto* newMenu = menu.addMenu(QStringLiteral("新建参数化原型裁片"));
        addAct(newMenu, QStringLiteral("矩形裁片..."), "new_rect_piece");
        addAct(newMenu, QStringLiteral("圆形裁片..."), "new_circle_piece");
        addAct(newMenu, QStringLiteral("多边形裁片..."), "new_polygon_piece");
        addAct(newMenu, QStringLiteral("扇形/伞裙裁片..."), "new_sector_piece");
        addAct(newMenu, QStringLiteral("弧形腰头/领片..."), "new_arc_piece");
        addAct(newMenu, QStringLiteral("螺旋荷叶边裁片..."), "new_spiral_piece");
        addAct(newMenu, QStringLiteral("插角片..."), "gusset_tool");
        menu.addSeparator();
        addAct(&menu, QStringLiteral("视图显隐与可选矩阵 (F10)"), "panel_view_f10");
        addAct(&menu, QStringLiteral("系统首选项 (\\)"), "open_preferences");
    }
    menu.exec(globalPos);
}

void CadCanvasWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton) {
        fitAll();
        emit statusHintChanged(QStringLiteral("已居中填满整个工作区。"));
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton || tools_.activeTool() != pds::tools::ToolId::Select) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    const Vec2 w = screenToWorld(event->position());
    const double hitRadius = std::clamp(12.0 / zoom_, 4.0, 28.0);
    const auto hit = tools_.spatialIndex().hitTest(history_.document(), w, hitRadius, pds::geo::FilterAll);

    if (hit.kind == pds::geo::HitKind::Point && hit.pieceId != pds::geo::kInvalidId) {
        const auto* pc = history_.document().findPiece(hit.pieceId);
        if (!pc) return;
        int ptIdx = -1;
        for (int i = 0; i < static_cast<int>(pc->boundary.size()); ++i) {
            if (pc->boundary[i].id == hit.entityId) { ptIdx = i; break; }
        }
        if (ptIdx < 0) return;
        const auto cp = pc->boundary[ptIdx];

        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("编辑控制点 #%1").arg(ptIdx + 1));
        auto* form = new QFormLayout(&dlg);
        auto* xSpin = new QDoubleSpinBox(&dlg);
        xSpin->setRange(-50000, 50000); xSpin->setDecimals(2); xSpin->setSuffix(" mm"); xSpin->setValue(cp.pos.x);
        auto* ySpin = new QDoubleSpinBox(&dlg);
        ySpin->setRange(-50000, 50000); ySpin->setDecimals(2); ySpin->setSuffix(" mm"); ySpin->setValue(cp.pos.y);
        auto* seamSpin = new QDoubleSpinBox(&dlg);
        seamSpin->setRange(0, 200); seamSpin->setDecimals(2); seamSpin->setSuffix(" mm"); seamSpin->setValue(cp.seamAllowance);
        auto* curveChk = new QCheckBox(QStringLiteral("弧线光滑点"), &dlg);
        curveChk->setChecked(cp.isCurve);
        form->addRow(QStringLiteral("局部 X:"), xSpin);
        form->addRow(QStringLiteral("局部 Y:"), ySpin);
        form->addRow(QStringLiteral("本段缝份:"), seamSpin);
        form->addRow(curveChk);
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(bb);

        if (dlg.exec() == QDialog::Accepted) {
            const EntityId pid = hit.pieceId;
            const EntityId ptId = hit.entityId;
            const double nx = xSpin->value(), ny = ySpin->value(), ns = seamSpin->value();
            const bool nc = curveChk->isChecked();
            if (history_.executeMutation("edit_point", "双击编辑控制点", {pid}, [&](pds::geo::PatternDocument& d) {
                auto* p = d.findPiece(pid);
                if (!p) return false;
                for (auto& pt : p->boundary) {
                    if (pt.id == ptId) {
                        pt.pos = {nx, ny};
                        pt.seamAllowance = ns;
                        pt.isCurve = nc;
                        pds::geo::rebuildSeamOutline(*p);
                        return true;
                    }
                }
                return false;
            })) {
                invalidateCache();
                emit documentModified();
            }
        }
        event->accept();
        return;
    }

    if (hit.pieceId != pds::geo::kInvalidId) {
        const auto* pc = history_.document().findPiece(hit.pieceId);
        if (!pc) return;
        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("编辑裁片属性 — %1").arg(QString::fromStdString(pc->name)));
        auto* form = new QFormLayout(&dlg);
        auto* nameEdit = new QLineEdit(QString::fromStdString(pc->name), &dlg);
        auto* fabricEdit = new QComboBox(&dlg);
        fabricEdit->setEditable(true);
        fabricEdit->addItems({QStringLiteral("主布"), QStringLiteral("里布"), QStringLiteral("粘合衬"), QStringLiteral("配料")});
        fabricEdit->setCurrentText(QString::fromStdString(pc->fabricType));
        auto* qtySpin = new QSpinBox(&dlg);
        qtySpin->setRange(1, 50); qtySpin->setValue(pc->quantityPerSet);
        auto* pairChk = new QCheckBox(QStringLiteral("左右成对镜像 (L/R)"), &dlg);
        pairChk->setChecked(pc->isPairMirrored);
        form->addRow(QStringLiteral("裁片名称:"), nameEdit);
        form->addRow(QStringLiteral("面料类型:"), fabricEdit);
        form->addRow(QStringLiteral("每套数量:"), qtySpin);
        form->addRow(pairChk);
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(bb);

        if (dlg.exec() == QDialog::Accepted) {
            const EntityId pid = hit.pieceId;
            const std::string nn = nameEdit->text().trimmed().toStdString();
            const std::string nf = fabricEdit->currentText().trimmed().toStdString();
            const int nq = qtySpin->value();
            const bool np = pairChk->isChecked();
            if (history_.executeMutation("edit_piece", "双击编辑裁片属性", {pid}, [&](pds::geo::PatternDocument& d) {
                auto* p = d.findPiece(pid);
                if (!p) return false;
                if (!nn.empty()) p->name = nn;
                if (!nf.empty()) p->fabricType = nf;
                p->quantityPerSet = nq;
                p->isPairMirrored = np;
                return true;
            })) {
                invalidateCache();
                emit documentModified();
            }
        }
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void CadCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    cursorInside_ = true;
    if (!hasSyntheticCursor_) cursorScreenPos_ = event->position();
    const Vec2 w = screenToWorld(event->position());
    emit cursorWorldMoved(w.x, w.y);

    if (panning_) {
        if (midClickCandidate_ && (event->position() - midPressScreen_).manhattanLength() > 4.0) {
            midDragged_ = true;
        }
        const QPointF delta = event->position() - panLastScreen_;
        panLastScreen_ = event->position();
        camCenter_.x -= delta.x() / zoom_;
        camCenter_.y += delta.y() / zoom_;
        update();
        event->accept();
        return;
    }

    // Coalesce high-frequency (e.g. 1000Hz) mouse-move events at 60 FPS
    pendingMove_ = true;
    pendingMoveScreen_ = event->position();
    pendingMoveShift_ = event->modifiers().testFlag(Qt::ShiftModifier);
    pendingMoveCtrl_ = event->modifiers().testFlag(Qt::ControlModifier);
    if (!moveCoalesceTimer_.isActive()) {
        moveCoalesceTimer_.start();
    }
    event->accept();
}

void CadCanvasWidget::flushCoalescedMove() {
    if (!pendingMove_) return;
    pendingMove_ = false;
    const Vec2 w = screenToWorld(pendingMoveScreen_);
    const double hitRadius = std::clamp(10.0 / zoom_, 3.0, 25.0);
    if (tools_.onMouseMove(w, hitRadius, pendingMoveShift_, pendingMoveCtrl_)) {
        cacheDirty_ = true;
        diffDirty_ = true;
    }
    emit statusHintChanged(QString::fromStdString(tools_.preview().statusMessage));
    update();
}

void CadCanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (panning_ && (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton)) {
        const bool doMiddleFit = (event->button() == Qt::MiddleButton && midClickCandidate_ && !midDragged_);
        panning_ = false;
        midClickCandidate_ = false;
        midDragged_ = false;
        setCursor(spaceDown_ ? Qt::OpenHandCursor : Qt::CrossCursor);
        if (doMiddleFit) {
            fitAll();
            emit statusHintChanged(QStringLiteral("已居中填满整个工作区。"));
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        if (pendingMove_) flushCoalescedMove();
        const Vec2 w = screenToWorld(event->position());
        const double hitRadius = std::clamp(10.0 / zoom_, 3.0, 25.0);
        const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
        const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
        if (tools_.onMouseRelease(w, hitRadius, shift, ctrl)) {
            invalidateCache();
            emit documentModified();
        }
        emit selectionChanged();
        emit walkStateChanged();
        if (tools_.pendingMoveConfirm().active && !tools_.skipMovePointDialog) {
            emit moveConfirmRequested();
        }
        if (tools_.pendingNotchConfirm().active && !tools_.skipNotchDialog) {
            emit notchConfirmRequested();
        }
        emit statusHintChanged(QString::fromStdString(tools_.preview().statusMessage));
        update();
        event->accept();
    }
}

void CadCanvasWidget::wheelEvent(QWheelEvent* event) {
    const double delta = event->angleDelta().y();
    if (std::fabs(delta) < 1e-3) return;
    const double factor = (delta > 0) ? 1.15 : (1.0 / 1.15);
    zoomAt(event->position(), factor);
    event->accept();
}

void CadCanvasWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        spaceDown_ = true;
        if (!panning_) setCursor(Qt::OpenHandCursor);
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Home) {
        fitAll();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void CadCanvasWidget::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        spaceDown_ = false;
        if (!panning_) setCursor(Qt::CrossCursor);
        event->accept();
        return;
    }
    QWidget::keyReleaseEvent(event);
}

void CadCanvasWidget::leaveEvent(QEvent* event) {
    if (!hasSyntheticCursor_) {
        cursorInside_ = false;
        update();
    }
    QWidget::leaveEvent(event);
}

} // namespace pds::ui
