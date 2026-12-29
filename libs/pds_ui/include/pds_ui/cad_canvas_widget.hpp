#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_ui/classic_docks.hpp"
#include "pds_ui/line_style_dialog.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_tools/tool_manager.hpp"
#include <QElapsedTimer>
#include <QPixmap>
#include <QPolygonF>
#include <QTimer>
#include <QWidget>
#include <deque>
#include <unordered_map>
#include <vector>

class QDoubleSpinBox;
class QLineEdit;
class QLabel;
class QPushButton;

namespace pds::ui {

class PDS_UI_API CadCanvasWidget : public QWidget {
    Q_OBJECT
public:
    explicit CadCanvasWidget(pds::history::HistoryManager& history,
                             pds::tools::ToolManager& tools,
                             QWidget* parent = nullptr);

    void setDarkCanvas(bool dark);
    bool isDarkCanvas() const { return darkCanvas_; }

    void setShowSeamAllowance(bool on);
    bool showSeamAllowance() const { return showSeam_; }

    void setShowSegmentLengths(bool on);
    bool showSegmentLengths() const { return showSegLengths_; }

    void setShowOriginalDiff(bool on);
    bool showOriginalDiff() const { return showOriginalDiff_; }

    void setShowCursorToolHint(bool on);
    bool showCursorToolHint() const { return showCursorToolHint_; }

    void setLineStyleConfig(const CadLineStyleConfig& cfg);
    const CadLineStyleConfig& lineStyleConfig() const { return lineStyleConfig_; }
    void setViewVisibilityFlags(const ViewVisibilityFlags& flags);
    const ViewVisibilityFlags& viewVisibilityFlags() const { return viewFlags_; }
    void setHighlightedSegments(const std::vector<pds::geo::SegmentTarget>& targets);
    void setSyntheticCursorPos(const QPointF& screenPos);
    void clearSyntheticCursorPos();

    void invalidateCache();
    void fitAll(double marginPx = 36.0);
    void focusPiece(pds::geo::EntityId pieceId);
    void zoomToWorldRect(const pds::geo::BBox& worldRect, double marginPx = 28.0);
    void zoomAt(const QPointF& screenPos, double factor);
    void setNumericBarHint(const QString& label1, const QString& label2, double def1 = 0.0, double def2 = 0.0);

    // Coordinate conversions
    QPointF worldToScreen(const pds::geo::Vec2& w) const;
    pds::geo::Vec2 screenToWorld(const QPointF& s) const;

    // Real render frame-time telemetry (ms)
    double lastFrameMs() const { return lastFrameMs_; }
    double p95FrameMs() const;
    void resetFrameStats() { frameTimesMs_.clear(); lastFrameMs_ = 0.0; }
    int lastVisiblePieceCount() const { return lastVisiblePieces_; }

signals:
    void cursorWorldMoved(double xMm, double yMm);
    void documentModified();
    void selectionChanged();
    void statusHintChanged(const QString& msg);
    void numericSubmitted(double v1, double v2);
    void frameRendered(double frameMs);
    void contextActionRequested(const QString& actionId);
    void toolChangeRequested(pds::tools::ToolId id);
    void walkStateChanged();
    void moveConfirmRequested();
    void notchConfirmRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    struct CachedPiece {
        pds::geo::EntityId id = pds::geo::kInvalidId;
        pds::geo::BBox worldBBox;
        QPolygonF worldSewPoly;
        QPolygonF worldCutPoly;
        QPolygonF worldCutLod;
        double builtChordTol = 1.0;
        std::vector<QPolygonF> worldInternals;
        std::vector<pds::geo::InternalKind> internalKinds;
        std::vector<QPolygonF> internalSeamPrimWorld;
        std::vector<QPolygonF> internalSeamSecWorld;
        QPointF worldCentroid;
    };

    void ensureCacheValid(double chordTolMm);
    void drawGridAndAxes(QPainter& p, const pds::geo::BBox& viewWorld);
    void drawRulers(QPainter& p);
    void drawOriginalDiffOverlay(QPainter& p, const pds::geo::BBox& viewWorld);
    void drawPiece(QPainter& p, const pds::geo::Piece& piece, const CachedPiece& cache, bool selectedPiece);
    void drawPieceDetails(QPainter& p, const pds::geo::Piece& piece, const CachedPiece& cache);
    void drawConstraintsOverlay(QPainter& p, const pds::geo::BBox& viewWorld);
    void drawToolOverlays(QPainter& p);
    void drawSeamLegend(QPainter& p);
    void drawCursorToolCompanion(QPainter& p);
    void showContextMenu(const QPoint& globalPos);
    void buildFloatingNumericBar();
    void positionFloatingNumericBar();
    void flushCoalescedMove();
    QColor fabricFillColor(const std::string& fabricType, bool selected) const;

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;

    // Camera: screen = (world - camCenter_) * zoom_ (with Y up -> screen Y down)
    pds::geo::Vec2 camCenter_{0.0, 0.0};
    double zoom_ = 0.55; // px per mm

    bool darkCanvas_ = true;
    bool showSeam_ = true;
    bool showSegLengths_ = false;
    bool showOriginalDiff_ = false;
    bool showCursorToolHint_ = true;
    ViewVisibilityFlags viewFlags_;
    std::vector<pds::geo::SegmentTarget> highlightedSegments_;
    CadLineStyleConfig lineStyleConfig_ = CadLineStyleConfig::autoCadFine();
    bool cursorInside_ = false;
    bool hasSyntheticCursor_ = false;
    QPointF cursorScreenPos_{0.0, 0.0};

    // Panning
    bool spaceDown_ = false;
    bool panning_ = false;
    QPointF panLastScreen_;

    // 1000Hz mouse-move coalescing (16ms frame cap)
    QTimer moveCoalesceTimer_;
    bool pendingMove_ = false;
    QPointF pendingMoveScreen_;
    bool pendingMoveShift_ = false;
    bool pendingMoveCtrl_ = false;

    // Middle-button click vs pan drag tracking
    QPointF midPressScreen_;
    bool midClickCandidate_ = false;
    bool midDragged_ = false;

    // Render cache
    bool cacheDirty_ = true;
    double cachedChordTol_ = -1.0;
    std::vector<CachedPiece> cachedPieces_;
    std::unordered_map<pds::geo::EntityId, size_t> cacheIndexById_;
    bool diffDirty_ = true;
    std::vector<pds::history::PieceDiff> cachedDiffs_;

    // Cached static scene pixmap (background + grid + axes + diff + pieces + details + rulers + legend)
    QPixmap bgCache_;
    QSize bgCacheSize_;
    double bgCacheDpr_ = 0.0;
    pds::geo::Vec2 bgCacheCenter_{0.0, 0.0};
    double bgCacheZoom_ = -1.0;
    bool bgCacheDark_ = true;
    uint64_t sceneVersion_ = 0;
    uint64_t cachedSceneVersion_ = 0;
    uint64_t cachedSceneStateHash_ = 0;

    // Frame timing telemetry
    double lastFrameMs_ = 0.0;
    std::deque<double> frameTimesMs_;
    int lastVisiblePieces_ = 0;

    // Floating precision numeric bar
    QWidget* numericBar_ = nullptr;
    QLabel* numLabel1_ = nullptr;
    QLabel* numLabel2_ = nullptr;
    QDoubleSpinBox* numInput1_ = nullptr;
    QDoubleSpinBox* numInput2_ = nullptr;
    QPushButton* numApplyBtn_ = nullptr;
};

} // namespace pds::ui
