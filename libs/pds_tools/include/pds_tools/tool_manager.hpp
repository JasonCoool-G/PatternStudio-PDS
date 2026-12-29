#pragma once

#include "pds_tools/tools_export.hpp"
#include "pds_tools/selection_filter.hpp"
#include "pds_tools/tool_ids.hpp"
#include "pds_geo/geo_spatial.hpp"
#include "pds_history/history_manager.hpp"
#include <optional>
#include <string>
#include <vector>

namespace pds::tools {

struct ToolPreview {
    bool hasMarquee = false;
    pds::geo::BBox marqueeRect;
    bool marqueeCrossing = false;

    bool hasRubberBand = false;
    std::vector<pds::geo::Vec2> rubberPoints;
    bool rubberClosed = false;

    bool hasMeasureLine = false;
    pds::geo::Vec2 measureA;
    pds::geo::Vec2 measureB;
    std::string measureLabel;

    bool hasWalkGhost = false;
    bool walkShowRedX = false;
    pds::geo::EntityId walkPieceId = pds::geo::kInvalidId;
    pds::geo::Transform2D walkTransform;
    pds::geo::Vec2 walkContactWorld;
    std::vector<pds::geo::Vec2> walkTrailStationary;
    std::vector<pds::geo::Vec2> walkTrailWalking;
    std::string walkHudText;

    // Hover / snap / pick-1 / move-HUD previews (Round 3)
    bool hasHover = false;
    pds::geo::HitKind hoverKind = pds::geo::HitKind::None;
    pds::geo::EntityId hoverPieceId = pds::geo::kInvalidId;
    pds::geo::EntityId hoverEntityId = pds::geo::kInvalidId;
    int hoverSegIdx = -1;
    pds::geo::Vec2 hoverPosWorld;
    std::string hoverLabel;

    bool hasWalkPick1 = false;
    pds::geo::EntityId walkPick1PieceId = pds::geo::kInvalidId;
    pds::geo::Vec2 walkPick1PosWorld;

    bool hasMoveHud = false;
    pds::geo::Vec2 moveHudPosWorld;
    std::string moveHudText;

    std::string statusMessage;
};

struct WalkOptionsState {
    bool active = false;
    bool walking = false;
    double stepMm = 3.2;
    bool notchOnPoint = false;
    bool skipOpenDart = true;
    bool skipOpenPleat = false;
    bool clockwise = true;
    bool useSupportNotch = true;
    pds::geo::NotchType notchType = pds::geo::NotchType::VNotch;
    int notchCommand = 0; // 0=裁剪, 1=绘图, 2=钻孔
    double ratioMoving = 1.0;
    double ratioStationary = 1.0;
    double distMovingMm = 0.0;
    double distStationaryMm = 0.0;
    double movingPrevPtMm = 0.0;
    double movingNextPtMm = 0.0;
    double statPrevPtMm = 0.0;
    double statNextPtMm = 0.0;
};

struct PendingMoveConfirm {
    bool active = false;
    double dxMm = 0.0;
    double dyMm = 0.0;
    double distMm = 0.0;
    double angleDeg = 0.0;
};

struct PendingNotchConfirm {
    bool active = false;
    bool isOnExistingPoint = false;
    pds::geo::EntityId pieceId = pds::geo::kInvalidId;
    std::string pieceName;
    int origSegIdx = -1;
    double origT = 0.5;
    double segLenMm = 0.0;
    double distFromPrevMm = 0.0;
    double distToNextMm = 0.0;
    bool pointInserted = true;
    pds::geo::NotchType notchType = pds::geo::NotchType::VNotch;
    double depthMm = 4.0;
    double widthMm = 3.0;
};

class PDS_TOOLS_API ToolManager {
public:
    explicit ToolManager(pds::history::HistoryManager& history);

    ToolId activeTool() const { return activeTool_; }
    void setActiveTool(ToolId tool);
    void escapeToSelect();

    SelectionFilter& filter() { return filter_; }
    const SelectionFilter& filter() const { return filter_; }
    SelectionState& selection() { return selection_; }
    const SelectionState& selection() const { return selection_; }
    const ToolPreview& preview() const { return preview_; }

    void rebuildSpatialIndex();
    const pds::geo::SpatialIndex& spatialIndex() const { return spatial_; }
    bool viewingHiddenSpace() const { return viewingHiddenSpace_; }
    void setViewingHiddenSpace(bool hidden);

    // Canvas pointer events (world coordinates in mm)
    bool onMousePress(pds::geo::Vec2 worldPos, double hitRadiusMm, bool shiftDown, bool ctrlDown);
    bool onMouseMove(pds::geo::Vec2 worldPos, double hitRadiusMm, bool shiftDown, bool ctrlDown);
    bool onMouseRelease(pds::geo::Vec2 worldPos, double hitRadiusMm, bool shiftDown, bool ctrlDown);
    bool onRightClickFinish();

    // Precision numeric apply (from bottom floating input bar: dx, dy or scalar param)
    bool applyNumericInput(double v1, double v2 = 0.0);

    // Direct PDS tool actions (also bound to shortcuts & tests)
    bool deleteSelection(bool deleteWholePiece = false);
    bool applySeamAllowance(double widthMm, pds::geo::CornerType corner = pds::geo::CornerType::Miter);
    bool removeSelectedSeam();
    bool toggleCurveOnSelection();
    bool toggleSewCutModeOnSelection();    // F5: toggle inner/outer seam mode keeping primary vertices
    bool swapSewCutOnSelection();          // Shift+F5: swap actual sew/cut geometry
    bool convertAllPiecesToCutLine();      // Ctrl+F5: uniform cut-primary toggle across visible pieces
    bool rotateSelectedPieces(double deltaDeg);
    bool flipSelectedPieces(bool horizontal);
    bool rotateSelectedSegmentAxis(bool horizontal);
    bool alignSelectedPoints(bool horizontal);
    bool alignSelectedPieceToGrainline();
    bool resetSelectedGrainlineCenter();
    bool unfoldSelectedHalfPiece();
    bool roundSelectedCorner(double radiusMm);
    bool createParallelInternalOnSelection(double offsetMm);
    bool extendSelectedInternal();
    bool buildPieceFromSelectedInternal();
    bool cutSelectedPieceByInternal();
    bool cutPieceByTwoPoints(pds::geo::EntityId pieceId, pds::geo::Vec2 worldP1, pds::geo::Vec2 worldP2);
    bool joinSelectedSegments();
    bool createDartOnSelection(double widthMm, double depthMm);
    bool createInternalCircleAt(pds::geo::EntityId pieceId, pds::geo::Vec2 worldCenter, double radiusMm);
    bool addTextAt(pds::geo::EntityId pieceId, pds::geo::Vec2 worldPos, const std::string& text, double sizeMm = 12.0);
    bool toggleWalkDirection();
    WalkOptionsState walkState() const;
    bool applyWalkOptions(const WalkOptionsState& opts, bool applyDistance = true);
    bool stepWalk(int steps);
    bool pivotWalkPiece(double deltaDeg);
    bool reconnectWalk();
    void finishWalkAndRestore(bool keepNewPosition);
    bool addWalkNotch(bool onStationary, bool onWalking);
    bool commitWalkPiecePosition();
    void cancelCurrentWalkPair();
    bool isClickMoveActive() const { return clickMoveActive_; }
    bool isWalkPairActive() const {
        return walkHasStartArc_ &&
               walkStatPieceId_ != pds::geo::kInvalidId &&
               walkMovePieceId_ != pds::geo::kInvalidId;
    }
    PendingMoveConfirm pendingMoveConfirm() const { return pendingMoveConfirm_; }
    void clearPendingMoveConfirm() { pendingMoveConfirm_.active = false; }
    bool adjustLastPointMove(double dxMm, double dyMm);
    bool cancelLastPointMove();

    PendingNotchConfirm pendingNotchConfirm() const { return pendingNotchConfirm_; }
    void clearPendingNotchConfirm() { pendingNotchConfirm_.active = false; }
    bool adjustLastNotchPlacement(double distFromPrevMm, bool insertPoint,
                                  pds::geo::NotchType type, double depthMm, double widthMm);
    bool cancelLastNotchPlacement();
    bool compareSelectedSegments();

    // Round 5 complete 12-category Optitex PDS 19 actions
    bool copySelectedPieces();
    bool pastePieces();
    bool duplicateSelectedPiece();
    bool arrangeWorkspace();
    bool cleanupSelectedPoints(double tolMm = 0.25);
    bool createPleatOnSelection(double depthMm = 20.0, bool boxPleat = false);
    bool addPleatLineOnSelection();
    bool closeSelectedDart();
    bool addFullnessOnSelection(double spreadMm = 30.0);
    bool addFullnessSlash(pds::geo::EntityId pieceId, pds::geo::Vec2 worldStart, pds::geo::Vec2 worldEnd, double spreadMm);
    bool closeSelectedHalfPiece();
    bool convertSelectedInternalToSeam();
    bool restoreSelectedPiecePosition();
    bool setSelectedVerticalGrainline();
    bool mirrorSelectedInternals();
    bool addNewRectanglePiece(const std::string& name, double widthMm, double heightMm, const std::string& fabric = "主布", double seamMm = 10.0);
    bool addNewCirclePiece(const std::string& name, double radiusMm, const std::string& fabric = "主布", double seamMm = 10.0);

    // Round 6: internal closed-shape seam F5, fabric colors & cursor companion hint
    bool toggleInternalSeamModeOnSelection();
    bool setFabricColor(const std::string& fabricType, const std::string& hexColor);
    bool resetFabricColor(const std::string& fabricType);
    std::string activeToolCursorHint() const;

    // Keyboard shortcut dispatch (returns true if consumed)
    bool handleKeyPress(const std::string& shortcutText);

    // Default tool parameters (editable from property bar)
    double defaultSeamMm = 10.0;
    double defaultNotchDepthMm = 4.0;
    double defaultNotchWidthMm = 3.0;
    pds::geo::NotchType defaultNotchType = pds::geo::NotchType::VNotch;
    bool defaultNotchInsertPoint = true;
    bool skipNotchDialog = false;
    double defaultDartWidthMm = 24.0;
    double defaultDartDepthMm = 90.0;
    double defaultFilletRadiusMm = 15.0;
    double defaultParallelOffsetMm = 25.0;
    double defaultCircleRadiusMm = 30.0;
    double defaultDrillRadiusMm = 1.5;
    double defaultPleatDepthMm = 20.0;
    double defaultFullnessSpreadMm = 30.0;
    bool skipMovePointDialog = false;

private:
    pds::history::HistoryManager& history_;
    pds::geo::SpatialIndex spatial_;
    bool viewingHiddenSpace_ = false;
    SelectionFilter filter_;
    SelectionState selection_;
    ToolId activeTool_ = ToolId::Select;
    ToolId previousTool_ = ToolId::Select;
    ToolPreview preview_;

    bool dragging_ = false;
    bool dragMoved_ = false;
    bool isMarquee_ = false;
    pds::geo::Vec2 dragStartWorld_;
    pds::geo::Vec2 dragLastWorld_;
    pds::geo::EntityId dragPieceId_ = pds::geo::kInvalidId;
    bool dragShift_ = false;
    bool dragCtrl_ = false;

    std::vector<pds::geo::Vec2> pendingDraftWorld_;
    pds::geo::EntityId pendingDraftPieceId_ = pds::geo::kInvalidId;

    // Walk state
    bool walkClockwise_ = true;
    pds::geo::EntityId walkStatPieceId_ = pds::geo::kInvalidId;
    int walkStatSeg_ = -1;
    pds::geo::EntityId walkMovePieceId_ = pds::geo::kInvalidId;
    int walkMoveSeg_ = -1;
    double walkDist_ = 0.0;
    double walkStartArcS_ = 0.0;
    double walkStartArcW_ = 0.0;
    double walkLastProjArcS_ = 0.0;
    double walkDeltaArc_ = 0.0;
    int walkContactSegS_ = -1;
    double walkContactTS_ = 0.0;
    int walkContactSegW_ = -1;
    double walkContactTW_ = 0.0;
    bool walkHasStartArc_ = false;
    bool walkDragScrubbing_ = false;
    bool walkHasMoved_ = false;
    double walkExtraPivotRad_ = 0.0;
    double walkStatTotalArc_ = 0.0;
    WalkOptionsState walkOpts_;

    // Click-move-click state & confirm dialog for MovePoint (M)
    bool clickMoveActive_ = false;
    pds::geo::Vec2 clickMoveOriginWorld_;
    PendingMoveConfirm pendingMoveConfirm_;
    PendingNotchConfirm pendingNotchConfirm_;
    bool hasLastNotchStep_ = false;
    std::vector<std::pair<pds::geo::EntityId, std::vector<pds::geo::EntityId>>> lastMovedPts_;
    double lastMovedDx_ = 0.0;
    double lastMovedDy_ = 0.0;
    bool hasLastMovedStep_ = false;

    // Shift-range state for SeamAllowance (S)
    pds::geo::EntityId seamRangePieceId_ = pds::geo::kInvalidId;
    int seamRangeSegA_ = -1;

    // Copy/Paste clipboard for pieces (Ctrl+C / Ctrl+V)
    std::vector<pds::geo::Piece> clipboardPieces_;

    void clearWalkState();
    void updateWalkPreview();
    void updateHoverPreview(pds::geo::Vec2 worldPos, double hitRadiusMm);
    void clearHoverPreview();

    // Dart transfer state
    pds::geo::EntityId pendingDartPieceId_ = pds::geo::kInvalidId;
    pds::geo::EntityId pendingDartId_ = pds::geo::kInvalidId;

    void setStatus(const std::string& msg);
};

} // namespace pds::tools
