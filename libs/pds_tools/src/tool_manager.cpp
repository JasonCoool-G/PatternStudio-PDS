#include "pds_tools/tool_manager.hpp"
#include "pds_geo/geo_constraints.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_workspace.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <unordered_set>

namespace pds::tools {

namespace {

using namespace pds::geo;

std::string formatMm(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}

int findPointIndexById(const Piece& pc, EntityId ptId) {
    for (size_t i = 0; i < pc.boundary.size(); ++i) {
        if (pc.boundary[i].id == ptId) return static_cast<int>(i);
    }
    return -1;
}

int findNearestSegment(const Piece& pc, Vec2 worldPos, double* outT = nullptr, double* outDist = nullptr) {
    int n = static_cast<int>(pc.boundary.size());
    if (n < 2) return -1;
    int bestSeg = -1;
    double bestDist = 1e30;
    double bestT = 0.5;
    for (int i = 0; i < n; ++i) {
        Vec2 a = pc.transform.apply(pc.boundary[i].pos);
        Vec2 b = pc.transform.apply(pc.boundary[(i + 1) % n].pos);
        auto sh = pointToSegment(worldPos, a, b);
        if (sh.dist < bestDist) {
            bestDist = sh.dist;
            bestSeg = i;
            bestT = sh.t;
        }
    }
    if (outT) *outT = bestT;
    if (outDist) *outDist = bestDist;
    return bestSeg;
}

int findNearestPointIdx(const Piece& pc, Vec2 worldPos, double maxDistMm = 1e30) {
    int bestIdx = -1;
    double bestDist = maxDistMm;
    for (size_t i = 0; i < pc.boundary.size(); ++i) {
        Vec2 wp = pc.transform.apply(pc.boundary[i].pos);
        double d = (wp - worldPos).length();
        if (d <= bestDist) {
            bestDist = d;
            bestIdx = static_cast<int>(i);
        }
    }
    return bestIdx;
}

Vec2 worldDeltaToLocal(const Piece& pc, Vec2 worldFrom, Vec2 worldTo) {
    return pc.transform.inverseApply(worldTo) - pc.transform.inverseApply(worldFrom);
}

Piece* findPiecePtr(PatternDocument& doc, EntityId id) {
    for (auto& pc : doc.pieces) {
        if (pc.id == id) return &pc;
    }
    return nullptr;
}

const Piece* findPiecePtr(const PatternDocument& doc, EntityId id) {
    for (const auto& pc : doc.pieces) {
        if (pc.id == id) return &pc;
    }
    return nullptr;
}

int findPieceIdx(const PatternDocument& doc, EntityId id) {
    for (size_t i = 0; i < doc.pieces.size(); ++i) {
        if (doc.pieces[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

EntityId findPieceContaining(const PatternDocument& doc, Vec2 worldPos) {
    for (const auto& pc : doc.pieces) {
        if (!pc.visible) continue;
        auto poly = pieceWorldSewPolygon(pc, 1.5);
        if (pointInPolygon(worldPos, poly)) return pc.id;
    }
    return kInvalidId;
}

std::vector<EntityId> targetPieceIdsForSelection(const SelectionState& sel, const PatternDocument& doc) {
    std::set<EntityId> ids;
    for (EntityId pid : sel.pieceIds) ids.insert(pid);
    for (const auto& pr : sel.points) ids.insert(pr.pieceId);
    for (const auto& sr : sel.segments) ids.insert(sr.pieceId);
    for (const auto& pr : sel.internals) ids.insert(pr.first);
    for (const auto& pr : sel.notches) ids.insert(pr.first);
    for (const auto& pr : sel.drills) ids.insert(pr.first);
    for (const auto& pr : sel.texts) ids.insert(pr.first);
    std::vector<EntityId> out;
    for (EntityId id : ids) {
        if (findPiecePtr(doc, id)) out.push_back(id);
    }
    return out;
}

} // namespace

ToolManager::ToolManager(pds::history::HistoryManager& history)
    : history_(history) {
    rebuildSpatialIndex();
    setStatus("就绪：按 F1 查看新手指南，或直接拖动/框选裁片。");
}

void ToolManager::setStatus(const std::string& msg) {
    preview_.statusMessage = msg;
}

void ToolManager::rebuildSpatialIndex() {
    spatial_.rebuild(history_.document(), viewingHiddenSpace_);
}

void ToolManager::setViewingHiddenSpace(bool hidden) {
    if (viewingHiddenSpace_ == hidden) return;
    viewingHiddenSpace_ = hidden;
    selection_.clear();
    clearHoverPreview();
    rebuildSpatialIndex();
    setStatus(hidden ? "已切换至隐藏空间（仅显示已隐藏的裁片）。"
                     : "已切换至显示空间。");
}

void ToolManager::clearHoverPreview() {
    preview_.hasHover = false;
    preview_.hoverKind = HitKind::None;
    preview_.hoverPieceId = kInvalidId;
    preview_.hoverEntityId = kInvalidId;
    preview_.hoverSegIdx = -1;
    preview_.hoverLabel.clear();
}

void ToolManager::updateHoverPreview(Vec2 worldPos, double hitRadiusMm) {
    clearHoverPreview();
    if (dragging_ || clickMoveActive_) return;

    const auto& doc = history_.document();
    const double r = std::max(1.0, hitRadiusMm);

    auto formatOne = [](double v) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.1f", v);
        return std::string(buf);
    };

    if (activeTool_ == ToolId::AddPoint || activeTool_ == ToolId::AddNotch) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc || pc->boundary.size() < 2) return;
        int n = static_cast<int>(pc->boundary.size());
        int seg = (hit.kind == HitKind::Segment) ? (((hit.index % n) + n) % n)
                                                 : findNearestSegment(*pc, worldPos);
        if (seg < 0) return;
        Vec2 a = pc->transform.apply(pc->boundary[seg].pos);
        Vec2 b = pc->transform.apply(pc->boundary[(seg + 1) % n].pos);
        auto sh = pointToSegment(worldPos, a, b);
        double segLen = (b - a).length();
        double dStart = sh.t * segLen;
        double dEnd = (1.0 - sh.t) * segLen;
        preview_.hasHover = true;
        preview_.hoverKind = HitKind::Segment;
        preview_.hoverPieceId = pc->id;
        preview_.hoverEntityId = pc->id;
        preview_.hoverSegIdx = seg;
        preview_.hoverPosWorld = sh.closest;
        preview_.hoverLabel = "距起点 " + formatOne(dStart) + " mm | 距终点 " + formatOne(dEnd) + " mm";
        return;
    }

    if (activeTool_ == ToolId::SeamAllowance) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.3, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc || pc->boundary.empty()) return;
        preview_.hasHover = true;
        preview_.hoverPieceId = pc->id;
        preview_.hoverEntityId = pc->id;
        if (hit.kind == HitKind::Segment && hit.index >= 0 && hit.index < static_cast<int>(pc->boundary.size())) {
            preview_.hoverKind = HitKind::Segment;
            preview_.hoverSegIdx = hit.index;
            preview_.hoverPosWorld = hit.posWorld;
            preview_.hoverLabel = "当前缝份: " + formatOne(pc->boundary[hit.index].seamAllowance) + " mm";
        } else {
            preview_.hoverKind = HitKind::Piece;
            preview_.hoverPosWorld = worldPos;
            preview_.hoverLabel = "当前缝份: " + formatOne(pc->boundary[0].seamAllowance) + " mm";
        }
        return;
    }

    if (activeTool_ == ToolId::CutPiece) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 2.5,
                                    FilterPoint | FilterCurvePoint | FilterCornerPoint | FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc || pc->boundary.size() < 2) return;
        int ptIdx = findNearestPointIdx(*pc, worldPos, r * 2.5);
        Vec2 snapped = worldPos;
        HitKind kind = HitKind::Segment;
        int segIdx = -1;
        if (ptIdx >= 0) {
            snapped = pc->transform.apply(pc->boundary[ptIdx].pos);
            kind = HitKind::Point;
            segIdx = ptIdx;
        } else {
            double dist = 1e30;
            int s = findNearestSegment(*pc, worldPos, nullptr, &dist);
            if (s >= 0 && dist <= r * 2.5) {
                int n = static_cast<int>(pc->boundary.size());
                auto sh = pointToSegment(worldPos,
                                         pc->transform.apply(pc->boundary[s].pos),
                                         pc->transform.apply(pc->boundary[(s + 1) % n].pos));
                snapped = sh.closest;
                segIdx = s;
            }
        }
        preview_.hasHover = true;
        preview_.hoverKind = kind;
        preview_.hoverPieceId = pc->id;
        preview_.hoverEntityId = (kind == HitKind::Point && segIdx >= 0) ? pc->boundary[segIdx].id : pc->id;
        preview_.hoverSegIdx = segIdx;
        preview_.hoverPosWorld = snapped;
        preview_.hoverLabel = pendingDraftWorld_.empty() ? "剪开起点(吸附轮廓)" : "剪开终点(吸附轮廓)";
        return;
    }

    if (activeTool_ == ToolId::WalkPiece && !walkHasStartArc_) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.6,
                                    FilterPoint | FilterCurvePoint | FilterCornerPoint |
                                    FilterNotch | FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return;
        auto sample = projectPointOntoPieceContour(*pc, worldPos, true);
        if (!sample.valid) return;
        preview_.hasHover = true;
        preview_.hoverKind = HitKind::Segment;
        preview_.hoverPieceId = pc->id;
        preview_.hoverEntityId = pc->id;
        preview_.hoverSegIdx = sample.segIdx;
        preview_.hoverPosWorld = sample.posWorld;
        preview_.hoverLabel = (walkMovePieceId_ == kInvalidId) ? "移动片起点" : "不动片贴合点";
        return;
    }

    if (activeTool_ == ToolId::SeamCornerTool || activeTool_ == ToolId::ChamferCorner ||
        activeTool_ == ToolId::PointConnection || activeTool_ == ToolId::SubsegmentMove) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4,
                                    FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind != HitKind::Point) return;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc || hit.index < 0 || hit.index >= static_cast<int>(pc->boundary.size())) return;
        preview_.hasHover = true;
        preview_.hoverKind = HitKind::Point;
        preview_.hoverPieceId = pc->id;
        preview_.hoverEntityId = hit.entityId;
        preview_.hoverSegIdx = hit.index;
        preview_.hoverPosWorld = hit.posWorld;
        if (activeTool_ == ToolId::SeamCornerTool) {
            preview_.hoverLabel = std::string("缝角点 · 当前: ") + cornerTypeNameZh(pc->boundary[hit.index].cornerType);
        } else if (activeTool_ == ToolId::ChamferCorner) {
            preview_.hoverLabel = "切角顶点 (距离 " + formatOne(defaultChamferDistMm) + " mm)";
        } else if (activeTool_ == ToolId::PointConnection) {
            preview_.hoverLabel = (pendingConnPieceA_ == kInvalidId) ? "连接点 A" : "连接点 B";
        } else {
            preview_.hoverLabel = (subsegStartIdx_ < 0) ? "子段起点" : ((subsegEndIdx_ < 0) ? "子段终点" : "拖动移动子段");
        }
        return;
    }

    if (activeTool_ == ToolId::SelectSegment || activeTool_ == ToolId::TracePiece ||
        activeTool_ == ToolId::EqualSegments || activeTool_ == ToolId::SegmentLength ||
        activeTool_ == ToolId::MatchSeam || activeTool_ == ToolId::NotchAlongSeg ||
        activeTool_ == ToolId::ButtonAlongSeg || activeTool_ == ToolId::DartMulti ||
        activeTool_ == ToolId::PleatMulti || activeTool_ == ToolId::WalkSegments) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment);
        if (hit.kind != HitKind::Segment) return;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc || pc->boundary.size() < 2) return;
        preview_.hasHover = true;
        preview_.hoverKind = HitKind::Segment;
        preview_.hoverPieceId = pc->id;
        preview_.hoverEntityId = pc->id;
        preview_.hoverSegIdx = hit.index;
        preview_.hoverPosWorld = hit.posWorld;
        preview_.hoverLabel = "边长 " + formatOne(segmentArcLength(*pc, hit.index)) + " mm";
        return;
    }

    if (activeTool_ == ToolId::SelectInternal || activeTool_ == ToolId::TrimInternal) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4,
                                    FilterInternal | FilterDart | FilterNotch | FilterDrillHole | FilterText | FilterGrainline);
        if (hit.kind == HitKind::None) return;
        preview_.hasHover = true;
        preview_.hoverKind = hit.kind;
        preview_.hoverPieceId = hit.pieceId;
        preview_.hoverEntityId = hit.entityId;
        preview_.hoverSegIdx = hit.index;
        preview_.hoverPosWorld = hit.posWorld;
        preview_.hoverLabel = (activeTool_ == ToolId::TrimInternal) ? "修剪内部线" : "内部图元";
        return;
    }

    uint32_t mask = (activeTool_ == ToolId::Select) ? filter_.mask()
                  : (FilterPoint | FilterCurvePoint | FilterCornerPoint | FilterNotch | FilterSegment | FilterPiece);
    auto hit = spatial_.hitTest(doc, worldPos, r, mask);
    if (hit.kind == HitKind::None) return;
    preview_.hasHover = true;
    preview_.hoverKind = hit.kind;
    preview_.hoverPieceId = hit.pieceId;
    preview_.hoverEntityId = hit.entityId;
    preview_.hoverSegIdx = hit.index;
    preview_.hoverPosWorld = hit.posWorld;
    if (hit.kind == HitKind::Point) {
        preview_.hoverLabel = "控制点";
    } else if (hit.kind == HitKind::Segment) {
        if (const auto* pc = findPiecePtr(doc, hit.pieceId)) {
            preview_.hoverLabel = "边长 " + formatOne(segmentArcLength(*pc, hit.index)) + " mm";
        }
    }
}

void ToolManager::clearWalkState() {
    preview_.hasWalkGhost = false;
    preview_.walkShowRedX = false;
    preview_.walkPieceId = kInvalidId;
    preview_.walkTrailStationary.clear();
    preview_.walkTrailWalking.clear();
    preview_.walkHudText.clear();
    preview_.hasWalkPick1 = false;
    preview_.walkPick1PieceId = kInvalidId;
    walkStatPieceId_ = kInvalidId;
    walkStatSeg_ = -1;
    walkMovePieceId_ = kInvalidId;
    walkMoveSeg_ = -1;
    walkDist_ = 0.0;
    walkStartArcS_ = 0.0;
    walkStartArcW_ = 0.0;
    walkLastProjArcS_ = 0.0;
    walkDeltaArc_ = 0.0;
    walkStatTotalArc_ = 0.0;
    walkExtraPivotRad_ = 0.0;
    walkHasMoved_ = false;
    walkContactSegS_ = -1;
    walkContactTS_ = 0.0;
    walkContactSegW_ = -1;
    walkContactTW_ = 0.0;
    walkHasStartArc_ = false;
    walkDragScrubbing_ = false;
    walkOpts_.active = false;
    walkOpts_.walking = false;
    walkOpts_.distMovingMm = 0.0;
    walkOpts_.distStationaryMm = 0.0;
    walkOpts_.movingPrevPtMm = 0.0;
    walkOpts_.movingNextPtMm = 0.0;
    walkOpts_.statPrevPtMm = 0.0;
    walkOpts_.statNextPtMm = 0.0;
}

void ToolManager::clearTier2PendingState() {
    pendingMatchSeamPieceId_ = kInvalidId;
    pendingMatchSeamSegIdx_ = -1;
    pendingPivotDartPieceId_ = kInvalidId;
    pendingPivotDartId_ = kInvalidId;
    pendingTraceChain_.clear();
    multiWalkMoveChain_.clear();
    multiWalkStatChain_.clear();
    multiWalkArcMm_ = 0.0;
    multiWalkPhase_ = 0;
    pendingConstraintSegs_.clear();
    pendingConnPieceA_ = kInvalidId;
    pendingConnPtA_ = kInvalidId;
    subsegPieceId_ = kInvalidId;
    subsegStartIdx_ = -1;
    subsegEndIdx_ = -1;
}

void ToolManager::updateMultiWalkPreview() {
    if (multiWalkStatChain_.empty() || multiWalkMoveChain_.empty()) {
        preview_.hasWalkGhost = false;
        preview_.walkTrailStationary.clear();
        preview_.walkTrailWalking.clear();
        preview_.walkHudText.clear();
        return;
    }
    const auto& doc = history_.document();
    auto res = computeMultiSegmentWalkPose(doc, multiWalkStatChain_, multiWalkMoveChain_,
                                           multiWalkArcMm_, walkClockwise_,
                                           walkOpts_.ratioMoving, walkOpts_.ratioStationary, true);
    if (!res.valid) return;
    preview_.hasWalkGhost = true;
    preview_.walkShowRedX = (std::fabs(multiWalkArcMm_) > 1e-4);
    preview_.walkPieceId = res.activeWalkingPieceId;
    preview_.walkTransform = res.activeWalkingTransform;
    preview_.walkContactWorld = res.contactPointWorld;
    preview_.walkTrailStationary = res.stationaryChainWorld;
    preview_.walkTrailWalking = res.walkingChainWorld;
    char buf[224];
    std::snprintf(buf, sizeof(buf),
                  "多段步行 %.1f mm | 固定链 %.1f / 移动链 %.1f mm (差 %+.1f mm / %+.1f%%)",
                  res.walkedArcMm, res.stationaryTotalMm, res.walkingTotalMm,
                  res.diffMm, res.easePercent);
    preview_.walkHudText = buf;
    setStatus(std::string(buf) + " · 单击固定链继续步行，右键结束");
}

void ToolManager::cancelCurrentWalkPair() {
    finishWalkAndRestore(false);
}

void ToolManager::finishWalkAndRestore(bool keepNewPosition) {
    if (keepNewPosition && isWalkPairActive()) {
        commitWalkPiecePosition();
    } else {
        clearWalkState();
    }
    // Always stay in Walk tool ready for next pair!
    activeTool_ = ToolId::WalkPiece;
    setStatus("选择点或剪口给移动纸样步行");
}

bool ToolManager::commitWalkPiecePosition() {
    if (!isWalkPairActive()) return false;
    EntityId pid = preview_.walkPieceId;
    Transform2D targetTf = preview_.walkTransform;
    bool ok = history_.executeMutation("walk_commit", "保留走边移动片位置", {pid}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pid);
        if (!pc) return false;
        pc->transform = targetTf;
        return true;
    });
    clearWalkState();
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将移动纸样保留在当前走边位置（可按 Ctrl+Z 撤销）。");
    }
    return ok;
}

void ToolManager::updateWalkPreview() {
    if (!walkHasStartArc_ || walkStatPieceId_ == kInvalidId || walkMovePieceId_ == kInvalidId) {
        preview_.hasWalkGhost = false;
        preview_.walkShowRedX = false;
        preview_.walkTrailStationary.clear();
        preview_.walkTrailWalking.clear();
        preview_.walkHudText.clear();
        walkOpts_.active = false;
        walkOpts_.walking = false;
        return;
    }
    const auto& doc = history_.document();
    const auto* statP = findPiecePtr(doc, walkStatPieceId_);
    const auto* moveP = findPiecePtr(doc, walkMovePieceId_);
    if (!statP || !moveP) {
        clearWalkState();
        return;
    }

    auto wr = computeContinuousWalkPose(*statP, walkStartArcS_, walkDeltaArc_,
                                        *moveP, walkStartArcW_, walkClockwise_, true,
                                        walkOpts_.ratioMoving, walkOpts_.ratioStationary,
                                        walkExtraPivotRad_);
    if (!wr.valid) return;

    preview_.hasWalkGhost = true;
    preview_.hasWalkPick1 = false;
    preview_.walkShowRedX = walkHasMoved_;
    preview_.walkPieceId = walkMovePieceId_;
    preview_.walkTransform = wr.walkingWorldTransform;
    preview_.walkContactWorld = wr.contactPointWorld;
    preview_.walkTrailStationary = wr.stationaryTrailWorld;
    preview_.walkTrailWalking = wr.walkingTrailWorld;
    walkContactSegS_ = wr.stationarySegIdx;
    walkContactTS_ = wr.stationarySegT;
    walkContactSegW_ = wr.walkingSegIdx;
    walkContactTW_ = wr.walkingSegT;
    walkStatSeg_ = wr.stationarySegIdx;
    walkMoveSeg_ = wr.walkingSegIdx;
    walkDist_ = wr.walkedArcMm;
    walkStatTotalArc_ = wr.stationaryTotalArcMm;

    walkOpts_.active = true;
    walkOpts_.walking = walkHasMoved_;
    walkOpts_.clockwise = walkClockwise_;
    walkOpts_.distStationaryMm = wr.walkedArcMm;
    walkOpts_.distMovingMm = wr.walkingMovedArcMm;
    walkOpts_.statPrevPtMm = wr.stationaryDistPrevPtMm;
    walkOpts_.statNextPtMm = wr.stationaryDistNextPtMm;
    walkOpts_.movingPrevPtMm = wr.walkingDistPrevPtMm;
    walkOpts_.movingNextPtMm = wr.walkingDistNextPtMm;

    char buf[224];
    std::snprintf(buf, sizeof(buf),
                  "已走 %.1f mm | Ctrl+W 选项/眼刀 · F11 方向 · F12 双片眼刀 · Esc 完成",
                  wr.walkedArcMm);
    preview_.walkHudText = buf;
    if (walkHasMoved_) {
        setStatus("按\"F11\"更改步行方向，按\"Ctrl+W\"打开步行选项/眼刀，按\"ESC\"完成步行");
    } else {
        setStatus("按沿线固定纸样(不是现用纸样) — 单击固定纸样边走动，Ctrl+W 打开步行选项");
    }
}

WalkOptionsState ToolManager::walkState() const {
    WalkOptionsState st = walkOpts_;
    st.clockwise = walkClockwise_;
    st.active = isWalkPairActive();
    st.walking = isWalkPairActive() && walkHasMoved_;
    return st;
}

bool ToolManager::applyWalkOptions(const WalkOptionsState& opts, bool applyDistance) {
    const double prevStatDist = walkOpts_.distStationaryMm;
    const double prevMoveDist = walkOpts_.distMovingMm;

    walkOpts_.stepMm = std::max(0.1, opts.stepMm);
    walkOpts_.notchOnPoint = opts.notchOnPoint;
    walkOpts_.skipOpenDart = opts.skipOpenDart;
    walkOpts_.skipOpenPleat = opts.skipOpenPleat;
    walkOpts_.clockwise = opts.clockwise;
    walkClockwise_ = opts.clockwise;
    walkOpts_.useSupportNotch = opts.useSupportNotch;
    walkOpts_.notchType = opts.notchType;
    walkOpts_.notchCommand = opts.notchCommand;
    walkOpts_.ratioMoving = std::max(0.05, opts.ratioMoving);
    walkOpts_.ratioStationary = std::max(0.05, opts.ratioStationary);

    if (!isWalkPairActive()) {
        return true;
    }

    if (applyDistance) {
        if (std::fabs(opts.distStationaryMm - prevStatDist) > 1e-4) {
            walkDeltaArc_ = opts.distStationaryMm;
            if (walkStatTotalArc_ > 1e-6) {
                double p = std::fmod(walkStartArcS_ + (walkClockwise_ ? walkDeltaArc_ : -walkDeltaArc_), walkStatTotalArc_);
                if (p < 0.0) p += walkStatTotalArc_;
                walkLastProjArcS_ = p;
            }
            walkHasMoved_ = (std::fabs(walkDeltaArc_) > 1e-4);
        } else if (std::fabs(opts.distMovingMm - prevMoveDist) > 1e-4) {
            walkDeltaArc_ = opts.distMovingMm * (walkOpts_.ratioStationary / walkOpts_.ratioMoving);
            if (walkStatTotalArc_ > 1e-6) {
                double p = std::fmod(walkStartArcS_ + (walkClockwise_ ? walkDeltaArc_ : -walkDeltaArc_), walkStatTotalArc_);
                if (p < 0.0) p += walkStatTotalArc_;
                walkLastProjArcS_ = p;
            }
            walkHasMoved_ = (std::fabs(walkDeltaArc_) > 1e-4);
        }
    }
    updateWalkPreview();
    return true;
}

bool ToolManager::stepWalk(int steps) {
    if (!isWalkPairActive() || steps == 0) return false;
    double stepDelta = static_cast<double>(steps) * std::max(0.1, walkOpts_.stepMm);
    walkDeltaArc_ += stepDelta;
    if (walkStatTotalArc_ > 1e-6) {
        double p = std::fmod(walkStartArcS_ + (walkClockwise_ ? walkDeltaArc_ : -walkDeltaArc_), walkStatTotalArc_);
        if (p < 0.0) p += walkStatTotalArc_;
        walkLastProjArcS_ = p;
    }
    walkHasMoved_ = true;
    updateWalkPreview();
    return true;
}

bool ToolManager::pivotWalkPiece(double deltaDeg) {
    if (!isWalkPairActive()) return false;
    walkExtraPivotRad_ += deltaDeg * kPi / 180.0;
    updateWalkPreview();
    return true;
}

bool ToolManager::reconnectWalk() {
    if (!isWalkPairActive()) return false;
    walkDeltaArc_ = 0.0;
    walkLastProjArcS_ = walkStartArcS_;
    walkExtraPivotRad_ = 0.0;
    walkHasMoved_ = false;
    preview_.walkShowRedX = false;
    updateWalkPreview();
    return true;
}

bool ToolManager::adjustLastPointMove(double dxMm, double dyMm) {
    if (!hasLastMovedStep_ || lastMovedPts_.empty()) return false;
    double adjX = dxMm - lastMovedDx_;
    double adjY = dyMm - lastMovedDy_;
    pendingMoveConfirm_.active = false;
    if (std::fabs(adjX) < 1e-5 && std::fabs(adjY) < 1e-5) {
        return true;
    }
    // Undo previous move step and apply exact (dxMm, dyMm) so history stays 1 crisp step
    if (history_.canUndo()) {
        history_.undo();
    }
    std::vector<EntityId> affected;
    for (const auto& [pid, _] : lastMovedPts_) affected.push_back(pid);
    bool ok = history_.executeMutation("move_point_confirm", "精确移动控制点", affected, [&](PatternDocument& d) {
        int moved = 0;
        for (const auto& [pid, ptIds] : lastMovedPts_) {
            if (auto* pc = findPiecePtr(d, pid)) {
                Vec2 localDelta = worldDeltaToLocal(*pc, {0.0, 0.0}, {dxMm, dyMm});
                moved += movePoints(*pc, ptIds, localDelta);
            }
        }
        return moved > 0;
    });
    if (ok) {
        lastMovedDx_ = dxMm;
        lastMovedDy_ = dyMm;
        rebuildSpatialIndex();
        setStatus("已精确确认移动控制点 (ΔX " + formatMm(dxMm) + ", ΔY " + formatMm(dyMm) + " mm)。");
    }
    return ok;
}

bool ToolManager::cancelLastPointMove() {
    pendingMoveConfirm_.active = false;
    if (!hasLastMovedStep_) return false;
    hasLastMovedStep_ = false;
    lastMovedPts_.clear();
    bool ok = history_.undo();
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已取消移动控制点并恢复原位。");
    }
    return ok;
}

bool ToolManager::adjustLastNotchPlacement(double distFromPrevMm, bool insertPoint,
                                           NotchType type, double depthMm, double widthMm) {
    const PendingNotchConfirm info = pendingNotchConfirm_;
    pendingNotchConfirm_.active = false;
    if (!hasLastNotchStep_ || info.pieceId == kInvalidId || info.origSegIdx < 0) return false;
    hasLastNotchStep_ = false;

    if (history_.canUndo()) {
        history_.undo();
    }

    const EntityId pid = info.pieceId;
    const int origSeg = info.origSegIdx;
    const double safeDepth = std::max(0.5, depthMm);
    const double safeWidth = std::max(0.5, widthMm);
    const double segLen = std::max(1e-4, info.segLenMm);
    const double clampedDist = std::clamp(distFromPrevMm, 0.0, segLen);
    const double t = info.isOnExistingPoint ? 0.0 : clampDouble(clampedDist / segLen, 0.0, 1.0);
    const bool nearPrev = info.isOnExistingPoint || clampedDist < 0.05 || t <= 0.0005;
    const bool nearNext = !info.isOnExistingPoint && ((segLen - clampedDist) < 0.05 || t >= 0.9995);
    const bool shouldInsertPt = (!info.isOnExistingPoint && insertPoint && !nearPrev && !nearNext);

    const char* actionKey = shouldInsertPt ? "add_notch_point_confirm" : "add_notch_confirm";
    const char* actionSummary = shouldInsertPt ? "加点并添加剪口" : "添加对位剪口";

    bool ok = history_.executeMutation(actionKey, actionSummary, {pid}, [&](PatternDocument& d) {
        auto* p = findPiecePtr(d, pid);
        if (!p || p->boundary.size() < 2) return false;
        const int n = static_cast<int>(p->boundary.size());
        const int seg = ((origSeg % n) + n) % n;
        const int nextIdx = (seg + 1) % n;
        if (shouldInsertPt) {
            const bool isCurveSeg = p->boundary[seg].isCurve || p->boundary[nextIdx].isCurve;
            if (addPointOnSegment(*p, seg, t, isCurveSeg, d.nextId) == kInvalidId) return false;
            return addNotch(*p, seg + 1, 0.0, type, safeDepth, safeWidth, d.nextId) != kInvalidId;
        }
        if (nearNext) {
            return addNotch(*p, nextIdx, 0.0, type, safeDepth, safeWidth, d.nextId) != kInvalidId;
        }
        if (nearPrev) {
            return addNotch(*p, seg, 0.0, type, safeDepth, safeWidth, d.nextId) != kInvalidId;
        }
        return addNotch(*p, seg, t, type, safeDepth, safeWidth, d.nextId) != kInvalidId;
    });
    if (ok) {
        rebuildSpatialIndex();
        if (shouldInsertPt) {
            setStatus("已生成轮廓点并添加剪口（距上个点 " + formatMm(clampedDist) +
                      " mm，距下个点 " + formatMm(std::max(0.0, segLen - clampedDist)) + " mm）。");
        } else if (info.isOnExistingPoint) {
            setStatus("已在控制点处添加剪口。");
        } else {
            setStatus("已在轮廓边上添加剪口（距上个点 " + formatMm(clampedDist) +
                      " mm，距下个点 " + formatMm(std::max(0.0, segLen - clampedDist)) + " mm）。");
        }
    }
    return ok;
}

bool ToolManager::cancelLastNotchPlacement() {
    pendingNotchConfirm_.active = false;
    if (!hasLastNotchStep_) return false;
    hasLastNotchStep_ = false;
    bool ok = history_.undo();
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已取消添加剪口。");
    }
    return ok;
}

void ToolManager::setActiveTool(ToolId tool) {
    if (dragging_ || clickMoveActive_) {
        history_.endCoalesce(dragMoved_);
        dragging_ = false;
        dragMoved_ = false;
        isMarquee_ = false;
        clickMoveActive_ = false;
    }
    previousTool_ = activeTool_;
    activeTool_ = tool;
    pendingDraftWorld_.clear();
    pendingDraftPieceId_ = kInvalidId;
    pendingDartPieceId_ = kInvalidId;
    pendingDartId_ = kInvalidId;
    seamRangePieceId_ = kInvalidId;
    seamRangeSegA_ = -1;
    clearTier2PendingState();

    preview_.hasMarquee = false;
    preview_.hasRubberBand = false;
    preview_.rubberPoints.clear();
    preview_.rubberClosed = false;
    preview_.hasMoveHud = false;
    clearHoverPreview();
    if (tool != ToolId::MeasureDistance) {
        preview_.hasMeasureLine = false;
    }
    if (tool != ToolId::WalkPiece && tool != ToolId::WalkSegments) {
        clearWalkState();
    }

    if (tool == ToolId::WalkPiece) {
        setStatus("选择点或剪口给移动纸样步行");
    } else if (const auto* desc = findToolDescriptor(tool)) {
        setStatus(std::string(desc->nameZh) + " (" + desc->shortcut + ")：" + desc->hintZh);
    }
}

void ToolManager::escapeToSelect() {
    if (dragging_ || clickMoveActive_) {
        history_.endCoalesce(false);
        dragging_ = false;
        dragMoved_ = false;
        isMarquee_ = false;
        clickMoveActive_ = false;
        rebuildSpatialIndex();
    }
    pendingDraftWorld_.clear();
    pendingDraftPieceId_ = kInvalidId;
    pendingDartPieceId_ = kInvalidId;
    pendingDartId_ = kInvalidId;
    seamRangePieceId_ = kInvalidId;
    seamRangeSegA_ = -1;
    clearTier2PendingState();
    preview_.hasMarquee = false;
    preview_.hasRubberBand = false;
    preview_.rubberPoints.clear();
    preview_.hasMeasureLine = false;
    preview_.hasMoveHud = false;
    clearHoverPreview();
    clearWalkState();
    activeTool_ = ToolId::Select;
    setStatus("已返回选择工具 (Z)。");
}

bool ToolManager::onMousePress(Vec2 worldPos, double hitRadiusMm, bool shiftDown, bool ctrlDown) {
    // MovePoint Click-Move-Click: 2nd click drops & populates pendingMoveConfirm_ for MovePointDialog!
    if (clickMoveActive_) {
        bool committed = dragMoved_;
        history_.endCoalesce(committed);
        clickMoveActive_ = false;
        dragging_ = false;
        dragMoved_ = false;
        preview_.hasMoveHud = false;
        if (committed) {
            rebuildSpatialIndex();
            Vec2 tot = worldPos - clickMoveOriginWorld_;
            // Capture moved point ids for adjustLastPointMove / cancelLastPointMove
            lastMovedPts_.clear();
            std::map<EntityId, std::vector<EntityId>> byPiece;
            for (const auto& pr : selection_.points) byPiece[pr.pieceId].push_back(pr.pointId);
            for (const auto& [pid, ids] : byPiece) lastMovedPts_.emplace_back(pid, ids);
            lastMovedDx_ = tot.x;
            lastMovedDy_ = tot.y;
            hasLastMovedStep_ = !lastMovedPts_.empty();

            if (activeTool_ == ToolId::MovePoint && !skipMovePointDialog && hasLastMovedStep_) {
                pendingMoveConfirm_.active = true;
                pendingMoveConfirm_.dxMm = tot.x;
                pendingMoveConfirm_.dyMm = tot.y;
                pendingMoveConfirm_.distMm = tot.length();
                pendingMoveConfirm_.angleDeg = normalizeAngleDeg(std::atan2(tot.y, tot.x) * 180.0 / kPi);
            }
            setStatus("已完成控制点移动，可按 Ctrl+Z 撤销。");
        } else {
            pendingMoveConfirm_.active = false;
            hasLastMovedStep_ = false;
            setStatus("位置未变化，已结束移动。");
        }
        return true;
    }

    dragStartWorld_ = worldPos;
    dragLastWorld_ = worldPos;
    clickMoveOriginWorld_ = worldPos;
    dragShift_ = shiftDown;
    dragCtrl_ = ctrlDown;
    dragMoved_ = false;
    dragging_ = false;
    isMarquee_ = false;
    dragPieceId_ = kInvalidId;

    const auto& doc = history_.document();
    const double r = std::max(1.0, hitRadiusMm);

    // ------------------------------------------------------------------
    // Select / MovePoint / MultiMove
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::Select || activeTool_ == ToolId::MovePoint || activeTool_ == ToolId::MultiMove) {
        // MultiMove (Q): clicking near any selected point OR inside selected points' world BBox moves ALL selected points together!
        if (activeTool_ == ToolId::MultiMove && !selection_.points.empty() && !shiftDown && !ctrlDown) {
            BBox selBox;
            for (const auto& pr : selection_.points) {
                if (const auto* pc = findPiecePtr(doc, pr.pieceId)) {
                    int idx = findPointIndexById(*pc, pr.pointId);
                    if (idx >= 0) selBox.expand(pc->transform.apply(pc->boundary[idx].pos));
                }
            }
            if (selBox.valid() && selBox.inflated(r).contains(worldPos)) {
                auto affected = targetPieceIdsForSelection(selection_, doc);
                if (!affected.empty()) {
                    history_.beginCoalesce("move_pts", "multi_move", "批量移动控制点", affected);
                    dragging_ = true;
                    dragPieceId_ = affected.front();
                    clickMoveOriginWorld_ = worldPos;
                    clearHoverPreview();
                    setStatus("拖动移动 " + std::to_string(selection_.points.size()) + " 个控制点，松开完成。");
                    return true;
                }
            }
        }

        uint32_t mask = filter_.mask();
        if (activeTool_ == ToolId::MovePoint) {
            mask = FilterPoint | FilterCurvePoint | FilterCornerPoint | FilterPiece;
        }
        auto hit = spatial_.hitTest(doc, worldPos, r, mask);

        if (hit.kind == HitKind::Point) {
            PointRef pref{hit.pieceId, hit.entityId};
            bool alreadySelected = selection_.points.count(pref) > 0;
            if (ctrlDown) {
                selection_.applyHit(hit, false, true);
                setStatus("已从选区移除控制点，当前共选 " + std::to_string(selection_.points.size()) + " 个点。");
                return true;
            }
            if (shiftDown) {
                selection_.applyHit(hit, true, false);
            } else if (!alreadySelected) {
                selection_.clear();
                selection_.points.insert(pref);
            }

            // Start drag-coalesced multi-point move (respect locked pieces)
            if (const auto* hitPc = findPiecePtr(doc, hit.pieceId); hitPc && hitPc->locked) {
                setStatus("该裁片已锁定 (按 F3 解锁)，无法移动控制点。");
                return true;
            }
            auto affected = targetPieceIdsForSelection(selection_, doc);
            affected.erase(std::remove_if(affected.begin(), affected.end(), [&](EntityId pid) {
                const auto* p = findPiecePtr(doc, pid);
                return !p || p->locked;
            }), affected.end());
            if (!affected.empty()) {
                history_.beginCoalesce("move_pts", "move_point",
                                       selection_.points.size() > 1 ? "批量移动控制点" : "移动控制点",
                                       affected);
                dragging_ = true;
                dragPieceId_ = hit.pieceId;
                clickMoveOriginWorld_ = worldPos;
                clearHoverPreview();
                setStatus("拖动或单击-移动-单击以移动 " + std::to_string(selection_.points.size()) + " 个控制点。");
                return true;
            }
        }

        if (activeTool_ == ToolId::MultiMove && hit.kind != HitKind::Point) {
            isMarquee_ = true;
            dragging_ = true;
            preview_.hasMarquee = true;
            preview_.marqueeRect = {worldPos.x, worldPos.y, worldPos.x, worldPos.y};
            preview_.marqueeCrossing = false;
            return true;
        }

        if (hit.kind == HitKind::Piece || hit.kind == HitKind::Segment ||
            hit.kind == HitKind::Grainline || hit.kind == HitKind::Internal ||
            hit.kind == HitKind::Dart || hit.kind == HitKind::Notch ||
            hit.kind == HitKind::DrillHole || hit.kind == HitKind::Text) {
            bool pieceAlreadySelected = selection_.pieceIds.count(hit.pieceId) > 0;
            if (ctrlDown || shiftDown) {
                selection_.applyHit(hit, shiftDown, ctrlDown);
            } else if (hit.kind == HitKind::Piece && pieceAlreadySelected) {
                // Keep multi-piece selection for dragging
            } else {
                selection_.applyHit(hit, false, false);
            }

            if (activeTool_ == ToolId::Select && (hit.kind == HitKind::Piece || hit.kind == HitKind::Grainline) && !ctrlDown) {
                std::vector<EntityId> moveIds;
                for (EntityId pid : selection_.pieceIds) {
                    if (const auto* p = findPiecePtr(doc, pid); p && !p->locked) {
                        moveIds.push_back(pid);
                    }
                }
                if (moveIds.empty()) {
                    if (const auto* p = findPiecePtr(doc, hit.pieceId); p && !p->locked) {
                        moveIds.push_back(hit.pieceId);
                    } else {
                        setStatus("裁片已锁定 (按 F3 解锁)，无法拖动平移。");
                        return true;
                    }
                }
                history_.beginCoalesce("move_piece", "select", "移动裁片", moveIds);
                dragging_ = true;
                dragPieceId_ = hit.pieceId;
                setStatus("拖动平移裁片，松开完成。");
            }
            return true;
        }

        // Empty space -> start marquee
        isMarquee_ = true;
        dragging_ = true;
        preview_.hasMarquee = true;
        preview_.marqueeRect = {worldPos.x, worldPos.y, worldPos.x, worldPos.y};
        preview_.marqueeCrossing = false;
        return true;
    }

    // ------------------------------------------------------------------
    // MoveProportional
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::MoveProportional) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPoint | FilterCurvePoint | FilterCornerPoint | FilterSegment);
        if (hit.pieceId != kInvalidId) {
            const auto* pc = findPiecePtr(doc, hit.pieceId);
            if (!pc || pc->boundary.size() < 3) return false;
            dragPieceId_ = hit.pieceId;
            int idx = (hit.kind == HitKind::Point) ? hit.index : hit.index;
            selection_.clear();
            selection_.segments.insert({hit.pieceId, idx});
            history_.beginCoalesce("move_prop", "move_proportional", "比例移动轮廓", {hit.pieceId});
            dragging_ = true;
            setStatus("拖动以比例平移邻近轮廓点。");
            return true;
        }
        return false;
    }

    // ------------------------------------------------------------------
    // MoveParallel
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::MoveParallel) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment);
        if (hit.kind == HitKind::Segment) {
            dragPieceId_ = hit.pieceId;
            selection_.clear();
            selection_.segments.insert({hit.pieceId, hit.index});
            history_.beginCoalesce("move_parallel", "move_parallel", "平行移动轮廓边", {hit.pieceId});
            dragging_ = true;
            setStatus("沿边法向拖动，松开完成；或底部输入精确偏移。");
            return true;
        }
        return false;
    }

    // ------------------------------------------------------------------
    // SlidePoint
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::SlidePoint) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind == HitKind::Point) {
            dragPieceId_ = hit.pieceId;
            selection_.clear();
            selection_.points.insert({hit.pieceId, hit.entityId});
            history_.beginCoalesce("slide_pt", "slide_point", "沿线滑动控制点", {hit.pieceId});
            dragging_ = true;
            setStatus("沿轮廓切向拖动滑动控制点。");
            return true;
        }
        return false;
    }

    // ------------------------------------------------------------------
    // AddPoint
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::AddPoint) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment | FilterPiece);
        if (hit.pieceId != kInvalidId) {
            EntityId pid = hit.pieceId;
            const auto* pc = findPiecePtr(doc, pid);
            if (!pc) return false;
            double t = 0.5;
            int seg = (hit.kind == HitKind::Segment) ? hit.index : findNearestSegment(*pc, worldPos, &t);
            if (hit.kind == HitKind::Segment) {
                findNearestSegment(*pc, worldPos, &t);
                // Refine t strictly on hit segment
                int n = static_cast<int>(pc->boundary.size());
                if (n >= 2) {
                    int s = ((hit.index % n) + n) % n;
                    auto sh = pointToSegment(worldPos,
                                             pc->transform.apply(pc->boundary[s].pos),
                                             pc->transform.apply(pc->boundary[(s + 1) % n].pos));
                    t = sh.t;
                    seg = s;
                }
            }
            if (seg < 0) return false;
            EntityId newPt = kInvalidId;
            bool ok = history_.executeMutation("add_point", "线上加点", {pid}, [&](PatternDocument& d) {
                auto* p = findPiecePtr(d, pid);
                if (!p) return false;
                newPt = addPointOnSegment(*p, seg, t, shiftDown, d.nextId);
                return newPt != kInvalidId;
            });
            if (ok) {
                selection_.clear();
                selection_.points.insert({pid, newPt});
                rebuildSpatialIndex();
                setStatus("已在轮廓线段上添加新控制点。");
            }
            return ok;
        }
        return false;
    }

    // ------------------------------------------------------------------
    // ToggleCurve
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::ToggleCurve) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind == HitKind::Point) {
            selection_.clear();
            selection_.points.insert({hit.pieceId, hit.entityId});
            return toggleCurveOnSelection();
        }
        return false;
    }

    // ------------------------------------------------------------------
    // ArcTool (2 clicks on same piece)
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::ArcTool) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind != HitKind::Point) return false;
        if (pendingDraftWorld_.empty() || pendingDraftPieceId_ != hit.pieceId) {
            pendingDraftPieceId_ = hit.pieceId;
            pendingDraftWorld_ = {hit.posWorld};
            preview_.hasRubberBand = true;
            preview_.rubberPoints = {hit.posWorld, worldPos};
            setStatus("请单击同一裁片的第二个点生成圆弧。");
            return true;
        }
        EntityId pid = pendingDraftPieceId_;
        Vec2 pAWorld = pendingDraftWorld_.front();
        Vec2 pBWorld = hit.posWorld;
        pendingDraftWorld_.clear();
        pendingDraftPieceId_ = kInvalidId;
        preview_.hasRubberBand = false;

        bool ok = history_.executeMutation("arc_tool", "生成圆弧", {pid}, [&](PatternDocument& d) {
            auto* p = findPiecePtr(d, pid);
            if (!p) return false;
            int idxA = findNearestPointIdx(*p, pAWorld);
            int idxB = findNearestPointIdx(*p, pBWorld);
            if (idxA < 0 || idxB < 0 || idxA == idxB) return false;
            double chord = (p->boundary[idxB].pos - p->boundary[idxA].pos).length();
            double bulgeH = std::max(8.0, std::min(45.0, chord * 0.16));
            return createArcBetweenPoints(*p, idxA, idxB, bulgeH, d.nextId, 6);
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus("已生成圆弧轮廓。");
        }
        return ok;
    }

    // ------------------------------------------------------------------
    // RoundCorner
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::RoundCorner) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind == HitKind::Point) {
            selection_.clear();
            selection_.points.insert({hit.pieceId, hit.entityId});
            return roundSelectedCorner(defaultFilletRadiusMm);
        }
        return false;
    }

    // ------------------------------------------------------------------
    // DeleteEntity
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::DeleteEntity) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterAll);
        if (hit.kind == HitKind::None) return false;
        selection_.clear();
        selection_.applyHit(hit, false, false);
        return deleteSelection(hit.kind == HitKind::Piece);
    }

    // ------------------------------------------------------------------
    // SeamAllowance / RemoveSeam / SwapSewCut
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::SeamAllowance) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        selection_.clear();
        if (hit.kind == HitKind::Segment) {
            const auto* pc = findPiecePtr(doc, hit.pieceId);
            if (shiftDown && seamRangePieceId_ == hit.pieceId && seamRangeSegA_ >= 0 && pc && !pc->boundary.empty()) {
                int n = static_cast<int>(pc->boundary.size());
                int cur = ((seamRangeSegA_ % n) + n) % n;
                int end = ((hit.index % n) + n) % n;
                for (int guard = 0; guard < n; ++guard) {
                    selection_.segments.insert({hit.pieceId, cur});
                    if (cur == end) break;
                    cur = (cur + 1) % n;
                }
                seamRangeSegA_ = end;
            } else {
                selection_.segments.insert({hit.pieceId, hit.index});
                seamRangePieceId_ = hit.pieceId;
                seamRangeSegA_ = hit.index;
            }
        } else {
            selection_.pieceIds.insert(hit.pieceId);
            seamRangePieceId_ = kInvalidId;
            seamRangeSegA_ = -1;
        }
        return applySeamAllowance(defaultSeamMm);
    }
    if (activeTool_ == ToolId::RemoveSeam) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPiece | FilterSegment);
        if (hit.pieceId == kInvalidId) return false;
        selection_.clear();
        selection_.pieceIds.insert(hit.pieceId);
        return removeSelectedSeam();
    }
    if (activeTool_ == ToolId::SwapSewCut) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPiece | FilterSegment);
        if (hit.pieceId == kInvalidId) return false;
        selection_.clear();
        selection_.pieceIds.insert(hit.pieceId);
        return swapSewCutOnSelection();
    }

    // ------------------------------------------------------------------
    // AddNotch / AddNotchOnPoint
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::AddNotch) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        EntityId pid = hit.pieceId;
        const auto* pc = findPiecePtr(doc, pid);
        if (!pc || pc->boundary.size() < 2) return false;
        const std::string pieceName = pc->name;
        double t = 0.5;
        int seg = findNearestSegment(*pc, worldPos, &t);
        if (hit.kind == HitKind::Segment) {
            int n = static_cast<int>(pc->boundary.size());
            if (n >= 2) {
                seg = ((hit.index % n) + n) % n;
                t = pointToSegment(worldPos,
                                   pc->transform.apply(pc->boundary[seg].pos),
                                   pc->transform.apply(pc->boundary[(seg + 1) % n].pos)).t;
            }
        }
        if (seg < 0) return false;
        t = clampDouble(t, 0.0, 1.0);
        const double segLenMm = std::max(1e-3, segmentArcLength(*pc, seg));
        const double distPrev = t * segLenMm;
        const double distNext = (1.0 - t) * segLenMm;
        const bool nearPrev = (distPrev < 0.05 || t <= 0.0005);
        const bool nearNext = (distNext < 0.05 || t >= 0.9995);
        const bool insertPt = (defaultNotchInsertPoint && !nearPrev && !nearNext);

        bool ok = history_.executeMutation(
            "add_notch",
            insertPt ? "加点并添加剪口" : "添加对位剪口",
            {pid},
            [&](PatternDocument& d) {
                auto* p = findPiecePtr(d, pid);
                if (!p || p->boundary.size() < 2) return false;
                const int n = static_cast<int>(p->boundary.size());
                const int nextIdx = (seg + 1) % n;
                if (insertPt) {
                    const bool isCurveSeg = p->boundary[seg].isCurve || p->boundary[nextIdx].isCurve;
                    if (addPointOnSegment(*p, seg, t, isCurveSeg, d.nextId) == kInvalidId) return false;
                    return addNotch(*p, seg + 1, 0.0, defaultNotchType, defaultNotchDepthMm, defaultNotchWidthMm, d.nextId) != kInvalidId;
                }
                if (nearNext) {
                    return addNotch(*p, nextIdx, 0.0, defaultNotchType, defaultNotchDepthMm, defaultNotchWidthMm, d.nextId) != kInvalidId;
                }
                if (nearPrev) {
                    return addNotch(*p, seg, 0.0, defaultNotchType, defaultNotchDepthMm, defaultNotchWidthMm, d.nextId) != kInvalidId;
                }
                return addNotch(*p, seg, t, defaultNotchType, defaultNotchDepthMm, defaultNotchWidthMm, d.nextId) != kInvalidId;
            });
        if (ok) {
            rebuildSpatialIndex();
            pendingNotchConfirm_ = {};
            pendingNotchConfirm_.active = true;
            pendingNotchConfirm_.isOnExistingPoint = (nearPrev || nearNext);
            pendingNotchConfirm_.pieceId = pid;
            pendingNotchConfirm_.pieceName = pieceName;
            pendingNotchConfirm_.origSegIdx = seg;
            pendingNotchConfirm_.origT = t;
            pendingNotchConfirm_.segLenMm = segLenMm;
            pendingNotchConfirm_.distFromPrevMm = distPrev;
            pendingNotchConfirm_.distToNextMm = distNext;
            pendingNotchConfirm_.pointInserted = insertPt;
            pendingNotchConfirm_.notchType = defaultNotchType;
            pendingNotchConfirm_.depthMm = defaultNotchDepthMm;
            pendingNotchConfirm_.widthMm = defaultNotchWidthMm;
            hasLastNotchStep_ = true;
            setStatus(insertPt ? "已在轮廓边生成点并添加剪口，请确认位置与类型。" : "已在轮廓边上添加剪口。");
        }
        return ok;
    }

    if (activeTool_ == ToolId::AddNotchOnPoint) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind != HitKind::Point) return false;
        EntityId pid = hit.pieceId;
        const auto* pc = findPiecePtr(doc, pid);
        if (!pc || pc->boundary.size() < 2) return false;
        const std::string pieceName = pc->name;
        const int seg = ((hit.index % static_cast<int>(pc->boundary.size())) + static_cast<int>(pc->boundary.size())) %
                        static_cast<int>(pc->boundary.size());
        const double segLenMm = std::max(1e-3, segmentArcLength(*pc, seg));
        bool ok = history_.executeMutation("add_notch_on_point", "点上加剪口", {pid}, [&](PatternDocument& d) {
            auto* p = findPiecePtr(d, pid);
            if (!p) return false;
            return addNotch(*p, seg, 0.0, defaultNotchType, defaultNotchDepthMm, defaultNotchWidthMm, d.nextId) != kInvalidId;
        });
        if (ok) {
            rebuildSpatialIndex();
            pendingNotchConfirm_ = {};
            pendingNotchConfirm_.active = true;
            pendingNotchConfirm_.isOnExistingPoint = true;
            pendingNotchConfirm_.pieceId = pid;
            pendingNotchConfirm_.pieceName = pieceName;
            pendingNotchConfirm_.origSegIdx = seg;
            pendingNotchConfirm_.origT = 0.0;
            pendingNotchConfirm_.segLenMm = segLenMm;
            pendingNotchConfirm_.distFromPrevMm = 0.0;
            pendingNotchConfirm_.distToNextMm = segLenMm;
            pendingNotchConfirm_.pointInserted = false;
            pendingNotchConfirm_.notchType = defaultNotchType;
            pendingNotchConfirm_.depthMm = defaultNotchDepthMm;
            pendingNotchConfirm_.widthMm = defaultNotchWidthMm;
            hasLastNotchStep_ = true;
            setStatus("已在控制点处添加剪口，请确认类型与尺寸。");
        }
        return ok;
    }

    // ------------------------------------------------------------------
    // DrillHole
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::DrillHole) {
        EntityId pid = findPieceContaining(doc, worldPos);
        if (pid == kInvalidId) {
            auto hit = spatial_.hitTest(doc, worldPos, r, FilterPiece);
            pid = hit.pieceId;
        }
        if (pid == kInvalidId) return false;
        bool ok = history_.executeMutation("drill_hole", "添加钻孔/钮位", {pid}, [&](PatternDocument& d) {
            auto* p = findPiecePtr(d, pid);
            if (!p) return false;
            Vec2 lp = p->transform.inverseApply(worldPos);
            return addDrillHole(*p, lp, defaultDrillRadiusMm, "钻孔", d.nextId) != kInvalidId;
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus("已添加钻孔定位点。");
        }
        return ok;
    }

    // ------------------------------------------------------------------
    // InternalLine (multi-point draft, finish on right click)
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::InternalLine) {
        if (pendingDraftPieceId_ == kInvalidId) {
            EntityId pid = findPieceContaining(doc, worldPos);
            if (pid == kInvalidId) {
                auto hit = spatial_.hitTest(doc, worldPos, r * 2.0, FilterPiece | FilterSegment);
                pid = hit.pieceId;
            }
            if (pid == kInvalidId) return false;
            pendingDraftPieceId_ = pid;
        }
        pendingDraftWorld_.push_back(worldPos);
        preview_.hasRubberBand = true;
        preview_.rubberPoints = pendingDraftWorld_;
        preview_.rubberPoints.push_back(worldPos);
        setStatus("已落点 " + std::to_string(pendingDraftWorld_.size()) + " 个，右键或回车完成内部线。");
        return true;
    }

    // ------------------------------------------------------------------
    // ParallelInternal
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::ParallelInternal) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        selection_.clear();
        selection_.segments.insert({hit.pieceId, hit.index});
        return createParallelInternalOnSelection(defaultParallelOffsetMm);
    }

    // ------------------------------------------------------------------
    // ExtendInternal
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::ExtendInternal) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterInternal | FilterDart);
        if (hit.kind != HitKind::Internal && hit.kind != HitKind::Dart) return false;
        selection_.clear();
        selection_.internals.insert({hit.pieceId, hit.entityId});
        return extendSelectedInternal();
    }

    // ------------------------------------------------------------------
    // InternalCircle
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::InternalCircle) {
        EntityId pid = findPieceContaining(doc, worldPos);
        if (pid == kInvalidId) return false;
        return createInternalCircleAt(pid, worldPos, defaultCircleRadiusMm);
    }

    // ------------------------------------------------------------------
    // DartTool (click dart to pick for transfer; click segment to create or transfer)
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::DartTool) {
        auto dartHit = spatial_.hitTest(doc, worldPos, r, FilterDart);
        if (pendingDartId_ == kInvalidId && dartHit.kind == HitKind::Dart) {
            pendingDartPieceId_ = dartHit.pieceId;
            pendingDartId_ = dartHit.entityId;
            selection_.clear();
            selection_.internals.insert({dartHit.pieceId, dartHit.entityId});
            setStatus("已选中省道，请单击目标轮廓边完成转省。");
            return true;
        }
        auto segHit = spatial_.hitTest(doc, worldPos, r, FilterSegment);
        if (segHit.kind == HitKind::Segment) {
            const auto* pc = findPiecePtr(doc, segHit.pieceId);
            if (!pc) return false;
            int n = static_cast<int>(pc->boundary.size());
            int seg = ((segHit.index % n) + n) % n;
            double t = pointToSegment(worldPos,
                                      pc->transform.apply(pc->boundary[seg].pos),
                                      pc->transform.apply(pc->boundary[(seg + 1) % n].pos)).t;
            if (pendingDartId_ != kInvalidId && pendingDartPieceId_ == segHit.pieceId) {
                EntityId pid = pendingDartPieceId_;
                EntityId did = pendingDartId_;
                pendingDartId_ = kInvalidId;
                pendingDartPieceId_ = kInvalidId;
                bool ok = history_.executeMutation("rotate_dart", "省道转移", {pid}, [&](PatternDocument& d) {
                    auto* p = findPiecePtr(d, pid);
                    if (!p) return false;
                    return rotateDart(*p, did, seg, t, d.nextId);
                });
                if (ok) {
                    rebuildSpatialIndex();
                    setStatus("已完成省道转移。");
                }
                return ok;
            } else {
                selection_.clear();
                selection_.segments.insert({segHit.pieceId, seg});
                return createDartOnSelection(defaultDartWidthMm, defaultDartDepthMm);
            }
        }
        return false;
    }

    // ------------------------------------------------------------------
    // TextTool
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::TextTool) {
        EntityId pid = findPieceContaining(doc, worldPos);
        if (pid == kInvalidId) return false;
        return addTextAt(pid, worldPos, "工艺备注", 12.0);
    }

    // ------------------------------------------------------------------
    // CutPiece (2 points, snapped onto piece boundary contour)
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::CutPiece) {
        auto snapOnPiece = [&](EntityId pid, Vec2 wp) -> Vec2 {
            const auto* pc = findPiecePtr(doc, pid);
            if (!pc || pc->boundary.size() < 2) return wp;
            double snapR = r * 2.5;
            int ptIdx = findNearestPointIdx(*pc, wp, snapR);
            if (ptIdx >= 0) return pc->transform.apply(pc->boundary[ptIdx].pos);
            double dist = 1e30;
            int s = findNearestSegment(*pc, wp, nullptr, &dist);
            if (s >= 0 && dist <= snapR) {
                int n = static_cast<int>(pc->boundary.size());
                return pointToSegment(wp,
                                      pc->transform.apply(pc->boundary[s].pos),
                                      pc->transform.apply(pc->boundary[(s + 1) % n].pos)).closest;
            }
            return wp;
        };

        if (pendingDraftWorld_.empty()) {
            EntityId pid = findPieceContaining(doc, worldPos);
            if (pid == kInvalidId) {
                auto hit = spatial_.hitTest(doc, worldPos, r * 2.5,
                                            FilterPoint | FilterCurvePoint | FilterCornerPoint | FilterSegment | FilterPiece);
                pid = hit.pieceId;
            }
            if (pid == kInvalidId && !selection_.pieceIds.empty()) {
                pid = *selection_.pieceIds.begin();
            }
            if (pid == kInvalidId) return false;
            Vec2 snapped1 = snapOnPiece(pid, worldPos);
            pendingDraftPieceId_ = pid;
            pendingDraftWorld_ = {snapped1};
            preview_.hasRubberBand = true;
            preview_.rubberPoints = {snapped1, snapped1};
            setStatus("请单击第二点确定剪开线（自动吸附轮廓）。");
            return true;
        }
        EntityId pid = pendingDraftPieceId_;
        Vec2 p1 = pendingDraftWorld_.front();
        Vec2 p2 = snapOnPiece(pid, worldPos);
        pendingDraftWorld_.clear();
        pendingDraftPieceId_ = kInvalidId;
        preview_.hasRubberBand = false;
        return cutPieceByTwoPoints(pid, p1, p2);
    }

    // ------------------------------------------------------------------
    // CutByInternal
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::CutByInternal) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterInternal);
        if (hit.kind != HitKind::Internal) return false;
        selection_.clear();
        selection_.internals.insert({hit.pieceId, hit.entityId});
        return cutSelectedPieceByInternal();
    }

    // ------------------------------------------------------------------
    // JoinPieces (click 2 segments)
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::JoinPieces) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        if (selection_.segments.size() >= 2) selection_.segments.clear();
        selection_.segments.insert({hit.pieceId, hit.index});
        if (selection_.segments.size() == 2) {
            return joinSelectedSegments();
        }
        setStatus("已选第 1 条拼合边，请单击另一裁片的待拼合边。");
        return true;
    }

    // ------------------------------------------------------------------
    // HalfFold / HalfUnfold
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::HalfFold) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        EntityId pid = hit.pieceId;
        int seg = hit.index;
        bool ok = history_.executeMutation("half_fold", "设为对称半片", {pid}, [&](PatternDocument& d) {
            auto* p = findPiecePtr(d, pid);
            if (!p) return false;
            return foldHalfPiece(*p, seg);
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus("已将裁片设为对折半片，可按 Shift+H 展开。");
        }
        return ok;
    }

    if (activeTool_ == ToolId::HalfUnfold) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPiece | FilterSegment);
        if (hit.pieceId == kInvalidId) return false;
        selection_.clear();
        selection_.pieceIds.insert(hit.pieceId);
        return unfoldSelectedHalfPiece();
    }

    // ------------------------------------------------------------------
    // BuildPiece
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::BuildPiece) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterInternal);
        if (hit.kind != HitKind::Internal) return false;
        selection_.clear();
        selection_.internals.insert({hit.pieceId, hit.entityId});
        return buildPieceFromSelectedInternal();
    }

    // ------------------------------------------------------------------
    // RotatePiece
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::RotatePiece) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPiece | FilterSegment);
        if (hit.pieceId == kInvalidId) return false;
        dragPieceId_ = hit.pieceId;
        selection_.clear();
        selection_.pieceIds.insert(hit.pieceId);
        history_.beginCoalesce("rotate_piece", "rotate_piece", "旋转裁片", {hit.pieceId});
        dragging_ = true;
        setStatus("拖动旋转裁片；或在底部输入旋转角度(°)。");
        return true;
    }

    // ------------------------------------------------------------------
    // AlignPoints
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::AlignPoints) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind != HitKind::Point) return false;
        selection_.points.insert({hit.pieceId, hit.entityId});
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;
        Vec2 refLocal = pc->transform.inverseApply(hit.posWorld);
        bool horiz = !shiftDown;
        auto pts = selection_.pointIdsForPiece(hit.pieceId);
        bool ok = history_.executeMutation("align_points", horiz ? "水平对齐控制点" : "垂直对齐控制点",
                                           {hit.pieceId}, [&](PatternDocument& d) {
            auto* p = findPiecePtr(d, hit.pieceId);
            if (!p) return false;
            return alignPoints(*p, pts, horiz, horiz ? refLocal.y : refLocal.x) > 0;
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus(horiz ? "已将选中点水平对齐。" : "已将选中点垂直对齐。");
        }
        return ok;
    }

    // ------------------------------------------------------------------
    // Grainline
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::Grainline) {
        EntityId pid = findPieceContaining(doc, worldPos);
        if (pid == kInvalidId) {
            auto hit = spatial_.hitTest(doc, worldPos, r, FilterPiece | FilterGrainline);
            pid = hit.pieceId;
        }
        if (pid == kInvalidId) return false;
        dragPieceId_ = pid;
        dragging_ = true;
        preview_.hasRubberBand = true;
        preview_.rubberPoints = {worldPos, worldPos};
        setStatus("拖动绘制布纹线方向，松开完成。");
        return true;
    }

    // ------------------------------------------------------------------
    // MeasureDistance
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::MeasureDistance) {
        dragging_ = true;
        preview_.hasMeasureLine = true;
        preview_.measureA = worldPos;
        preview_.measureB = worldPos;
        preview_.measureLabel = "0.00 mm";
        return true;
    }

    // ------------------------------------------------------------------
    // CompareSegments
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::CompareSegments) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        if (selection_.segments.size() >= 2) selection_.segments.clear();
        selection_.segments.insert({hit.pieceId, hit.index});
        if (selection_.segments.size() == 2) {
            return compareSelectedSegments();
        }
        setStatus("已选第 1 条比对边，请单击第 2 条轮廓边。");
        return true;
    }

    // ------------------------------------------------------------------
    // WalkPiece (Empirical Optitex PDS 19 Click-to-Walk):
    //   Click 1: Moving Piece (RED DOT anchor)
    //   Click 2: Stationary Piece (snap edge-to-edge, RED DOT, hover MUST NOT move piece!)
    //   Click 3+: Left-click along Stationary Piece contour to walk (BIG RED X!)
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::WalkPiece) {
        if (walkHasStartArc_ && walkStatPieceId_ != kInvalidId && walkMovePieceId_ != kInvalidId) {
            const auto* statP = findPiecePtr(doc, walkStatPieceId_);
            if (statP) {
                auto proj = projectPointOntoPieceContour(*statP, worldPos, true);
                if (proj.valid && proj.totalArcMm > 1e-6) {
                    double step = proj.arcMm - walkLastProjArcS_;
                    double half = proj.totalArcMm * 0.5;
                    while (step > half) step -= proj.totalArcMm;
                    while (step < -half) step += proj.totalArcMm;
                    walkDeltaArc_ += step;
                    walkLastProjArcS_ = proj.arcMm;
                    walkHasMoved_ = true;
                    preview_.walkShowRedX = true;
                    updateWalkPreview();
                    return true;
                }
            }
            return false;
        }

        auto hit = spatial_.hitTest(doc, worldPos, r * 1.6,
                                    FilterPoint | FilterCurvePoint | FilterCornerPoint |
                                    FilterNotch | FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;

        auto sample = projectPointOntoPieceContour(*pc, worldPos, true);
        if (!sample.valid) return false;

        if (walkMovePieceId_ == kInvalidId) {
            // Click 1: pick Moving Piece (移动纸样) & set pick-1 RED DOT anchor marker
            walkMovePieceId_ = pc->id;
            walkStartArcW_ = sample.arcMm;
            walkMoveSeg_ = sample.segIdx;
            walkContactSegW_ = sample.segIdx;
            walkContactTW_ = sample.segT;
            walkHasStartArc_ = false;
            walkHasMoved_ = false;
            preview_.hasWalkPick1 = true;
            preview_.walkShowRedX = false;
            preview_.walkPick1PieceId = pc->id;
            preview_.walkPick1PosWorld = sample.posWorld;
            setStatus("选择点或剪口给固定纸样行走");
            return true;
        }

        if (pc->id == walkMovePieceId_) {
            // Re-picking start point on the same moving piece
            walkStartArcW_ = sample.arcMm;
            walkMoveSeg_ = sample.segIdx;
            walkContactSegW_ = sample.segIdx;
            walkContactTW_ = sample.segT;
            preview_.hasWalkPick1 = true;
            preview_.walkShowRedX = false;
            preview_.walkPick1PieceId = pc->id;
            preview_.walkPick1PosWorld = sample.posWorld;
            setStatus("选择点或剪口给固定纸样行走");
            return true;
        }

        // Click 2: pick Stationary Piece (固定纸样) & snap edge-to-edge immediately (RED DOT, walkDelta=0)
        walkStatPieceId_ = pc->id;
        walkStartArcS_ = sample.arcMm;
        walkLastProjArcS_ = sample.arcMm;
        walkDeltaArc_ = 0.0;
        walkExtraPivotRad_ = 0.0;
        walkHasMoved_ = false;
        walkStatSeg_ = sample.segIdx;
        walkContactSegS_ = sample.segIdx;
        walkContactTS_ = sample.segT;
        walkHasStartArc_ = true;
        walkDragScrubbing_ = false;
        preview_.hasWalkPick1 = false;
        preview_.walkShowRedX = false;
        clearHoverPreview();
        updateWalkPreview();
        return true;
    }

    // ------------------------------------------------------------------
    // Round 5 canvas handlers: CreatePleat, PleatLine, AddFullness, CloseDart, HalfClose, ConvertInternalToSeam, MirrorInternals
    // ------------------------------------------------------------------
    if (activeTool_ == ToolId::CreatePleat) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;
        int seg = (hit.kind == HitKind::Segment) ? hit.index : findNearestSegment(*pc, worldPos);
        if (seg < 0) return false;
        selection_.clear();
        selection_.segments.insert({pc->id, seg});
        return createPleatOnSelection(defaultPleatDepthMm, shiftDown);
    }

    if (activeTool_ == ToolId::PleatLine) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;
        int seg = (hit.kind == HitKind::Segment) ? hit.index : findNearestSegment(*pc, worldPos);
        if (seg < 0) return false;
        selection_.clear();
        selection_.segments.insert({pc->id, seg});
        return addPleatLineOnSelection();
    }

    if (activeTool_ == ToolId::AddFullness) {
        if (pendingDraftWorld_.empty()) {
            EntityId pid = findPieceContaining(doc, worldPos);
            if (pid == kInvalidId) {
                auto hit = spatial_.hitTest(doc, worldPos, r * 2.0, FilterSegment | FilterPiece);
                pid = hit.pieceId;
            }
            if (pid == kInvalidId) return false;
            pendingDraftPieceId_ = pid;
            pendingDraftWorld_ = {worldPos};
            preview_.hasRubberBand = true;
            preview_.rubberPoints = {worldPos, worldPos};
            setStatus("剪开加容位：请单击第二点确定剪开展开线。");
            return true;
        }
        EntityId pid = pendingDraftPieceId_;
        Vec2 p1 = pendingDraftWorld_.front();
        pendingDraftWorld_.clear();
        pendingDraftPieceId_ = kInvalidId;
        preview_.hasRubberBand = false;
        return addFullnessSlash(pid, p1, worldPos, defaultFullnessSpreadMm);
    }

    if (activeTool_ == ToolId::CloseDart) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.5, FilterDart | FilterInternal);
        if (hit.kind != HitKind::Dart && hit.kind != HitKind::Internal) return false;
        selection_.clear();
        selection_.internals.insert({hit.pieceId, hit.entityId});
        return closeSelectedDart();
    }

    if (activeTool_ == ToolId::HalfClose) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        selection_.clear();
        selection_.segments.insert({hit.pieceId, hit.index});
        return closeSelectedHalfPiece();
    }

    if (activeTool_ == ToolId::ConvertInternalToSeam) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.5, FilterInternal | FilterDart);
        if (hit.kind != HitKind::Internal && hit.kind != HitKind::Dart) return false;
        selection_.clear();
        selection_.internals.insert({hit.pieceId, hit.entityId});
        return convertSelectedInternalToSeam();
    }

    if (activeTool_ == ToolId::MirrorInternals) {
        auto hit = spatial_.hitTest(doc, worldPos, r, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        selection_.clear();
        selection_.segments.insert({hit.pieceId, hit.index});
        return mirrorSelectedInternals();
    }

    // =========================================================================
    // Tier 2 Full 2D Industrial CAD Tool Canvas Handlers (Tools 48..75)
    // =========================================================================

    // 48. SeamCornerTool (Alt+S)
    if (activeTool_ == ToolId::SeamCornerTool) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4,
                                    FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind != HitKind::Point) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc || hit.index < 0 || hit.index >= static_cast<int>(pc->boundary.size())) return false;
        selection_.clear();
        selection_.points.insert({hit.pieceId, hit.entityId});
        CornerType targetType = defaultCornerType;
        if (shiftDown) {
            int nextVal = (static_cast<int>(pc->boundary[hit.index].cornerType) + 1) % 13;
            targetType = static_cast<CornerType>(nextVal);
            defaultCornerType = targetType;
        }
        return applySeamCorner(targetType, defaultSeamCornerParamMm);
    }

    // 49. MatchSeam
    if (activeTool_ == ToolId::MatchSeam) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        if (pendingMatchSeamPieceId_ == kInvalidId) {
            pendingMatchSeamPieceId_ = hit.pieceId;
            pendingMatchSeamSegIdx_ = (hit.kind == HitKind::Segment) ? hit.index : -1;
            const auto* pc = findPiecePtr(doc, hit.pieceId);
            double w = (pc && !pc->boundary.empty())
                           ? ((pendingMatchSeamSegIdx_ >= 0 && pendingMatchSeamSegIdx_ < static_cast<int>(pc->boundary.size()))
                                  ? pc->boundary[pendingMatchSeamSegIdx_].seamAllowance
                                  : pc->boundary[0].seamAllowance)
                           : 0.0;
            setStatus("已拾取源缝份 (" + formatMm(w) + " mm)，请单击目标边或目标裁片以匹配复制缝份。");
            return true;
        }
        EntityId srcPid = pendingMatchSeamPieceId_;
        int srcSeg = pendingMatchSeamSegIdx_;
        pendingMatchSeamPieceId_ = kInvalidId;
        pendingMatchSeamSegIdx_ = -1;
        if (srcSeg >= 0 && hit.kind == HitKind::Segment) {
            return copySeamBetweenSegments(srcPid, srcSeg, hit.pieceId, hit.index);
        }
        return matchSeamBetweenPieces(srcPid, hit.pieceId);
    }

    // 50. DartPivot (Shift+D): Click 1 = pivot point (or existing dart), Click 2 = target segment
    if (activeTool_ == ToolId::DartPivot) {
        if (pendingDraftWorld_.empty() && pendingPivotDartId_ == kInvalidId) {
            // Check if clicking an existing dart for rigid rotation
            auto dHit = spatial_.hitTest(doc, worldPos, r * 1.5, FilterDart | FilterInternal);
            if (dHit.pieceId != kInvalidId && (dHit.kind == HitKind::Dart || dHit.kind == HitKind::Internal)) {
                if (const auto* pc = findPiecePtr(doc, dHit.pieceId)) {
                    for (const auto& ds : pc->darts) {
                        if (ds.internalId == dHit.entityId || ds.id == dHit.entityId) {
                            pendingPivotDartPieceId_ = pc->id;
                            pendingPivotDartId_ = ds.id;
                            Vec2 apexW = pc->transform.apply(ds.apexLocal);
                            pendingDraftPieceId_ = pc->id;
                            pendingDraftWorld_ = {apexW};
                            preview_.hasRubberBand = true;
                            preview_.rubberPoints = {apexW, worldPos};
                            setStatus("已选中刚体省道，请单击目标轮廓边完成刚体转省。");
                            return true;
                        }
                    }
                }
            }
            EntityId pid = findPieceContaining(doc, worldPos);
            if (pid == kInvalidId) {
                auto hit = spatial_.hitTest(doc, worldPos, r * 2.0, FilterPiece | FilterSegment);
                pid = hit.pieceId;
            }
            if (pid == kInvalidId) return false;
            pendingDraftPieceId_ = pid;
            pendingDraftWorld_ = {worldPos};
            preview_.hasRubberBand = true;
            preview_.rubberPoints = {worldPos, worldPos};
            setStatus("已设省尖枢轴点，请单击目标轮廓边以枢轴张开建省。");
            return true;
        }
        auto segHit = spatial_.hitTest(doc, worldPos, r * 1.6, FilterSegment);
        if (segHit.kind != HitKind::Segment || segHit.pieceId != pendingDraftPieceId_) {
            setStatus("请单击同一裁片的轮廓边作为目标省口边。");
            return false;
        }
        const auto* pc = findPiecePtr(doc, segHit.pieceId);
        if (!pc || pc->boundary.size() < 2) return false;
        int n = static_cast<int>(pc->boundary.size());
        int seg = ((segHit.index % n) + n) % n;
        double t = pointToSegment(worldPos,
                                  pc->transform.apply(pc->boundary[seg].pos),
                                  pc->transform.apply(pc->boundary[(seg + 1) % n].pos)).t;
        EntityId pid = pendingDraftPieceId_;
        EntityId rigidDartId = pendingPivotDartId_;
        Vec2 pivotW = pendingDraftWorld_.front();
        pendingDraftWorld_.clear();
        pendingDraftPieceId_ = kInvalidId;
        pendingPivotDartPieceId_ = kInvalidId;
        pendingPivotDartId_ = kInvalidId;
        preview_.hasRubberBand = false;
        if (rigidDartId != kInvalidId) {
            return rotateDartRigidOnPiece(pid, rigidDartId, seg, t, defaultDartFoldDir);
        }
        return createDartByPivotAt(pid, pivotW, seg, t, defaultDartOpenAngleDeg);
    }

    // 51. DartMulti
    if (activeTool_ == ToolId::DartMulti) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;
        int seg = (hit.kind == HitKind::Segment) ? hit.index : findNearestSegment(*pc, worldPos);
        if (seg < 0) return false;
        selection_.clear();
        selection_.segments.insert({pc->id, seg});
        return createMultipleDartsOnSelection(defaultMultiDartCount, defaultDartWidthMm,
                                              defaultDartDepthMm, defaultDartFoldDir);
    }

    // 52. DartFan (Click 1 = hinge, Click 2..N = slash targets, Right-click/Enter finishes)
    if (activeTool_ == ToolId::DartFan) {
        if (pendingDraftWorld_.empty()) {
            EntityId pid = findPieceContaining(doc, worldPos);
            if (pid == kInvalidId) {
                auto hit = spatial_.hitTest(doc, worldPos, r * 2.0, FilterPiece | FilterSegment);
                pid = hit.pieceId;
            }
            if (pid == kInvalidId) return false;
            pendingDraftPieceId_ = pid;
            pendingDraftWorld_.push_back(worldPos);
            preview_.hasRubberBand = true;
            preview_.rubberPoints = {worldPos, worldPos};
            setStatus("扇形展省：已设铰链点，请依次单击展省剪开目标点，右键/回车执行展省。");
            return true;
        }
        pendingDraftWorld_.push_back(worldPos);
        preview_.hasRubberBand = true;
        preview_.rubberPoints.clear();
        const Vec2 hinge = pendingDraftWorld_.front();
        for (size_t i = 1; i < pendingDraftWorld_.size(); ++i) {
            preview_.rubberPoints.push_back(hinge);
            preview_.rubberPoints.push_back(pendingDraftWorld_[i]);
        }
        setStatus("扇形展省：已添加 " + std::to_string(pendingDraftWorld_.size() - 1) +
                  " 条展省射线，可继续点选或右键/回车完成。");
        return true;
    }

    // 53. PleatMulti
    if (activeTool_ == ToolId::PleatMulti) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;
        int seg = (hit.kind == HitKind::Segment) ? hit.index : findNearestSegment(*pc, worldPos);
        if (seg < 0) return false;
        selection_.clear();
        selection_.segments.insert({pc->id, seg});
        return createMultiplePleatsOnSelection(defaultMultiPleatCount, defaultPleatKind,
                                               defaultPleatDepthMm, defaultPleatSpacingMm,
                                               defaultPleatFoldRight);
    }

    // 54. PleatToggle (Alt+L)
    if (activeTool_ == ToolId::PleatToggle) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.5, FilterInternal | FilterPiece | FilterSegment);
        if (hit.pieceId == kInvalidId) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc || pc->pleats.empty()) {
            setStatus("该裁片暂无可切换开/闭状态的褶皱。");
            return false;
        }
        selection_.clear();
        selection_.pieceIds.insert(pc->id);
        EntityId bestPleatId = pc->pleats.front().id;
        double bestDist = 1e30;
        Vec2 lp = pc->transform.inverseApply(worldPos);
        for (const auto& pl : pc->pleats) {
            double d = (pl.topAnchorLocal - lp).length();
            if (d < bestDist) {
                bestDist = d;
                bestPleatId = pl.id;
            }
        }
        return toggleSelectedPleat(bestPleatId);
    }

    // 55. NotchAlongSeg (Ctrl+Shift+N)
    if (activeTool_ == ToolId::NotchAlongSeg) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;
        int seg = (hit.kind == HitKind::Segment) ? hit.index : findNearestSegment(*pc, worldPos);
        if (seg < 0) return false;
        selection_.clear();
        selection_.segments.insert({pc->id, seg});
        return addNotchesAlongSelectedSegment(defaultNotchAlongCount, defaultNotchType,
                                              defaultNotchDepthMm, defaultNotchWidthMm,
                                              defaultAlongStartMarginMm, defaultAlongEndMarginMm);
    }

    // 56. ButtonAlongSeg
    if (activeTool_ == ToolId::ButtonAlongSeg) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment | FilterPiece);
        if (hit.pieceId == kInvalidId) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;
        int seg = (hit.kind == HitKind::Segment) ? hit.index : findNearestSegment(*pc, worldPos);
        if (seg < 0) return false;
        selection_.clear();
        selection_.segments.insert({pc->id, seg});
        return addButtonsAlongSelectedSegment(defaultButtonAlongCount, defaultDrillRadiusMm,
                                              defaultButtonInsetMm, defaultAlongStartMarginMm,
                                              defaultAlongEndMarginMm);
    }

    // 57. TracePiece (Ctrl+B): click boundary segments to build chain, right-click/Enter builds piece
    if (activeTool_ == ToolId::TracePiece) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.5, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc || pc->boundary.size() < 2) return false;
        int n = static_cast<int>(pc->boundary.size());
        int seg = ((hit.index % n) + n) % n;
        pendingTraceChain_.push_back({pc->id, seg, shiftDown});
        preview_.hasRubberBand = true;
        preview_.rubberPoints.clear();
        for (const auto& st : pendingTraceChain_) {
            if (const auto* tp = findPiecePtr(doc, st.pieceId); tp && tp->boundary.size() >= 2) {
                int tn = static_cast<int>(tp->boundary.size());
                int ts = ((st.segIdx % tn) + tn) % tn;
                Vec2 a = tp->transform.apply(tp->boundary[ts].pos);
                Vec2 b = tp->transform.apply(tp->boundary[(ts + 1) % tn].pos);
                if (st.reverse) std::swap(a, b);
                if (preview_.rubberPoints.empty() || (preview_.rubberPoints.back() - a).length() > 1e-3) {
                    preview_.rubberPoints.push_back(a);
                }
                preview_.rubberPoints.push_back(b);
            }
        }
        setStatus("描绘边界建片：已拾取 " + std::to_string(pendingTraceChain_.size()) +
                  " 段边界，右键/回车提取独立新裁片。");
        return true;
    }

    // 58. FoldPiece (Alt+F): 2-click fold line on piece
    if (activeTool_ == ToolId::FoldPiece) {
        if (pendingDraftWorld_.empty()) {
            EntityId pid = findPieceContaining(doc, worldPos);
            if (pid == kInvalidId) {
                auto hit = spatial_.hitTest(doc, worldPos, r * 2.0, FilterPiece | FilterSegment);
                pid = hit.pieceId;
            }
            if (pid == kInvalidId) return false;
            pendingDraftPieceId_ = pid;
            pendingDraftWorld_ = {worldPos};
            preview_.hasRubberBand = true;
            preview_.rubberPoints = {worldPos, worldPos};
            setStatus("纸样对折：请单击折线终点（按住 Shift 切换保留侧）。");
            return true;
        }
        EntityId pid = pendingDraftPieceId_;
        Vec2 p1 = pendingDraftWorld_.front();
        pendingDraftWorld_.clear();
        pendingDraftPieceId_ = kInvalidId;
        preview_.hasRubberBand = false;
        return foldPieceAlongTwoPoints(pid, p1, worldPos, !shiftDown);
    }

    // 59. TrimInternal (Shift+E): click internal to trim at boundary; Shift+click 2 open internals to join
    if (activeTool_ == ToolId::TrimInternal) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.5, FilterInternal | FilterDart);
        if (hit.kind != HitKind::Internal && hit.kind != HitKind::Dart) return false;
        if (shiftDown) {
            selection_.internals.insert({hit.pieceId, hit.entityId});
            if (selection_.internals.size() >= 2) {
                return joinSelectedOpenInternals(5.0);
            }
            setStatus("已选第 1 条开放内部线，Shift+单击第 2 条以首尾连接。");
            return true;
        }
        selection_.clear();
        selection_.internals.insert({hit.pieceId, hit.entityId});
        return trimSelectedInternal();
    }

    // 60. ScalePiece
    if (activeTool_ == ToolId::ScalePiece) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterPiece | FilterSegment);
        if (hit.pieceId == kInvalidId) return false;
        selection_.clear();
        selection_.pieceIds.insert(hit.pieceId);
        return scaleSelectedPieces(defaultScaleXPercent, defaultScaleYPercent, true, true);
    }

    // 61. WalkSegments (Alt+Shift+W): multi-segment continuous walk
    if (activeTool_ == ToolId::WalkSegments) {
        if (multiWalkPhase_ == 2 && !multiWalkStatChain_.empty() && !multiWalkMoveChain_.empty()) {
            // Project click onto stationary chain polyline to compute new walkedArcMm
            auto res0 = computeMultiSegmentWalkPose(doc, multiWalkStatChain_, multiWalkMoveChain_,
                                                    multiWalkArcMm_, walkClockwise_,
                                                    walkOpts_.ratioMoving, walkOpts_.ratioStationary, true);
            if (res0.valid && res0.stationaryChainWorld.size() >= 2) {
                double bestDist = 1e30;
                double bestArc = multiWalkArcMm_;
                double accum = 0.0;
                for (size_t i = 0; i + 1 < res0.stationaryChainWorld.size(); ++i) {
                    Vec2 a = res0.stationaryChainWorld[i];
                    Vec2 b = res0.stationaryChainWorld[i + 1];
                    auto sh = pointToSegment(worldPos, a, b);
                    double segLen = (b - a).length();
                    if (sh.dist < bestDist) {
                        bestDist = sh.dist;
                        bestArc = accum + sh.t * segLen;
                    }
                    accum += segLen;
                }
                multiWalkArcMm_ = bestArc;
                updateMultiWalkPreview();
                return true;
            }
            return false;
        }

        auto hit = spatial_.hitTest(doc, worldPos, r * 1.6, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        SegmentTarget target{hit.pieceId, hit.index, false};

        if (multiWalkPhase_ == 0) {
            // If clicking a different piece without Shift when moving chain already has segments -> auto advance to phase 1!
            if (!multiWalkMoveChain_.empty() && !shiftDown &&
                multiWalkMoveChain_.front().pieceId != hit.pieceId) {
                multiWalkPhase_ = 1;
            } else {
                multiWalkMoveChain_.push_back(target);
                setStatus("多段步行：已选移动链 " + std::to_string(multiWalkMoveChain_.size()) +
                          " 段，继续点选同片邻边或直接单击固定片边开始步行（右键确认链）。");
                return true;
            }
        }
        if (multiWalkPhase_ == 1) {
            multiWalkStatChain_.push_back(target);
            multiWalkArcMm_ = 0.0;
            updateMultiWalkPreview();
            if (!shiftDown) {
                multiWalkPhase_ = 2;
            }
            return true;
        }
        return false;
    }

    // 62. EqualSegments (Alt+E): click 2+ segments to create & solve equal-segment constraint
    if (activeTool_ == ToolId::EqualSegments) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        SegmentTarget tgt{hit.pieceId, hit.index, false};
        bool dup = false;
        for (const auto& s : pendingConstraintSegs_) {
            if (s.pieceId == tgt.pieceId && s.segIdx == tgt.segIdx) { dup = true; break; }
        }
        if (!dup) pendingConstraintSegs_.push_back(tgt);
        selection_.segments.insert({hit.pieceId, hit.index});
        if (!shiftDown && pendingConstraintSegs_.size() >= 2) {
            auto segs = pendingConstraintSegs_;
            pendingConstraintSegs_.clear();
            return addEqualSegmentsConstraint(segs);
        }
        setStatus("相等线段约束：已选 " + std::to_string(pendingConstraintSegs_.size()) +
                  " 条边，单击下一条边建立约束（按住 Shift 可多选后右键完成）。");
        return true;
    }

    // 63. PointConnection (Alt+C): click 2 boundary points on pieces to create & solve connection constraint
    if (activeTool_ == ToolId::PointConnection) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.5,
                                    FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind != HitKind::Point) return false;
        if (pendingConnPieceA_ == kInvalidId) {
            pendingConnPieceA_ = hit.pieceId;
            pendingConnPtA_ = hit.entityId;
            selection_.clear();
            selection_.points.insert({hit.pieceId, hit.entityId});
            setStatus("跨片点连接：已选点 A，请单击另一裁片的轮廓顶点 B。");
            return true;
        }
        EntityId pA = pendingConnPieceA_;
        EntityId ptA = pendingConnPtA_;
        pendingConnPieceA_ = kInvalidId;
        pendingConnPtA_ = kInvalidId;
        return addPointConnection(pA, ptA, hit.pieceId, hit.entityId);
    }

    // 64. SegmentLength: click segment -> select & show current length; applyNumericInput changes exact length
    if (activeTool_ == ToolId::SegmentLength) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment);
        if (hit.kind != HitKind::Segment) return false;
        const auto* pc = findPiecePtr(doc, hit.pieceId);
        if (!pc) return false;
        selection_.clear();
        selection_.segments.insert({hit.pieceId, hit.index});
        double curLen = segmentArcLength(*pc, hit.index);
        defaultTargetSegLengthMm = curLen;
        setStatus("精确改段长：当前边长 " + formatMm(curLen) + " mm，请在底部输入目标长度(mm)后回车。");
        return true;
    }

    // 65. TrackLineTool (Alt+T)
    if (activeTool_ == ToolId::TrackLineTool) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterPiece | FilterSegment);
        if (hit.pieceId == kInvalidId) return false;
        selection_.clear();
        selection_.pieceIds.insert(hit.pieceId);
        if (shiftDown) {
            return clearTrackLinesOnSelection();
        }
        return saveTrackLineOnSelection();
    }

    // 66. ChamferCorner
    if (activeTool_ == ToolId::ChamferCorner) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4,
                                    FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind != HitKind::Point) return false;
        selection_.clear();
        selection_.points.insert({hit.pieceId, hit.entityId});
        return chamferSelectedCorner(defaultChamferDistMm);
    }

    // 67. SubsegmentMove: click start point, click end point, then drag (Shift=rotate)
    if (activeTool_ == ToolId::SubsegmentMove) {
        if (subsegPieceId_ != kInvalidId && subsegStartIdx_ >= 0 && subsegEndIdx_ >= 0) {
            if (const auto* pc = findPiecePtr(doc, subsegPieceId_); pc && !pc->locked) {
                history_.beginCoalesce("subseg_move", "subsegment_move",
                                       shiftDown ? "旋转轮廓子段" : "平移轮廓子段", {subsegPieceId_});
                dragging_ = true;
                dragPieceId_ = subsegPieceId_;
                dragShift_ = shiftDown;
                setStatus(shiftDown ? "拖动绕子段中点旋转，松开完成。" : "拖动整体平移选中子段，松开完成。");
                return true;
            }
            return false;
        }
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.5,
                                    FilterPoint | FilterCurvePoint | FilterCornerPoint);
        if (hit.kind != HitKind::Point) return false;
        if (subsegPieceId_ == kInvalidId || subsegPieceId_ != hit.pieceId || subsegStartIdx_ < 0) {
            subsegPieceId_ = hit.pieceId;
            subsegStartIdx_ = hit.index;
            subsegEndIdx_ = -1;
            selection_.clear();
            selection_.points.insert({hit.pieceId, hit.entityId});
            setStatus("子段平移/旋转：已选起点，请单击同一裁片的子段终点。");
            return true;
        }
        subsegEndIdx_ = hit.index;
        if (const auto* pc = findPiecePtr(doc, subsegPieceId_); pc && !pc->boundary.empty()) {
            int n = static_cast<int>(pc->boundary.size());
            int cur = ((subsegStartIdx_ % n) + n) % n;
            int end = ((subsegEndIdx_ % n) + n) % n;
            selection_.points.clear();
            for (int guard = 0; guard < n; ++guard) {
                selection_.points.insert({pc->id, pc->boundary[cur].id});
                if (cur == end) break;
                cur = (cur + 1) % n;
            }
        }
        setStatus("子段范围已确定，按住拖动平移(Shift+拖动旋转)或底部输入 ΔX/ΔY，右键重置。");
        return true;
    }

    // 68..72 Parametric Block Primitives (click canvas to place at cursor)
    if (activeTool_ == ToolId::NewPolygonPiece) {
        return addNewPolygonPiece("多边形裁片", defaultPolygonSides, defaultPolygonRadiusMm,
                                  "主布", defaultSeamMm, worldPos);
    }
    if (activeTool_ == ToolId::NewSectorPiece) {
        return addNewSectorPiece("扇形裁片", defaultSectorInnerRadiusMm, defaultSectorOuterRadiusMm,
                                 defaultSectorSweepDeg, "主布", defaultSeamMm, worldPos);
    }
    if (activeTool_ == ToolId::NewArcPiece) {
        return addNewArcPiece("弧形裁片", defaultArcBandWidthMm, defaultArcTopLenMm,
                              defaultArcBottomLenMm, "主布", defaultSeamMm, worldPos);
    }
    if (activeTool_ == ToolId::NewSpiralPiece) {
        return addNewSpiralPiece("螺旋裁片", defaultSpiralTurns, defaultSpiralInnerRadiusMm,
                                 defaultSpiralBandWidthMm, "主布", defaultSeamMm, worldPos);
    }
    if (activeTool_ == ToolId::GussetTool) {
        return addNewGussetPiece(defaultGussetWidthMm, defaultGussetLengthMm,
                                 defaultGussetTopCurveMm, "主布", worldPos);
    }

    // 73. AlignByLine (Shift+G): 2 clicks define reference line, projects selected points onto it
    if (activeTool_ == ToolId::AlignByLine) {
        if (pendingDraftWorld_.empty()) {
            pendingDraftWorld_ = {worldPos};
            preview_.hasRubberBand = true;
            preview_.rubberPoints = {worldPos, worldPos};
            setStatus("沿参考线对齐：已设参考线起点，请单击终点以对齐所选控制点。");
            return true;
        }
        Vec2 lineA = pendingDraftWorld_.front();
        pendingDraftWorld_.clear();
        preview_.hasRubberBand = false;
        return alignSelectedPointsByLine(lineA, worldPos);
    }

    // 74. SelectSegment
    if (activeTool_ == ToolId::SelectSegment) {
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, FilterSegment);
        if (hit.kind == HitKind::Segment) {
            selection_.applyHit(hit, shiftDown, ctrlDown);
            setStatus("已选线段共 " + std::to_string(selection_.segments.size()) + " 条。");
            return true;
        }
        isMarquee_ = true;
        dragging_ = true;
        preview_.hasMarquee = true;
        preview_.marqueeRect = {worldPos.x, worldPos.y, worldPos.x, worldPos.y};
        preview_.marqueeCrossing = false;
        return true;
    }

    // 75. SelectInternal (Shift+I)
    if (activeTool_ == ToolId::SelectInternal) {
        uint32_t intMask = FilterInternal | FilterDart | FilterNotch | FilterDrillHole | FilterText | FilterGrainline;
        auto hit = spatial_.hitTest(doc, worldPos, r * 1.4, intMask);
        if (hit.kind != HitKind::None) {
            selection_.applyHit(hit, shiftDown, ctrlDown);
            setStatus("已选内部图元共 " + std::to_string(selection_.totalCount()) + " 项。");
            return true;
        }
        isMarquee_ = true;
        dragging_ = true;
        preview_.hasMarquee = true;
        preview_.marqueeRect = {worldPos.x, worldPos.y, worldPos.x, worldPos.y};
        preview_.marqueeCrossing = false;
        return true;
    }

    return false;
}

bool ToolManager::onMouseMove(Vec2 worldPos, double hitRadiusMm, bool /*shiftDown*/, bool /*ctrlDown*/) {
    // Live rubber-band update for drafting tools
    if ((activeTool_ == ToolId::InternalLine || activeTool_ == ToolId::CutPiece ||
         activeTool_ == ToolId::ArcTool || activeTool_ == ToolId::AddFullness ||
         activeTool_ == ToolId::DartPivot || activeTool_ == ToolId::FoldPiece ||
         activeTool_ == ToolId::AlignByLine) &&
        !pendingDraftWorld_.empty() && !dragging_ && !clickMoveActive_) {
        updateHoverPreview(worldPos, hitRadiusMm);
        Vec2 endPt = (activeTool_ == ToolId::CutPiece && preview_.hasHover) ? preview_.hoverPosWorld : worldPos;
        preview_.hasRubberBand = true;
        preview_.rubberPoints = pendingDraftWorld_;
        preview_.rubberPoints.push_back(endPt);
        return true;
    }

    // CRITICAL (Empirical Optitex PDS 19 Click-to-Walk):
    // Hovering without clicking MUST NOT move the walking piece!
    if (activeTool_ == ToolId::WalkPiece && walkHasStartArc_ &&
        walkStatPieceId_ != kInvalidId && walkMovePieceId_ != kInvalidId && !dragging_) {
        updateHoverPreview(worldPos, hitRadiusMm);
        return false;
    }

    if (!dragging_ && !clickMoveActive_) {
        updateHoverPreview(worldPos, hitRadiusMm);
        return true;
    }

    if (isMarquee_) {
        preview_.hasMarquee = true;
        preview_.marqueeRect = {
            std::min(dragStartWorld_.x, worldPos.x),
            std::min(dragStartWorld_.y, worldPos.y),
            std::max(dragStartWorld_.x, worldPos.x),
            std::max(dragStartWorld_.y, worldPos.y)
        };
        preview_.marqueeCrossing = (worldPos.x < dragStartWorld_.x);
        dragLastWorld_ = worldPos;
        return true;
    }

    Vec2 stepWorld = worldPos - dragLastWorld_;
    if (stepWorld.lengthSq() < 1e-8) return false;
    dragMoved_ = true;

    auto updateMoveHud = [&]() {
        Vec2 tot = worldPos - clickMoveOriginWorld_;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "ΔX %+.1f  ΔY %+.1f  L %.1f mm",
                      tot.x, tot.y, tot.length());
        preview_.hasMoveHud = true;
        preview_.moveHudPosWorld = worldPos;
        preview_.moveHudText = buf;
    };

    if (activeTool_ == ToolId::MeasureDistance) {
        preview_.measureB = worldPos;
        auto mr = measureDistance(preview_.measureA, preview_.measureB);
        preview_.measureLabel = formatMm(mr.straightDistMm) + " mm (ΔX " +
                                formatMm(mr.dxMm) + ", ΔY " + formatMm(mr.dyMm) +
                                ", " + formatMm(mr.angleDeg) + "°)";
        setStatus("测量：" + preview_.measureLabel);
        dragLastWorld_ = worldPos;
        return true;
    }

    if (activeTool_ == ToolId::Grainline) {
        preview_.hasRubberBand = true;
        preview_.rubberPoints = {dragStartWorld_, worldPos};
        dragLastWorld_ = worldPos;
        return true;
    }

    // Coalesced point dragging (Select / MovePoint / MultiMove)
    if ((activeTool_ == ToolId::Select || activeTool_ == ToolId::MovePoint || activeTool_ == ToolId::MultiMove) &&
        !selection_.points.empty()) {
        std::map<EntityId, std::vector<EntityId>> byPiece;
        for (const auto& pr : selection_.points) {
            byPiece[pr.pieceId].push_back(pr.pointId);
        }
        Vec2 prevW = dragLastWorld_;
        history_.updateCoalesced([&](PatternDocument& d) {
            for (const auto& [pid, ptIds] : byPiece) {
                if (auto* pc = findPiecePtr(d, pid)) {
                    Vec2 localDelta = worldDeltaToLocal(*pc, prevW, worldPos);
                    movePoints(*pc, ptIds, localDelta);
                }
            }
        });
        updateMoveHud();
        dragLastWorld_ = worldPos;
        return true;
    }

    // Coalesced whole-piece dragging
    if (activeTool_ == ToolId::Select && !selection_.pieceIds.empty()) {
        history_.updateCoalesced([&](PatternDocument& d) {
            for (EntityId pid : selection_.pieceIds) {
                if (auto* pc = findPiecePtr(d, pid)) {
                    pc->transform.translation += stepWorld;
                }
            }
        });
        updateMoveHud();
        dragLastWorld_ = worldPos;
        return true;
    }

    // MoveProportional
    if (activeTool_ == ToolId::MoveProportional && !selection_.segments.empty()) {
        auto sr = *selection_.segments.begin();
        Vec2 prevW = dragLastWorld_;
        history_.updateCoalesced([&](PatternDocument& d) {
            if (auto* pc = findPiecePtr(d, sr.pieceId)) {
                int n = static_cast<int>(pc->boundary.size());
                if (n >= 3) {
                    int s = ((sr.segIdx % n) + n) % n;
                    int e = (s + std::min(3, n - 1)) % n;
                    moveSegmentProportional(*pc, s, e, worldDeltaToLocal(*pc, prevW, worldPos));
                }
            }
        });
        dragLastWorld_ = worldPos;
        return true;
    }

    // MoveParallel
    if (activeTool_ == ToolId::MoveParallel && !selection_.segments.empty()) {
        auto sr = *selection_.segments.begin();
        Vec2 prevW = dragLastWorld_;
        history_.updateCoalesced([&](PatternDocument& d) {
            if (auto* pc = findPiecePtr(d, sr.pieceId)) {
                int n = static_cast<int>(pc->boundary.size());
                if (n >= 3) {
                    int s = ((sr.segIdx % n) + n) % n;
                    Vec2 a = pc->boundary[s].pos;
                    Vec2 b = pc->boundary[(s + 1) % n].pos;
                    Vec2 dir = (b - a).normalized();
                    double sArea = polygonSignedArea(rawBoundaryPoints(*pc));
                    double windSign = (sArea >= 0.0) ? 1.0 : -1.0;
                    Vec2 outNrm{dir.y * windSign, -dir.x * windSign};
                    double proj = worldDeltaToLocal(*pc, prevW, worldPos).dot(outNrm);
                    moveSegmentParallel(*pc, s, proj);
                }
            }
        });
        dragLastWorld_ = worldPos;
        return true;
    }

    // SlidePoint
    if (activeTool_ == ToolId::SlidePoint && !selection_.points.empty()) {
        auto pr = *selection_.points.begin();
        Vec2 prevW = dragLastWorld_;
        history_.updateCoalesced([&](PatternDocument& d) {
            if (auto* pc = findPiecePtr(d, pr.pieceId)) {
                int idx = findPointIndexById(*pc, pr.pointId);
                if (idx >= 0) {
                    int n = static_cast<int>(pc->boundary.size());
                    Vec2 tan = (pc->boundary[(idx + 1) % n].pos - pc->boundary[idx].pos).normalized();
                    double dist = worldDeltaToLocal(*pc, prevW, worldPos).dot(tan);
                    slidePointAlongContour(*pc, idx, dist);
                }
            }
        });
        dragLastWorld_ = worldPos;
        return true;
    }

    // SubsegmentMove coalesced drag / Shift-rotate
    if (activeTool_ == ToolId::SubsegmentMove && subsegPieceId_ != kInvalidId &&
        subsegStartIdx_ >= 0 && subsegEndIdx_ >= 0) {
        Vec2 prevW = dragLastWorld_;
        bool doRot = dragShift_;
        history_.updateCoalesced([&](PatternDocument& d) {
            if (auto* pc = findPiecePtr(d, subsegPieceId_); pc && !pc->locked) {
                if (doRot) {
                    int n = static_cast<int>(pc->boundary.size());
                    if (n >= 2) {
                        int s = ((subsegStartIdx_ % n) + n) % n;
                        int e = ((subsegEndIdx_ % n) + n) % n;
                        Vec2 pivotLocal = (pc->boundary[s].pos + pc->boundary[e].pos) * 0.5;
                        Vec2 pivotW = pc->transform.apply(pivotLocal);
                        double a0 = std::atan2(prevW.y - pivotW.y, prevW.x - pivotW.x);
                        double a1 = std::atan2(worldPos.y - pivotW.y, worldPos.x - pivotW.x);
                        double dDeg = (a1 - a0) * 180.0 / kPi;
                        rotateSubsegment(*pc, s, e, pivotLocal, dDeg);
                    }
                } else {
                    moveSubsegment(*pc, subsegStartIdx_, subsegEndIdx_,
                                   worldDeltaToLocal(*pc, prevW, worldPos));
                }
            }
        });
        updateMoveHud();
        dragLastWorld_ = worldPos;
        return true;
    }

    // RotatePiece
    if (activeTool_ == ToolId::RotatePiece && dragPieceId_ != kInvalidId) {
        Vec2 prevW = dragLastWorld_;
        history_.updateCoalesced([&](PatternDocument& d) {
            if (auto* pc = findPiecePtr(d, dragPieceId_)) {
                Vec2 center = pieceWorldBBox(*pc).center();
                double a0 = std::atan2(prevW.y - center.y, prevW.x - center.x);
                double a1 = std::atan2(worldPos.y - center.y, worldPos.x - center.x);
                double dDeg = (a1 - a0) * 180.0 / kPi;
                rotatePiece(*pc, dDeg);
            }
        });
        dragLastWorld_ = worldPos;
        return true;
    }

    return false;
}

bool ToolManager::onMouseRelease(Vec2 worldPos, double /*hitRadiusMm*/, bool shiftDown, bool ctrlDown) {
    if (!dragging_) return false;
    dragging_ = false;

    if (walkDragScrubbing_) {
        walkDragScrubbing_ = false;
        return true;
    }

    // MovePoint (M): short click (< 2mm) enters Optitex Click-Move-Click mode!
    if (activeTool_ == ToolId::MovePoint && !isMarquee_ && !clickMoveActive_ &&
        !selection_.points.empty() && (worldPos - dragStartWorld_).length() < 2.0) {
        clickMoveActive_ = true;
        clickMoveOriginWorld_ = dragStartWorld_;
        preview_.hasMoveHud = true;
        preview_.moveHudPosWorld = worldPos;
        preview_.moveHudText = "ΔX +0.0  ΔY +0.0  L 0.0 mm";
        setStatus("单击-移动-单击：移动鼠标调整位置，再次单击确认，右键/Esc 取消并复位。");
        return true;
    }

    preview_.hasMoveHud = false;

    if (isMarquee_) {
        isMarquee_ = false;
        preview_.hasMarquee = false;
        BBox rect{
            std::min(dragStartWorld_.x, worldPos.x),
            std::min(dragStartWorld_.y, worldPos.y),
            std::max(dragStartWorld_.x, worldPos.x),
            std::max(dragStartWorld_.y, worldPos.y)
        };
        if (rect.width() > 2.0 || rect.height() > 2.0) {
            bool crossing = (worldPos.x < dragStartWorld_.x);
            uint32_t mask = (activeTool_ == ToolId::MultiMove)
                                ? (FilterPoint | FilterCurvePoint | FilterCornerPoint)
                                : (activeTool_ == ToolId::SelectSegment)
                                      ? FilterSegment
                                      : (activeTool_ == ToolId::SelectInternal)
                                            ? (FilterInternal | FilterDart | FilterNotch | FilterDrillHole | FilterText | FilterGrainline)
                                            : filter_.mask();
            auto mq = spatial_.marqueeSelect(history_.document(), rect, crossing, mask);
            selection_.applyMarquee(mq, shiftDown || dragShift_, ctrlDown || dragCtrl_);
            setStatus(std::string(crossing ? "交叉框选" : "包含框选") + "完成：已选 " +
                      std::to_string(selection_.totalCount()) + " 项（点 " +
                      std::to_string(selection_.points.size()) + " / 裁片 " +
                      std::to_string(selection_.pieceIds.size()) + "）。");
        } else if (!shiftDown && !ctrlDown) {
            selection_.clear();
            setStatus("已清除选区。");
        }
        return true;
    }

    if (activeTool_ == ToolId::MeasureDistance) {
        preview_.measureB = worldPos;
        auto mr = measureDistance(preview_.measureA, preview_.measureB);
        preview_.measureLabel = formatMm(mr.straightDistMm) + " mm (ΔX " +
                                formatMm(mr.dxMm) + ", ΔY " + formatMm(mr.dyMm) +
                                ", " + formatMm(mr.angleDeg) + "°)";
        setStatus("测量完成：" + preview_.measureLabel);
        return true;
    }

    if (activeTool_ == ToolId::Grainline && dragPieceId_ != kInvalidId) {
        preview_.hasRubberBand = false;
        EntityId pid = dragPieceId_;
        Vec2 sW = dragStartWorld_;
        Vec2 eW = worldPos;
        if ((eW - sW).length() > 5.0) {
            bool ok = history_.executeMutation("grainline", "设置布纹线", {pid}, [&](PatternDocument& d) {
                auto* pc = findPiecePtr(d, pid);
                if (!pc) return false;
                setGrainline(*pc, pc->transform.inverseApply(sW), pc->transform.inverseApply(eW), pc->grainline.constraint);
                return true;
            });
            if (ok) {
                rebuildSpatialIndex();
                setStatus("已更新裁片布纹线方向。");
            }
            return ok;
        }
        return false;
    }

    bool committed = dragMoved_;
    history_.endCoalesce(committed);
    dragMoved_ = false;
    if (committed) {
        rebuildSpatialIndex();
        setStatus("操作已记录到历史栈，可按 Ctrl+Z 撤销。");
    }
    return committed;
}

bool ToolManager::onRightClickFinish() {
    if (clickMoveActive_) {
        history_.endCoalesce(false);
        clickMoveActive_ = false;
        dragging_ = false;
        dragMoved_ = false;
        preview_.hasMoveHud = false;
        rebuildSpatialIndex();
        setStatus("已取消本次移动并恢复原位。");
        return true;
    }
    if (activeTool_ == ToolId::WalkPiece && (walkMovePieceId_ != kInvalidId || walkHasStartArc_)) {
        cancelCurrentWalkPair();
        return true;
    }
    if (activeTool_ == ToolId::WalkSegments) {
        if (multiWalkPhase_ == 0 && !multiWalkMoveChain_.empty()) {
            multiWalkPhase_ = 1;
            setStatus("多段步行：移动链已锁定 (" + std::to_string(multiWalkMoveChain_.size()) +
                      " 段)，请单击固定片轮廓边开始步行。");
            return true;
        }
        if (multiWalkPhase_ == 1 && !multiWalkStatChain_.empty()) {
            multiWalkPhase_ = 2;
            updateMultiWalkPreview();
            return true;
        }
        if (!multiWalkMoveChain_.empty() || !multiWalkStatChain_.empty()) {
            multiWalkMoveChain_.clear();
            multiWalkStatChain_.clear();
            multiWalkArcMm_ = 0.0;
            multiWalkPhase_ = 0;
            clearWalkState();
            setStatus("已结束多段连续步行。");
            return true;
        }
    }
    if (activeTool_ == ToolId::DartFan && pendingDraftPieceId_ != kInvalidId &&
        pendingDraftWorld_.size() >= 2) {
        EntityId pid = pendingDraftPieceId_;
        Vec2 hinge = pendingDraftWorld_.front();
        std::vector<Vec2> targets(pendingDraftWorld_.begin() + 1, pendingDraftWorld_.end());
        pendingDraftPieceId_ = kInvalidId;
        pendingDraftWorld_.clear();
        preview_.hasRubberBand = false;
        return fanSpreadDartsOnPiece(pid, hinge, targets, defaultFanSpreadMm);
    }
    if (activeTool_ == ToolId::TracePiece && !pendingTraceChain_.empty()) {
        return commitTracePiece();
    }
    if (activeTool_ == ToolId::EqualSegments && pendingConstraintSegs_.size() >= 2) {
        auto segs = pendingConstraintSegs_;
        pendingConstraintSegs_.clear();
        return addEqualSegmentsConstraint(segs);
    }
    if (activeTool_ == ToolId::SubsegmentMove && subsegPieceId_ != kInvalidId) {
        subsegPieceId_ = kInvalidId;
        subsegStartIdx_ = -1;
        subsegEndIdx_ = -1;
        setStatus("已重置子段选区，请重新单击子段起点。");
        return true;
    }
    if (activeTool_ == ToolId::InternalLine && pendingDraftPieceId_ != kInvalidId &&
        pendingDraftWorld_.size() >= 2) {
        EntityId pid = pendingDraftPieceId_;
        std::vector<Vec2> worldPts = pendingDraftWorld_;
        pendingDraftPieceId_ = kInvalidId;
        pendingDraftWorld_.clear();
        preview_.hasRubberBand = false;

        bool closed = (worldPts.size() >= 3 && (worldPts.front() - worldPts.back()).length() < 12.0);
        if (closed) worldPts.pop_back();

        EntityId newInId = kInvalidId;
        bool ok = history_.executeMutation("internal_line", "绘制内部线", {pid}, [&](PatternDocument& d) {
            auto* pc = findPiecePtr(d, pid);
            if (!pc) return false;
            std::vector<Vec2> localPts;
            localPts.reserve(worldPts.size());
            for (const auto& wp : worldPts) {
                localPts.push_back(pc->transform.inverseApply(wp));
            }
            newInId = addInternalLine(*pc, localPts, closed, InternalKind::InternalLine, "内部线", d.nextId);
            return newInId != kInvalidId;
        });
        if (ok) {
            selection_.clear();
            selection_.internals.insert({pid, newInId});
            rebuildSpatialIndex();
            setStatus("已完成内部线绘制。");
        }
        return ok;
    }

    if (!pendingDraftWorld_.empty() || preview_.hasRubberBand) {
        pendingDraftWorld_.clear();
        pendingDraftPieceId_ = kInvalidId;
        preview_.hasRubberBand = false;
        setStatus("已取消当前草图绘制。");
        return true;
    }
    return false;
}

bool ToolManager::applyNumericInput(double v1, double v2) {
    const auto& doc = history_.document();

    switch (activeTool_) {
        case ToolId::SeamAllowance:
            defaultSeamMm = std::max(0.0, v1);
            return applySeamAllowance(defaultSeamMm);

        case ToolId::RoundCorner:
            defaultFilletRadiusMm = std::max(0.5, v1);
            return roundSelectedCorner(defaultFilletRadiusMm);

        case ToolId::MoveParallel: {
            defaultParallelOffsetMm = v1;
            if (selection_.segments.empty()) return false;
            auto sr = *selection_.segments.begin();
            bool ok = history_.executeMutation("move_parallel", "精确平行移动边", {sr.pieceId}, [&](PatternDocument& d) {
                auto* pc = findPiecePtr(d, sr.pieceId);
                if (!pc) return false;
                return moveSegmentParallel(*pc, sr.segIdx, v1);
            });
            if (ok) {
                rebuildSpatialIndex();
                setStatus("已按 " + formatMm(v1) + " mm 平行移动边。");
            }
            return ok;
        }

        case ToolId::SlidePoint: {
            if (selection_.points.empty()) return false;
            auto pr = *selection_.points.begin();
            bool ok = history_.executeMutation("slide_point", "精确沿线滑动点", {pr.pieceId}, [&](PatternDocument& d) {
                auto* pc = findPiecePtr(d, pr.pieceId);
                if (!pc) return false;
                int idx = findPointIndexById(*pc, pr.pointId);
                return idx >= 0 && slidePointAlongContour(*pc, idx, v1);
            });
            if (ok) {
                rebuildSpatialIndex();
                setStatus("已沿轮廓滑动 " + formatMm(v1) + " mm。");
            }
            return ok;
        }

        case ToolId::ParallelInternal:
            defaultParallelOffsetMm = std::max(1.0, v1);
            return createParallelInternalOnSelection(defaultParallelOffsetMm);

        case ToolId::InternalCircle: {
            defaultCircleRadiusMm = std::max(1.0, v1);
            if (!selection_.pieceIds.empty()) {
                EntityId pid = *selection_.pieceIds.begin();
                const auto* pc = findPiecePtr(doc, pid);
                if (pc) return createInternalCircleAt(pid, pieceWorldBBox(*pc).center(), defaultCircleRadiusMm);
            }
            return false;
        }

        case ToolId::DartTool:
            defaultDartWidthMm = std::max(2.0, v1);
            if (v2 > 5.0) defaultDartDepthMm = v2;
            return createDartOnSelection(defaultDartWidthMm, defaultDartDepthMm);

        case ToolId::RotatePiece:
            return rotateSelectedPieces(v1);

        case ToolId::SeamCornerTool:
            defaultSeamCornerParamMm = std::max(0.0, v1);
            return applySeamCorner(defaultCornerType, defaultSeamCornerParamMm);

        case ToolId::DartMulti:
            if (v1 >= 2.0) defaultMultiDartCount = static_cast<int>(std::round(v1));
            if (v2 >= 2.0) defaultDartWidthMm = v2;
            return createMultipleDartsOnSelection(defaultMultiDartCount, defaultDartWidthMm,
                                                  defaultDartDepthMm, defaultDartFoldDir);

        case ToolId::DartPivot:
            if (std::fabs(v1) > 0.1) defaultDartOpenAngleDeg = v1;
            return true;

        case ToolId::DartFan:
            if (std::fabs(v1) > 0.5) defaultFanSpreadMm = v1;
            return true;

        case ToolId::PleatMulti:
            if (v1 >= 1.0) defaultMultiPleatCount = static_cast<int>(std::round(v1));
            if (v2 >= 1.0) defaultPleatDepthMm = v2;
            return createMultiplePleatsOnSelection(defaultMultiPleatCount, defaultPleatKind,
                                                   defaultPleatDepthMm, defaultPleatSpacingMm,
                                                   defaultPleatFoldRight);

        case ToolId::NotchAlongSeg:
            if (v1 >= 1.0) defaultNotchAlongCount = static_cast<int>(std::round(v1));
            return addNotchesAlongSelectedSegment(defaultNotchAlongCount, defaultNotchType,
                                                  defaultNotchDepthMm, defaultNotchWidthMm,
                                                  defaultAlongStartMarginMm, defaultAlongEndMarginMm);

        case ToolId::ButtonAlongSeg:
            if (v1 >= 1.0) defaultButtonAlongCount = static_cast<int>(std::round(v1));
            if (v2 >= 1.0) defaultButtonInsetMm = v2;
            return addButtonsAlongSelectedSegment(defaultButtonAlongCount, defaultDrillRadiusMm,
                                                  defaultButtonInsetMm, defaultAlongStartMarginMm,
                                                  defaultAlongEndMarginMm);

        case ToolId::ScalePiece: {
            double sx = (v1 > 1.0) ? v1 : defaultScaleXPercent;
            double sy = (v2 > 1.0) ? v2 : sx;
            defaultScaleXPercent = sx;
            defaultScaleYPercent = sy;
            return scaleSelectedPieces(sx, sy, true, true);
        }

        case ToolId::SegmentLength:
            if (v1 > 0.5) {
                defaultTargetSegLengthMm = v1;
                return setSelectedSegmentLength(v1, v2 >= 0.0);
            }
            return false;

        case ToolId::ChamferCorner:
            if (v1 > 0.5) {
                defaultChamferDistMm = v1;
                return chamferSelectedCorner(v1);
            }
            return false;

        case ToolId::SubsegmentMove:
            if (subsegPieceId_ != kInvalidId && subsegStartIdx_ >= 0 && subsegEndIdx_ >= 0) {
                return moveSelectedSubsegment(subsegPieceId_, subsegStartIdx_, subsegEndIdx_, {v1, v2});
            }
            return false;

        default:
            break;
    }

    // Default: exact ΔX / ΔY move for selected points or selected pieces
    if (!selection_.points.empty()) {
        std::map<EntityId, std::vector<EntityId>> byPiece;
        for (const auto& pr : selection_.points) {
            byPiece[pr.pieceId].push_back(pr.pointId);
        }
        std::vector<EntityId> affected;
        for (const auto& [pid, _] : byPiece) affected.push_back(pid);
        bool ok = history_.executeMutation("numeric_move_pts", "精确移动控制点", affected, [&](PatternDocument& d) {
            int total = 0;
            for (const auto& [pid, ptIds] : byPiece) {
                if (auto* pc = findPiecePtr(d, pid)) {
                    Vec2 localDelta = worldDeltaToLocal(*pc, {0.0, 0.0}, {v1, v2});
                    total += movePoints(*pc, ptIds, localDelta);
                }
            }
            return total > 0;
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus("已精确移动 " + std::to_string(selection_.points.size()) + " 个点 (ΔX " +
                      formatMm(v1) + ", ΔY " + formatMm(v2) + " mm)。");
        }
        return ok;
    }

    if (!selection_.pieceIds.empty()) {
        std::vector<EntityId> pids(selection_.pieceIds.begin(), selection_.pieceIds.end());
        bool ok = history_.executeMutation("numeric_move_piece", "精确移动裁片", pids, [&](PatternDocument& d) {
            int moved = 0;
            for (EntityId pid : pids) {
                if (auto* pc = findPiecePtr(d, pid)) {
                    pc->transform.translation += Vec2{v1, v2};
                    ++moved;
                }
            }
            return moved > 0;
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus("已精确移动裁片 (ΔX " + formatMm(v1) + ", ΔY " + formatMm(v2) + " mm)。");
        }
        return ok;
    }

    return false;
}

bool ToolManager::deleteSelection(bool deleteWholePiece) {
    if (selection_.empty()) return false;

    if (deleteWholePiece || (!selection_.pieceIds.empty() && selection_.points.empty() &&
                             selection_.notches.empty() && selection_.drills.empty() &&
                             selection_.internals.empty() && selection_.texts.empty())) {
        std::set<EntityId> rm(selection_.pieceIds.begin(), selection_.pieceIds.end());
        if (rm.empty()) return false;
        bool ok = history_.executeFullMutation("delete_piece", "删除裁片", [&](PatternDocument& d) {
            size_t before = d.pieces.size();
            d.pieces.erase(std::remove_if(d.pieces.begin(), d.pieces.end(),
                                          [&](const Piece& p) { return rm.count(p.id) > 0; }),
                           d.pieces.end());
            return d.pieces.size() < before;
        });
        if (ok) {
            selection_.clear();
            rebuildSpatialIndex();
            setStatus("已删除选中裁片。");
        }
        return ok;
    }

    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;

    bool ok = history_.executeMutation("delete_entity", "删除图元", affected, [&](PatternDocument& d) {
        int removed = 0;
        for (const auto& [pid, nid] : selection_.notches) {
            if (auto* pc = findPiecePtr(d, pid); pc && deleteNotch(*pc, nid)) ++removed;
        }
        for (const auto& [pid, hid] : selection_.drills) {
            if (auto* pc = findPiecePtr(d, pid); pc && deleteDrillHole(*pc, hid)) ++removed;
        }
        for (const auto& [pid, iid] : selection_.internals) {
            if (auto* pc = findPiecePtr(d, pid); pc && deleteInternal(*pc, iid)) ++removed;
        }
        for (const auto& [pid, tid] : selection_.texts) {
            if (auto* pc = findPiecePtr(d, pid)) {
                auto it = std::remove_if(pc->texts.begin(), pc->texts.end(),
                                         [&](const TextAnnotation& tx) { return tx.id == tid; });
                if (it != pc->texts.end()) {
                    pc->texts.erase(it, pc->texts.end());
                    ++removed;
                }
            }
        }
        std::map<EntityId, std::vector<EntityId>> ptsByPiece;
        for (const auto& pr : selection_.points) ptsByPiece[pr.pieceId].push_back(pr.pointId);
        for (const auto& [pid, ids] : ptsByPiece) {
            if (auto* pc = findPiecePtr(d, pid)) removed += deletePoints(*pc, ids);
        }
        return removed > 0;
    });
    if (ok) {
        selection_.clear();
        rebuildSpatialIndex();
        setStatus("已删除选中图元。");
    }
    return ok;
}

bool ToolManager::applySeamAllowance(double widthMm, CornerType corner) {
    defaultSeamMm = std::max(0.0, widthMm);
    // Round 6: if closed internal shape(s) selected and no outer segment selected, set internal seam!
    if (!selection_.internals.empty() && selection_.segments.empty()) {
        std::set<EntityId> pidSet;
        for (const auto& [pid, _] : selection_.internals) pidSet.insert(pid);
        std::vector<EntityId> affected(pidSet.begin(), pidSet.end());
        bool ok = history_.executeMutation("internal_seam", "设置内部图形缝份 " + formatMm(defaultSeamMm) + "mm",
                                           affected, [&](PatternDocument& d) {
            int changed = 0;
            for (const auto& [pid, iid] : selection_.internals) {
                if (auto* pc = findPiecePtr(d, pid); pc && setInternalSeam(*pc, iid, defaultSeamMm)) {
                    ++changed;
                }
            }
            return changed > 0;
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus("已设置选中内部图形缝份为 " + formatMm(defaultSeamMm) + " mm。");
            return true;
        }
        return false;
    }

    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;

    bool ok = history_.executeMutation("seam_allowance", "设置缝份 " + formatMm(defaultSeamMm) + "mm",
                                       affected, [&](PatternDocument& d) {
        if (!selection_.segments.empty()) {
            int changed = 0;
            for (const auto& sr : selection_.segments) {
                if (auto* pc = findPiecePtr(d, sr.pieceId)) {
                    setSegmentSeam(*pc, sr.segIdx, defaultSeamMm, corner);
                    pc->seamVisible = true;
                    ++changed;
                }
            }
            return changed > 0;
        }
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) {
                setPieceSeam(*pc, defaultSeamMm, corner);
                pc->seamVisible = true;
            }
        }
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已设置缝份宽度为 " + formatMm(defaultSeamMm) + " mm。");
    }
    return ok;
}

bool ToolManager::removeSelectedSeam() {
    // Round 6: if internal shape(s) selected, remove their internal seam
    if (!selection_.internals.empty() && selection_.pieceIds.empty() && selection_.segments.empty()) {
        std::set<EntityId> pidSet;
        for (const auto& [pid, _] : selection_.internals) pidSet.insert(pid);
        std::vector<EntityId> affected(pidSet.begin(), pidSet.end());
        bool ok = history_.executeMutation("remove_internal_seam", "移除内部图形缝份",
                                           affected, [&](PatternDocument& d) {
            int changed = 0;
            for (const auto& [pid, iid] : selection_.internals) {
                if (auto* pc = findPiecePtr(d, pid); pc && removeInternalSeam(*pc, iid)) {
                    ++changed;
                }
            }
            return changed > 0;
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus("已移除选中内部图形缝份。");
        }
        return ok;
    }

    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("remove_seam", "移除缝份", affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) removeSeam(*pc);
        }
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已移除选中裁片缝份。");
    }
    return ok;
}

bool ToolManager::toggleCurveOnSelection() {
    if (selection_.points.empty()) return false;
    std::map<EntityId, std::vector<EntityId>> byPiece;
    for (const auto& pr : selection_.points) byPiece[pr.pieceId].push_back(pr.pointId);
    std::vector<EntityId> affected;
    for (const auto& [pid, _] : byPiece) affected.push_back(pid);

    bool ok = history_.executeMutation("toggle_curve", "切换弧线/尖角属性", affected, [&](PatternDocument& d) {
        int changed = 0;
        for (const auto& [pid, ids] : byPiece) {
            if (auto* pc = findPiecePtr(d, pid)) changed += togglePointCurve(*pc, ids);
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已切换选中控制点的弧线/尖角属性。");
    }
    return ok;
}

bool ToolManager::toggleSewCutModeOnSelection() {
    // Round 6: if internal shape(s) selected without outer piece-only selection, toggle internal seam F5!
    if (!selection_.internals.empty() && selection_.pieceIds.empty() && selection_.segments.empty()) {
        return toggleInternalSeamModeOnSelection();
    }

    const auto& doc = history_.document();
    auto affected = targetPieceIdsForSelection(selection_, doc);
    if (affected.empty()) {
        for (const auto& pc : doc.pieces) {
            if (pc.visible) affected.push_back(pc.id);
        }
    }
    if (affected.empty()) return false;

    int cutPrimaryCount = 0;
    int sewPrimaryCount = 0;
    bool ok = history_.executeMutation("toggle_sew_cut_f5", "F5 切换内外缝边", affected, [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid); pc && toggleSewCutMode(*pc)) {
                ++changed;
                if (pc->isCutLinePrimary) ++cutPrimaryCount;
                else ++sewPrimaryCount;
            }
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        if (cutPrimaryCount > 0 && sewPrimaryCount == 0) {
            setStatus("已切换为【毛样主线/内缝份】模式（共 " + std::to_string(cutPrimaryCount) + " 片，可再按 F5 切回）");
        } else if (sewPrimaryCount > 0 && cutPrimaryCount == 0) {
            setStatus("已切换为【净样主线/外缝份】模式（共 " + std::to_string(sewPrimaryCount) + " 片，可再按 F5 切回）");
        } else {
            setStatus("已切换内外缝边模式（毛样主线 " + std::to_string(cutPrimaryCount) +
                      " 片 / 净样主线 " + std::to_string(sewPrimaryCount) + " 片）");
        }
    }
    return ok;
}

bool ToolManager::swapSewCutOnSelection() {
    const auto& doc = history_.document();
    auto affected = targetPieceIdsForSelection(selection_, doc);
    if (affected.empty()) {
        for (const auto& pc : doc.pieces) {
            if (pc.visible) affected.push_back(pc.id);
        }
    }
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("swap_sew_cut", "Shift+F5 交换净/毛几何", affected, [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid); pc && swapSewAndCutGeometry(*pc, d.nextId)) ++changed;
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已交换净样缝线与毛样剪线几何（物理位置保持不变）。");
    }
    return ok;
}

bool ToolManager::convertAllPiecesToCutLine() {
    const auto& doc = history_.document();
    std::vector<EntityId> visibleIds;
    bool allCutPrimary = true;
    for (const auto& pc : doc.pieces) {
        if (!pc.visible) continue;
        visibleIds.push_back(pc.id);
        if (!pc.isCutLinePrimary) allCutPrimary = false;
    }
    if (visibleIds.empty()) return false;

    const bool targetCut = !allCutPrimary;
    bool ok = history_.executeMutation("convert_all_cut_f5",
                                       targetCut ? "Ctrl+F5 全部切换为毛样主线" : "Ctrl+F5 全部切换为净样主线",
                                       visibleIds, [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : visibleIds) {
            if (auto* pc = findPiecePtr(d, pid)) {
                if (pc->isCutLinePrimary != targetCut) {
                    if (toggleSewCutMode(*pc)) ++changed;
                }
            }
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(targetCut ? "已将全部可见裁片统一设为【毛样主线/内缝份】。"
                            : "已将全部可见裁片统一设为【净样主线/外缝份】。");
    }
    return ok;
}

bool ToolManager::rotateSelectedPieces(double deltaDeg) {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("rotate_piece", "旋转裁片 " + formatMm(deltaDeg) + "°",
                                       affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) rotatePiece(*pc, deltaDeg);
        }
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将选中裁片旋转 " + formatMm(deltaDeg) + "°。");
    }
    return ok;
}

bool ToolManager::flipSelectedPieces(bool horizontal) {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation(horizontal ? "flip_h" : "flip_v",
                                       horizontal ? "水平翻转裁片" : "垂直翻转裁片",
                                       affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) {
                if (horizontal) flipPieceHorizontal(*pc);
                else flipPieceVertical(*pc);
            }
        }
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(horizontal ? "已完成水平翻转。" : "已完成垂直翻转。");
    }
    return ok;
}

bool ToolManager::rotateSelectedSegmentAxis(bool horizontal) {
    if (selection_.segments.empty()) return false;
    auto sr = *selection_.segments.begin();
    bool ok = history_.executeMutation(horizontal ? "rot_seg_h" : "rot_seg_v",
                                       horizontal ? "边旋转至水平" : "边旋转至垂直",
                                       {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        return horizontal ? rotateSegmentHorizontal(*pc, sr.segIdx)
                          : rotateSegmentVertical(*pc, sr.segIdx);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(horizontal ? "已将该边旋转至水平。" : "已将该边旋转至垂直。");
    }
    return ok;
}

bool ToolManager::alignSelectedPoints(bool horizontal) {
    if (selection_.points.size() < 2) return false;
    std::map<EntityId, std::vector<EntityId>> byPiece;
    for (const auto& pr : selection_.points) byPiece[pr.pieceId].push_back(pr.pointId);
    std::vector<EntityId> affected;
    for (const auto& [pid, _] : byPiece) affected.push_back(pid);

    bool ok = history_.executeMutation(horizontal ? "align_h" : "align_v",
                                       horizontal ? "水平对齐控制点" : "垂直对齐控制点",
                                       affected, [&](PatternDocument& d) {
        int changed = 0;
        for (const auto& [pid, ids] : byPiece) {
            auto* pc = findPiecePtr(d, pid);
            if (!pc || ids.size() < 2) continue;
            int refIdx = findPointIndexById(*pc, ids.front());
            if (refIdx < 0) continue;
            double ref = horizontal ? pc->boundary[refIdx].pos.y : pc->boundary[refIdx].pos.x;
            changed += alignPoints(*pc, ids, horizontal, ref);
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(horizontal ? "已水平对齐选中控制点。" : "已垂直对齐选中控制点。");
    }
    return ok;
}

bool ToolManager::alignSelectedPieceToGrainline() {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("align_grain", "按布纹线摆正", affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) alignPieceToGrainline(*pc);
        }
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已按布纹线方向摆正裁片。");
    }
    return ok;
}

bool ToolManager::resetSelectedGrainlineCenter() {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("reset_grain", "布纹线居中重置", affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) resetGrainlineCenter(*pc);
        }
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将布纹线重置到裁片中心。");
    }
    return ok;
}

bool ToolManager::unfoldSelectedHalfPiece() {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("half_unfold", "展开对称全片", affected, [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid); pc && unfoldHalfPiece(*pc, d.nextId)) ++changed;
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已展开对称半片为完整裁片。");
    }
    return ok;
}

bool ToolManager::roundSelectedCorner(double radiusMm) {
    if (selection_.points.empty()) return false;
    defaultFilletRadiusMm = std::max(0.5, radiusMm);
    auto pr = *selection_.points.begin();
    bool ok = history_.executeMutation("round_corner", "圆角倒角 R" + formatMm(defaultFilletRadiusMm),
                                       {pr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pr.pieceId);
        if (!pc) return false;
        int idx = findPointIndexById(*pc, pr.pointId);
        return idx >= 0 && roundCorner(*pc, idx, defaultFilletRadiusMm, d.nextId, 5);
    });
    if (ok) {
        selection_.points.clear();
        rebuildSpatialIndex();
        setStatus("已完成圆角倒角 (R=" + formatMm(defaultFilletRadiusMm) + " mm)。");
    }
    return ok;
}

bool ToolManager::createParallelInternalOnSelection(double offsetMm) {
    if (selection_.segments.empty()) return false;
    auto sr = *selection_.segments.begin();
    EntityId newId = kInvalidId;
    bool ok = history_.executeMutation("parallel_internal", "创建平行内部线", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        newId = addParallelInternal(*pc, sr.segIdx, offsetMm, d.nextId);
        return newId != kInvalidId;
    });
    if (ok) {
        selection_.internals.clear();
        selection_.internals.insert({sr.pieceId, newId});
        rebuildSpatialIndex();
        setStatus("已生成平行内部参考线 (偏移 " + formatMm(offsetMm) + " mm)。");
    }
    return ok;
}

bool ToolManager::extendSelectedInternal() {
    if (selection_.internals.empty()) return false;
    auto ref = *selection_.internals.begin();
    bool ok = history_.executeMutation("extend_internal", "延伸内部线至边界", {ref.first}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, ref.first);
        if (!pc) return false;
        return extendInternalToBoundary(*pc, ref.second, true, true);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将内部线两端延伸至外轮廓。");
    }
    return ok;
}

bool ToolManager::buildPieceFromSelectedInternal() {
    if (selection_.internals.empty()) return false;
    auto ref = *selection_.internals.begin();
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("build_piece", "内部形状提取建新片", [&](PatternDocument& d) {
        const auto* pc = findPiecePtr(d, ref.first);
        if (!pc) return false;
        auto built = buildPieceFromInternal(*pc, ref.second, d.nextId);
        if (!built.has_value()) return false;
        newPid = built->id;
        d.pieces.push_back(std::move(*built));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已从内部形状提取创建新裁片。");
    }
    return ok;
}

bool ToolManager::cutSelectedPieceByInternal() {
    if (selection_.internals.empty()) return false;
    auto ref = *selection_.internals.begin();
    EntityId newA = kInvalidId, newB = kInvalidId;
    bool ok = history_.executeFullMutation("cut_by_internal", "沿内部线剪开裁片", [&](PatternDocument& d) {
        int idx = findPieceIdx(d, ref.first);
        if (idx < 0) return false;
        auto res = cutPieceByInternal(d.pieces[idx], ref.second, d.nextId);
        if (!res.has_value()) return false;
        newA = res->first.id;
        newB = res->second.id;
        d.pieces.erase(d.pieces.begin() + idx);
        d.pieces.push_back(std::move(res->first));
        d.pieces.push_back(std::move(res->second));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newA);
        selection_.pieceIds.insert(newB);
        rebuildSpatialIndex();
        setStatus("已沿内部线剪开为两片裁片。");
    }
    return ok;
}

bool ToolManager::cutPieceByTwoPoints(EntityId pieceId, Vec2 worldP1, Vec2 worldP2) {
    EntityId newA = kInvalidId, newB = kInvalidId;
    bool ok = history_.executeFullMutation("cut_piece", "两点剪开裁片", [&](PatternDocument& d) {
        int idx = findPieceIdx(d, pieceId);
        if (idx < 0) return false;
        Vec2 l1 = d.pieces[idx].transform.inverseApply(worldP1);
        Vec2 l2 = d.pieces[idx].transform.inverseApply(worldP2);
        auto res = cutPieceByLine(d.pieces[idx], l1, l2, d.nextId);
        if (!res.has_value()) return false;
        newA = res->first.id;
        newB = res->second.id;
        d.pieces.erase(d.pieces.begin() + idx);
        d.pieces.push_back(std::move(res->first));
        d.pieces.push_back(std::move(res->second));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newA);
        selection_.pieceIds.insert(newB);
        rebuildSpatialIndex();
        setStatus("已将裁片剪开为两片。");
    } else {
        setStatus("剪开线未同时穿过两条外轮廓边，请重试。");
    }
    return ok;
}

bool ToolManager::joinSelectedSegments() {
    if (selection_.segments.size() < 2) return false;
    auto it = selection_.segments.begin();
    SegmentRef sA = *it++;
    SegmentRef sB = *it;
    if (sA.pieceId == sB.pieceId) {
        setStatus("合并裁片需要选择两条属于不同裁片的边。");
        return false;
    }

    EntityId mergedId = kInvalidId;
    bool ok = history_.executeFullMutation("join_pieces", "合并两片裁片", [&](PatternDocument& d) {
        const auto* pA = findPiecePtr(d, sA.pieceId);
        const auto* pB = findPiecePtr(d, sB.pieceId);
        if (!pA || !pB) return false;
        auto merged = joinPieces(*pA, sA.segIdx, *pB, sB.segIdx, d.nextId);
        if (!merged.has_value()) return false;
        mergedId = merged->id;
        d.pieces.erase(std::remove_if(d.pieces.begin(), d.pieces.end(),
                                      [&](const Piece& p) {
                                          return p.id == sA.pieceId || p.id == sB.pieceId;
                                      }),
                       d.pieces.end());
        d.pieces.push_back(std::move(*merged));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(mergedId);
        rebuildSpatialIndex();
        setStatus("已成功合并两片裁片。");
    }
    return ok;
}

bool ToolManager::createDartOnSelection(double widthMm, double depthMm) {
    if (selection_.segments.empty()) return false;
    auto sr = *selection_.segments.begin();
    EntityId dartId = kInvalidId;
    bool ok = history_.executeMutation("create_dart", "创建省道", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        dartId = createDart(*pc, sr.segIdx, 0.5, widthMm, depthMm, d.nextId);
        return dartId != kInvalidId;
    });
    if (ok) {
        selection_.internals.clear();
        selection_.internals.insert({sr.pieceId, dartId});
        rebuildSpatialIndex();
        setStatus("已创建省道 (宽 " + formatMm(widthMm) + " / 深 " + formatMm(depthMm) + " mm)。");
    }
    return ok;
}

bool ToolManager::createInternalCircleAt(EntityId pieceId, Vec2 worldCenter, double radiusMm) {
    EntityId cid = kInvalidId;
    bool ok = history_.executeMutation("internal_circle", "创建内部圆", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        Vec2 lc = pc->transform.inverseApply(worldCenter);
        cid = addInternalCircle(*pc, lc, radiusMm, d.nextId, 24);
        return cid != kInvalidId;
    });
    if (ok) {
        selection_.internals.clear();
        selection_.internals.insert({pieceId, cid});
        rebuildSpatialIndex();
        setStatus("已添加内部圆 (R=" + formatMm(radiusMm) + " mm)。");
    }
    return ok;
}

bool ToolManager::addTextAt(EntityId pieceId, Vec2 worldPos, const std::string& text, double sizeMm) {
    EntityId tid = kInvalidId;
    bool ok = history_.executeMutation("add_text", "添加内部文字标注", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        Vec2 lp = pc->transform.inverseApply(worldPos);
        tid = addTextAnnotation(*pc, lp, text, sizeMm, 0.0, d.nextId);
        return tid != kInvalidId;
    });
    if (ok) {
        selection_.texts.clear();
        selection_.texts.insert({pieceId, tid});
        rebuildSpatialIndex();
        setStatus("已添加文字标注：" + text);
    }
    return ok;
}

bool ToolManager::toggleWalkDirection() {
    walkClockwise_ = !walkClockwise_;
    walkOpts_.clockwise = walkClockwise_;
    if (walkHasStartArc_ && walkStatPieceId_ != kInvalidId && walkMovePieceId_ != kInvalidId) {
        updateWalkPreview();
    } else {
        setStatus(walkClockwise_ ? "走边方向已切换为：顺时针 (F11)。" : "走边方向已切换为：逆时针 (F11)。");
    }
    return true;
}

bool ToolManager::addWalkNotch(bool onStationary, bool onWalking) {
    if (!walkHasStartArc_ || walkStatPieceId_ == kInvalidId || walkMovePieceId_ == kInvalidId) {
        setStatus("请先在走边(W)模式下贴合两片裁片，再按 F12 打对位刀口。");
        return false;
    }
    std::vector<EntityId> affected;
    if (onStationary) affected.push_back(walkStatPieceId_);
    if (onWalking && walkMovePieceId_ != walkStatPieceId_) affected.push_back(walkMovePieceId_);
    if (affected.empty()) return false;

    const std::string label = (onStationary && onWalking) ? "走边双片打对位刀口"
                            : onStationary ? "走边固定片打眼刀" : "走边移动片打眼刀";
    bool ok = history_.executeMutation("walk_notch_f12", label, affected, [&](PatternDocument& d) {
        int added = 0;
        const NotchType nt = walkOpts_.notchType;
        if (onStationary && walkContactSegS_ >= 0) {
            if (auto* sp = findPiecePtr(d, walkStatPieceId_)) {
                double ts = walkOpts_.notchOnPoint ? (walkContactTS_ < 0.5 ? 0.0 : 1.0) : walkContactTS_;
                if (addNotch(*sp, walkContactSegS_, ts,
                             nt, defaultNotchDepthMm, defaultNotchWidthMm, d.nextId) != kInvalidId) {
                    ++added;
                }
            }
        }
        if (onWalking && walkContactSegW_ >= 0) {
            if (auto* wp = findPiecePtr(d, walkMovePieceId_)) {
                double tw = walkOpts_.notchOnPoint ? (walkContactTW_ < 0.5 ? 0.0 : 1.0) : walkContactTW_;
                if (addNotch(*wp, walkContactSegW_, tw,
                             nt, defaultNotchDepthMm, defaultNotchWidthMm, d.nextId) != kInvalidId) {
                    ++added;
                }
            }
        }
        return added > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成" + label + "，已记入历史栈。");
    }
    return ok;
}

bool ToolManager::compareSelectedSegments() {
    if (selection_.segments.size() < 2) return false;
    const auto& doc = history_.document();
    auto it = selection_.segments.begin();
    SegmentRef sA = *it++;
    SegmentRef sB = *it;
    const auto* pA = findPiecePtr(doc, sA.pieceId);
    const auto* pB = findPiecePtr(doc, sB.pieceId);
    if (!pA || !pB) return false;
    auto res = compareSegments(*pA, sA.segIdx, *pB, sB.segIdx);
    setStatus("长度比对：A=" + formatMm(res.lengthAMm) + "mm, B=" + formatMm(res.lengthBMm) +
              "mm, 差值=" + formatMm(res.diffMm) + "mm (" + formatMm(res.easePercent) + "%)");
    return true;
}

bool ToolManager::executeOneShotTool(ToolId id) {
    switch (id) {
        case ToolId::DeleteEntity:
            return deleteSelection(false);
        case ToolId::ToggleCurve:
            return toggleCurveOnSelection();
        case ToolId::RemoveSeam:
            return removeSelectedSeam();
        case ToolId::SwapSewCut:
            return swapSewCutOnSelection();
        case ToolId::HalfUnfold:
            return unfoldSelectedHalfPiece();
        case ToolId::CloseDart:
            return closeSelectedDart();
        case ToolId::HalfClose:
            return closeSelectedHalfPiece();
        case ToolId::CleanupPoints:
            return cleanupSelectedPoints(0.25);
        case ToolId::ArrangeWorkspace:
            return arrangeWorkspace();
        case ToolId::RestorePiecePos:
            return restoreSelectedPiecePosition();
        case ToolId::VerticalGrainline:
            return setSelectedVerticalGrainline();
        case ToolId::PleatToggle:
            return toggleSelectedPleat();
        case ToolId::TrackLineTool:
            return saveTrackLineOnSelection();
        default:
            return false;
    }
}

bool ToolManager::handleKeyPress(const std::string& shortcutText) {
    const std::string norm = ShortcutProfileManager::normalizeKeySequence(shortcutText);
    if (norm.empty()) return false;

    if (norm == "esc") {
        escapeToSelect();
        return true;
    }
    if (norm == "enter") {
        return onRightClickFinish();
    }
    if (norm == "end") {
        setActiveTool(ToolId::Select);
        return true;
    }

    const std::string actionId = shortcuts_.resolveActionForKey(norm);
    if (!actionId.empty()) {
        // 1. Tool activation ("tool:<key>")
        if (actionId.rfind("tool:", 0) == 0) {
            const std::string toolKey = actionId.substr(5);
            if (const auto* desc = findToolByKey(toolKey)) {
                setActiveTool(desc->id);
                if (desc->isOneShotAction) {
                    executeOneShotTool(desc->id);
                } else if (desc->id == ToolId::JoinPieces && selection_.segments.size() == 2) {
                    joinSelectedSegments();
                } else if (desc->id == ToolId::CompareSegments && selection_.segments.size() == 2) {
                    compareSelectedSegments();
                } else if (desc->id == ToolId::EqualSegments && selection_.segments.size() >= 2) {
                    addEqualSegmentsConstraintFromSelection();
                }
                return true;
            }
        }

        // 2. Panel compare length also activates CompareSegments tool
        if (actionId == "panel:compare_length") {
            setActiveTool(ToolId::CompareSegments);
            if (selection_.segments.size() == 2) {
                compareSelectedSegments();
            }
            return true;
        }

        // 3. Tool-layer commands ("cmd:*")
        if (actionId == "cmd:toggle_sew_cut")    return toggleSewCutModeOnSelection();
        if (actionId == "cmd:swap_sew_cut")      return swapSewCutOnSelection();
        if (actionId == "cmd:convert_all_cut")   return convertAllPiecesToCutLine();
        if (actionId == "cmd:lock_piece")        return toggleLockSelectedPieces();
        if (actionId == "cmd:flip_h")            return flipSelectedPieces(true);
        if (actionId == "cmd:flip_v")            return flipSelectedPieces(false);
        if (actionId == "cmd:rot_seg_h")         return rotateSelectedSegmentAxis(true);
        if (actionId == "cmd:rot_seg_v")         return rotateSelectedSegmentAxis(false);
        if (actionId == "cmd:rotate_ccw_90")     return rotateSelectedPieces(-90.0);
        if (actionId == "cmd:rotate_cw_90")      return rotateSelectedPieces(90.0);
        if (actionId == "cmd:rotate_ccw_1")      return rotateSelectedPieces(-1.0);
        if (actionId == "cmd:rotate_ccw_5")      return rotateSelectedPieces(-5.0);
        if (actionId == "cmd:rotate_cw_1")       return rotateSelectedPieces(1.0);
        if (actionId == "cmd:rotate_cw_5")       return rotateSelectedPieces(5.0);
        if (actionId == "cmd:align_grain")       return alignSelectedPieceToGrainline();
        if (actionId == "cmd:reset_grain")       return resetSelectedGrainlineCenter();
        if (actionId == "cmd:copy")              return copySelectedPieces();
        if (actionId == "cmd:paste")             return pastePieces();
        if (actionId == "cmd:walk_dir")          return toggleWalkDirection();
        if (actionId == "cmd:walk_pivot_cw")     return pivotWalkPiece(5.0);
        if (actionId == "cmd:walk_pivot_ccw")    return pivotWalkPiece(-5.0);
        if (actionId == "cmd:walk_notch_both")   return addWalkNotch(true, true);
        if (actionId == "cmd:walk_notch_stat")   return addWalkNotch(true, false);
        if (actionId == "cmd:walk_notch_move")   return addWalkNotch(false, true);
        if (actionId == "cmd:solve_constraints") return solveAllConstraints();
        if (actionId == "cmd:separate_library")  return separateSelectedFromLibrary();

        // UI-owned commands & panels (e.g. preferences '\', undo/redo, panel toggles) -> let MainWindow handle
        return false;
    }

    return false;
}

// ============================================================================
// Round 5 complete 12-category Optitex PDS 19 actions
// ============================================================================
bool ToolManager::copySelectedPieces() {
    const auto& doc = history_.document();
    auto ids = targetPieceIdsForSelection(selection_, doc);
    if (ids.empty()) {
        setStatus("请先选择要复制的裁片。");
        return false;
    }
    clipboardPieces_.clear();
    for (EntityId id : ids) {
        if (const auto* pc = findPiecePtr(doc, id)) {
            clipboardPieces_.push_back(*pc);
        }
    }
    if (clipboardPieces_.empty()) return false;
    setStatus("已复制 " + std::to_string(clipboardPieces_.size()) + " 片裁片，按 Ctrl+V 粘贴。");
    return true;
}

bool ToolManager::pastePieces() {
    if (clipboardPieces_.empty()) {
        setStatus("剪贴板为空，请先选择裁片并按 Ctrl+C 复制。");
        return false;
    }
    std::vector<EntityId> newIds;
    bool ok = history_.executeFullMutation("paste_pieces", "粘贴裁片", [&](PatternDocument& d) {
        for (const auto& src : clipboardPieces_) {
            Piece copy = src;
            copy.id = d.allocId();
            copy.name = src.name + "_副本";
            copy.transform.translation += Vec2{30.0, 30.0};
            for (auto& cp : copy.boundary) cp.id = d.allocId();
            for (auto& nt : copy.notches) nt.id = d.allocId();
            for (auto& dh : copy.drillHoles) dh.id = d.allocId();
            for (auto& in : copy.internals) {
                in.id = d.allocId();
                for (auto& cp : in.points) cp.id = d.allocId();
            }
            for (auto& tx : copy.texts) tx.id = d.allocId();
            rebuildSeamOutline(copy);
            newIds.push_back(copy.id);
            d.pieces.push_back(std::move(copy));
        }
        return !newIds.empty();
    });
    if (ok) {
        selection_.clear();
        for (EntityId id : newIds) selection_.pieceIds.insert(id);
        rebuildSpatialIndex();
        setStatus("已粘贴 " + std::to_string(newIds.size()) + " 片裁片（偏移 +30mm）。");
    }
    return ok;
}

bool ToolManager::duplicateSelectedPiece() {
    return copySelectedPieces() && pastePieces();
}

bool ToolManager::arrangeWorkspace() {
    int count = 0;
    bool ok = history_.executeFullMutation("arrange_workspace", "按排工作区", [&](PatternDocument& d) {
        count = arrangeWorkspacePieces(d, 40.0, 1800.0);
        return count > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已整齐排列工作区全部 " + std::to_string(count) + " 片裁片（零重叠）。");
    }
    return ok;
}

bool ToolManager::cleanupSelectedPoints(double tolMm) {
    const auto& doc = history_.document();
    auto affected = targetPieceIdsForSelection(selection_, doc);
    if (affected.empty()) {
        for (const auto& pc : doc.pieces) {
            if (pc.visible) affected.push_back(pc.id);
        }
    }
    if (affected.empty()) return false;
    int totalRemoved = 0;
    bool ok = history_.executeMutation("cleanup_points", "清除多余控制点", affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) {
                totalRemoved += cleanupRedundantPoints(*pc, tolMm);
            }
        }
        return totalRemoved > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已清除 " + std::to_string(totalRemoved) + " 个共线冗余控制点。");
    } else {
        setStatus("未检测到多余共线控制点。");
    }
    return ok;
}

bool ToolManager::createPleatOnSelection(double depthMm, bool boxPleat) {
    if (selection_.segments.empty()) return false;
    auto sr = *selection_.segments.begin();
    EntityId newIn = kInvalidId;
    bool ok = history_.executeMutation("create_pleat", boxPleat ? "创建工字褶" : "创建生褶",
                                       {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        newIn = createPleat(*pc, sr.segIdx, 0.5, depthMm, boxPleat, d.nextId);
        return newIn != kInvalidId;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(std::string(boxPleat ? "已创建工字褶" : "已创建生褶") +
                  "（褶深 " + formatMm(depthMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::addPleatLineOnSelection() {
    if (selection_.segments.empty()) return false;
    auto sr = *selection_.segments.begin();
    EntityId lineId = kInvalidId;
    bool ok = history_.executeMutation("pleat_line", "添加生褶线", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc || pc->boundary.size() < 3) return false;
        int n = static_cast<int>(pc->boundary.size());
        int seg = ((sr.segIdx % n) + n) % n;
        Vec2 a = pc->boundary[seg].pos;
        Vec2 b = pc->boundary[(seg + 1) % n].pos;
        Vec2 mid = (a + b) * 0.5;
        Vec2 dir = (b - a).normalized();
        double sArea = polygonSignedArea(rawBoundaryPoints(*pc));
        Vec2 inward = (sArea >= 0.0) ? Vec2{-dir.y, dir.x} : Vec2{dir.y, -dir.x};
        lineId = addInternalLine(*pc, {mid, mid + inward * 80.0}, false,
                                 InternalKind::PleatLine, "生褶线", d.nextId);
        return lineId != kInvalidId;
    });
    if (ok) {
        selection_.internals.clear();
        selection_.internals.insert({sr.pieceId, lineId});
        rebuildSpatialIndex();
        setStatus("已添加生褶参考线。");
    }
    return ok;
}

bool ToolManager::closeSelectedDart() {
    const auto& doc = history_.document();
    if (!selection_.internals.empty()) {
        auto ref = *selection_.internals.begin();
        bool ok = history_.executeMutation("close_dart", "关闭死褶/省道", {ref.first}, [&](PatternDocument& d) {
            auto* pc = findPiecePtr(d, ref.first);
            return pc && closeDart(*pc, ref.second);
        });
        if (ok) {
            selection_.internals.clear();
            rebuildSpatialIndex();
            setStatus("已关闭选中死褶/省道。");
        }
        return ok;
    }
    // Fallback: close first dart found on selected piece
    auto pids = targetPieceIdsForSelection(selection_, doc);
    for (EntityId pid : pids) {
        if (const auto* pc = findPiecePtr(doc, pid)) {
            for (const auto& in : pc->internals) {
                if (in.kind == InternalKind::Dart) {
                    EntityId did = in.id;
                    bool ok = history_.executeMutation("close_dart", "关闭死褶/省道", {pid}, [&](PatternDocument& d) {
                        auto* p = findPiecePtr(d, pid);
                        return p && closeDart(*p, did);
                    });
                    if (ok) {
                        rebuildSpatialIndex();
                        setStatus("已关闭死褶/省道。");
                    }
                    return ok;
                }
            }
        }
    }
    return false;
}

bool ToolManager::addFullnessOnSelection(double spreadMm) {
    const auto& doc = history_.document();
    auto pids = targetPieceIdsForSelection(selection_, doc);
    if (pids.empty()) return false;
    EntityId pid = pids.front();
    const auto* pc = findPiecePtr(doc, pid);
    if (!pc) return false;
    BBox wb = pieceWorldBBox(*pc);
    Vec2 c = wb.center();
    return addFullnessSlash(pid, {c.x, wb.maxY + 5.0}, {c.x, wb.minY - 5.0}, spreadMm);
}

bool ToolManager::addFullnessSlash(EntityId pieceId, Vec2 worldStart, Vec2 worldEnd, double spreadMm) {
    bool ok = history_.executeMutation("add_fullness", "剪开加容位", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        Vec2 l1 = pc->transform.inverseApply(worldStart);
        Vec2 l2 = pc->transform.inverseApply(worldEnd);
        return addFullnessSlashSpread(*pc, l1, l2, spreadMm, d.nextId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成剪开加容位（展开 " + formatMm(spreadMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::closeSelectedHalfPiece() {
    const auto& doc = history_.document();
    EntityId pid = kInvalidId;
    int axisSeg = -1;
    if (!selection_.segments.empty()) {
        auto sr = *selection_.segments.begin();
        pid = sr.pieceId;
        axisSeg = sr.segIdx;
    } else if (!selection_.pieceIds.empty()) {
        pid = *selection_.pieceIds.begin();
        axisSeg = 0;
    }
    if (pid == kInvalidId || axisSeg < 0) return false;
    bool ok = history_.executeMutation("half_close", "关闭对称半片", {pid}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pid);
        return pc && closeHalfPiece(*pc, axisSeg, d.nextId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将裁片折叠关闭为对称半片。");
    }
    return ok;
}

bool ToolManager::convertSelectedInternalToSeam() {
    if (selection_.internals.empty()) return false;
    auto ref = *selection_.internals.begin();
    bool ok = history_.executeMutation("convert_internal_to_seam", "内部线转换为缝份", {ref.first}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, ref.first);
        return pc && convertInternalToSeam(*pc, ref.second, d.nextId);
    });
    if (ok) {
        selection_.internals.clear();
        rebuildSpatialIndex();
        setStatus("已将内部轮廓转换为缝份边界。");
    }
    return ok;
}

bool ToolManager::restoreSelectedPiecePosition() {
    const auto& doc = history_.document();
    auto affected = targetPieceIdsForSelection(selection_, doc);
    if (affected.empty()) return false;
    const auto& base = history_.baseSnapshot();
    bool ok = history_.executeMutation("restore_piece_pos", "复原之前位置", affected, [&](PatternDocument& d) {
        int restored = 0;
        for (EntityId pid : affected) {
            const auto* bp = findPiecePtr(base, pid);
            auto* cp = findPiecePtr(d, pid);
            if (bp && cp) {
                cp->transform = bp->transform;
                ++restored;
            }
        }
        return restored > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将选中裁片复位到初始底板位置。");
    }
    return ok;
}

bool ToolManager::setSelectedVerticalGrainline() {
    const auto& doc = history_.document();
    auto affected = targetPieceIdsForSelection(selection_, doc);
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("vertical_grainline", "设为垂直基线", affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) setVerticalGrainline(*pc);
        }
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将选中裁片布纹线设为垂直基线。");
    }
    return ok;
}

bool ToolManager::mirrorSelectedInternals() {
    if (selection_.segments.empty()) return false;
    auto sr = *selection_.segments.begin();
    int added = 0;
    bool ok = history_.executeMutation("mirror_internals", "沿选边镜像内部形状", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        added = mirrorInternalsAcrossSegment(*pc, sr.segIdx, d.nextId);
        return added > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已镜像复制 " + std::to_string(added) + " 个内部图元。");
    }
    return ok;
}

bool ToolManager::addNewRectanglePiece(const std::string& name, double widthMm, double heightMm,
                                       const std::string& fabric, double seamMm) {
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("new_rect_piece", "新建矩形裁片", [&](PatternDocument& d) {
        BBox docBox = documentWorldBBox(d);
        Piece pc = makeRectanglePiece(d.nextId, name.empty() ? "矩形裁片" : name,
                                      std::max(10.0, widthMm), std::max(10.0, heightMm),
                                      fabric.empty() ? "主布" : fabric, std::max(0.0, seamMm));
        if (docBox.valid()) {
            pc.transform.translation = {docBox.maxX + 60.0, docBox.minY};
        }
        newPid = pc.id;
        d.pieces.push_back(std::move(pc));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已新建矩形裁片：" + name + " (" + formatMm(widthMm) + "×" + formatMm(heightMm) + " mm)。");
    }
    return ok;
}

bool ToolManager::addNewCirclePiece(const std::string& name, double radiusMm,
                                    const std::string& fabric, double seamMm) {
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("new_circle_piece", "新建圆形裁片", [&](PatternDocument& d) {
        BBox docBox = documentWorldBBox(d);
        Piece pc = makeCirclePiece(d.nextId, name.empty() ? "圆形裁片" : name,
                                   std::max(5.0, radiusMm),
                                   fabric.empty() ? "主布" : fabric, std::max(0.0, seamMm), 32);
        if (docBox.valid()) {
            pc.transform.translation = {docBox.maxX + radiusMm + 60.0, docBox.minY + radiusMm};
        }
        newPid = pc.id;
        d.pieces.push_back(std::move(pc));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已新建圆形裁片：" + name + " (R=" + formatMm(radiusMm) + " mm)。");
    }
    return ok;
}

// ============================================================================
// Round 6: internal closed-shape seam F5, fabric colors & cursor companion hint
// ============================================================================
bool ToolManager::toggleInternalSeamModeOnSelection() {
    const auto& doc = history_.document();
    std::vector<std::pair<EntityId, EntityId>> targets;

    if (!selection_.internals.empty()) {
        for (const auto& [pid, iid] : selection_.internals) {
            if (const auto* pc = findPiecePtr(doc, pid)) {
                for (const auto& in : pc->internals) {
                    if (in.id == iid && in.closed && in.seamAllowance > 1e-4) {
                        targets.emplace_back(pid, iid);
                        break;
                    }
                }
            }
        }
    } else {
        auto pids = targetPieceIdsForSelection(selection_, doc);
        if (pids.empty()) {
            for (const auto& pc : doc.pieces) {
                if (pc.visible) pids.push_back(pc.id);
            }
        }
        for (EntityId pid : pids) {
            if (const auto* pc = findPiecePtr(doc, pid)) {
                for (const auto& in : pc->internals) {
                    if (in.closed && in.seamAllowance > 1e-4) {
                        targets.emplace_back(pid, in.id);
                    }
                }
            }
        }
    }
    if (targets.empty()) return false;

    std::set<EntityId> pidSet;
    for (const auto& [pid, _] : targets) pidSet.insert(pid);
    std::vector<EntityId> affected(pidSet.begin(), pidSet.end());

    int cutCnt = 0;
    int sewCnt = 0;
    bool ok = history_.executeMutation("toggle_internal_seam_f5", "切换内部图形内外缝边",
                                       affected, [&](PatternDocument& d) {
        int changed = 0;
        for (const auto& [pid, iid] : targets) {
            if (auto* pc = findPiecePtr(d, pid); pc && toggleInternalSewCutMode(*pc, iid)) {
                ++changed;
                for (const auto& in : pc->internals) {
                    if (in.id == iid) {
                        if (in.isCutLinePrimary) ++cutCnt;
                        else ++sewCnt;
                        break;
                    }
                }
            }
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已切换 " + std::to_string(cutCnt + sewCnt) + " 个闭合内部图形内外缝边（毛样主线 " +
                  std::to_string(cutCnt) + " / 净样主线 " + std::to_string(sewCnt) + "）。");
    }
    return ok;
}

bool ToolManager::setFabricColor(const std::string& fabricType, const std::string& hexColor) {
    if (fabricType.empty() || hexColor.empty()) return false;
    bool ok = history_.executeFullMutation("set_fabric_color", "设置面料颜色：" + fabricType,
                                           [&](PatternDocument& d) {
        auto it = d.fabricColors.find(fabricType);
        if (it != d.fabricColors.end() && it->second == hexColor) return false;
        d.fabricColors[fabricType] = hexColor;
        return true;
    });
    if (ok) {
        setStatus("已将面料【" + fabricType + "】颜色设为 " + hexColor + "。");
    }
    return ok;
}

bool ToolManager::resetFabricColor(const std::string& fabricType) {
    if (fabricType.empty()) return false;
    bool ok = history_.executeFullMutation("reset_fabric_color", "恢复面料默认色：" + fabricType,
                                           [&](PatternDocument& d) {
        return d.fabricColors.erase(fabricType) > 0;
    });
    if (ok) {
        setStatus("已恢复面料【" + fabricType + "】为默认配色。");
    }
    return ok;
}

std::string ToolManager::activeToolCursorHint() const {
    if (activeTool_ == ToolId::WalkPiece) {
        if (!isWalkPairActive()) {
            return (walkMovePieceId_ == kInvalidId)
                       ? "步行 (W) · 单击移动片起点"
                       : "步行 (W) · 单击固定片贴合";
        }
        return "步行 (W) · 单击边走动 · Ctrl+W 选项";
    }
    if (activeTool_ == ToolId::MovePoint) {
        if (clickMoveActive_) return "移动点 (M) · 再次单击确认 · 右键取消";
        return "移动点 (M) · 单击拾取点或拖拽";
    }
    if (activeTool_ == ToolId::CutPiece) {
        return pendingDraftWorld_.empty() ? "剪开 (C) · 单击轮廓起点" : "剪开 (C) · 单击轮廓终点";
    }
    if (activeTool_ == ToolId::InternalLine) {
        return pendingDraftWorld_.empty() ? "内部线 (D) · 单击落下起点" : "内部线 (D) · 继续点选，右键完成";
    }
    if (activeTool_ == ToolId::AddFullness) {
        return pendingDraftWorld_.empty() ? "加容位 · 单击剪开起点" : "加容位 · 单击剪开终点";
    }
    if (activeTool_ == ToolId::Select) {
        return "选择 (Z) · 框选或单击图元";
    }
    if (const auto* desc = findToolDescriptor(activeTool_)) {
        std::string s = desc->nameZh;
        if (desc->shortcut && desc->shortcut[0] != '\0') {
            s += " (" + std::string(desc->shortcut) + ")";
        }
        s += " · ";
        if (activeTool_ == ToolId::MultiMove) s += "拉框多选并拖动";
        else if (activeTool_ == ToolId::AddPoint) s += "单击轮廓边加点";
        else if (activeTool_ == ToolId::AddNotch) s += "单击轮廓边加刀口";
        else if (activeTool_ == ToolId::SeamAllowance) s += "单击边或片设缝份";
        else if (activeTool_ == ToolId::JoinPieces) s += "依次单击两片拼合边";
        else if (activeTool_ == ToolId::RotatePiece) s += "拖动旋转裁片";
        else if (activeTool_ == ToolId::MeasureDistance) s += "拖动测量两点距离";
        else if (activeTool_ == ToolId::CompareSegments) s += "依次单击两条对比边";
        else if (activeTool_ == ToolId::CreatePleat) s += "单击轮廓边建褶";
        else if (activeTool_ == ToolId::SeamCornerTool) s += "单击顶点设工业缝角(Shift循环)";
        else if (activeTool_ == ToolId::MatchSeam) s += (pendingMatchSeamPieceId_ == kInvalidId ? "单击源边/源片" : "单击目标边/目标片");
        else if (activeTool_ == ToolId::DartPivot) s += (pendingDraftWorld_.empty() ? "单击省尖枢轴或已有省道" : "单击目标轮廓边");
        else if (activeTool_ == ToolId::DartMulti) s += "单击轮廓边批量生成省道";
        else if (activeTool_ == ToolId::DartFan) s += (pendingDraftWorld_.empty() ? "单击铰链点" : "单击展省目标，右键完成");
        else if (activeTool_ == ToolId::PleatMulti) s += "单击轮廓边批量建褶";
        else if (activeTool_ == ToolId::PleatToggle) s += "单击裁片/褶皱切换开闭褶";
        else if (activeTool_ == ToolId::NotchAlongSeg) s += "单击轮廓边均布刀口";
        else if (activeTool_ == ToolId::ButtonAlongSeg) s += "单击轮廓边均布钮位";
        else if (activeTool_ == ToolId::TracePiece) s += "依次选轮廓边，右键建片";
        else if (activeTool_ == ToolId::FoldPiece) s += (pendingDraftWorld_.empty() ? "单击折线起点" : "单击折线终点");
        else if (activeTool_ == ToolId::TrimInternal) s += "单击内部线修剪(Shift连接)";
        else if (activeTool_ == ToolId::ScalePiece) s += "单击裁片或输入X%/Y%缩放";
        else if (activeTool_ == ToolId::WalkSegments) s += (multiWalkPhase_ == 0 ? "选移动链(右键确认)" : (multiWalkPhase_ == 1 ? "选固定链开始步行" : "单击固定链走动"));
        else if (activeTool_ == ToolId::EqualSegments) s += "依次单击多条等长边";
        else if (activeTool_ == ToolId::PointConnection) s += (pendingConnPieceA_ == kInvalidId ? "单击顶点 A" : "单击跨片顶点 B");
        else if (activeTool_ == ToolId::SegmentLength) s += "选边后底部输入目标长度";
        else if (activeTool_ == ToolId::TrackLineTool) s += "单击保存痕迹线(Shift清空)";
        else if (activeTool_ == ToolId::ChamferCorner) s += "单击顶点切角倒角";
        else if (activeTool_ == ToolId::SubsegmentMove) s += (subsegStartIdx_ < 0 ? "单击子段起点" : (subsegEndIdx_ < 0 ? "单击子段终点" : "拖动平移(Shift旋转)"));
        else if (activeTool_ == ToolId::AlignByLine) s += (pendingDraftWorld_.empty() ? "单击参考线起点" : "单击参考线终点");
        else if (activeTool_ == ToolId::SelectSegment) s += "单击或框选轮廓线段";
        else if (activeTool_ == ToolId::SelectInternal) s += "单击或框选内部图元";
        else s += "按提示单击画布";
        return s;
    }
    return "选择 (Z) · 框选或单击图元";
}

// ============================================================================
// Tier 2 Full 2D Industrial CAD Actions (Tools 48..75 + Constraints & Lock)
// ============================================================================

bool ToolManager::applySeamCorner(CornerType type, double paramMm) {
    defaultCornerType = type;
    defaultSeamCornerParamMm = std::max(0.0, paramMm);
    const auto& doc = history_.document();

    if (!selection_.points.empty()) {
        std::map<EntityId, std::vector<EntityId>> byPiece;
        for (const auto& pr : selection_.points) byPiece[pr.pieceId].push_back(pr.pointId);
        std::vector<EntityId> affected;
        for (const auto& [pid, _] : byPiece) affected.push_back(pid);

        bool ok = history_.executeMutation("seam_corner",
                                           std::string("设置工业缝角：") + cornerTypeNameZh(type),
                                           affected, [&](PatternDocument& d) {
            int changed = 0;
            for (const auto& [pid, ptIds] : byPiece) {
                if (auto* pc = findPiecePtr(d, pid)) {
                    for (EntityId ptId : ptIds) {
                        int idx = findPointIndexById(*pc, ptId);
                        if (idx >= 0 && setCornerType(*pc, idx, type, defaultSeamCornerParamMm)) {
                            ++changed;
                        }
                    }
                }
            }
            return changed > 0;
        });
        if (ok) {
            rebuildSpatialIndex();
            setStatus(std::string("已将选中顶点缝角设为【") + cornerTypeNameZh(type) + "】。");
        }
        return ok;
    }

    auto pids = targetPieceIdsForSelection(selection_, doc);
    if (pids.empty()) return false;
    bool ok = history_.executeMutation("seam_corner_piece",
                                       std::string("整片设置工业缝角：") + cornerTypeNameZh(type),
                                       pids, [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : pids) {
            if (auto* pc = findPiecePtr(d, pid)) {
                for (int i = 0; i < static_cast<int>(pc->boundary.size()); ++i) {
                    if (!pc->boundary[i].isCurve && setCornerType(*pc, i, type, defaultSeamCornerParamMm)) {
                        ++changed;
                    }
                }
            }
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(std::string("已将选中裁片角点统一设为【") + cornerTypeNameZh(type) + "】。");
    }
    return ok;
}

bool ToolManager::copySeamBetweenSegments(EntityId srcPieceId, int srcSeg,
                                          EntityId dstPieceId, int dstSeg) {
    bool ok = history_.executeMutation("copy_seam", "复制/匹配线段缝份", {dstPieceId}, [&](PatternDocument& d) {
        const auto* src = findPiecePtr(d, srcPieceId);
        auto* dst = findPiecePtr(d, dstPieceId);
        if (!src || !dst) return false;
        return copySeamAllowance(*src, srcSeg, *dst, dstSeg);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成线段缝份复制与匹配。");
    }
    return ok;
}

bool ToolManager::matchSeamBetweenPieces(EntityId srcPieceId, EntityId dstPieceId) {
    bool ok = history_.executeMutation("match_seam", "整片匹配缝份", {dstPieceId}, [&](PatternDocument& d) {
        const auto* src = findPiecePtr(d, srcPieceId);
        auto* dst = findPiecePtr(d, dstPieceId);
        if (!src || !dst) return false;
        return matchSeamAllowance(*src, *dst);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将源裁片缝份参数匹配复制到目标裁片。");
    }
    return ok;
}

bool ToolManager::matchSeamOnSelection() {
    if (selection_.segments.size() >= 2) {
        auto it = selection_.segments.begin();
        SegmentRef a = *it++;
        SegmentRef b = *it;
        return copySeamBetweenSegments(a.pieceId, a.segIdx, b.pieceId, b.segIdx);
    }
    if (selection_.pieceIds.size() >= 2) {
        auto it = selection_.pieceIds.begin();
        EntityId a = *it++;
        EntityId b = *it;
        return matchSeamBetweenPieces(a, b);
    }
    return false;
}

bool ToolManager::convertSelectedSeamToInternal() {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("seam_to_internal", "缝份转为内部线", affected, [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid); pc && convertSeamToInternal(*pc, d.nextId)) ++changed;
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将选中裁片缝份外廓提取为内部线。");
    }
    return ok;
}

bool ToolManager::adjustSelectedSeamForLining(double hemReduceMm, double sideAdjustMm) {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("adjust_seam_lining", "里布缝份自动减缩调整",
                                       affected, [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid); pc && adjustSeamForLining(*pc, hemReduceMm, sideAdjustMm)) {
                ++changed;
            }
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成里布缝份调整（下摆 " + formatMm(hemReduceMm) + " / 侧缝 " + formatMm(sideAdjustMm) + " mm）。");
    }
    return ok;
}

int ToolManager::recalculateAllDocumentSeams() {
    int count = 0;
    bool ok = history_.executeFullMutation("recalc_all_seams", "重算全部裁片缝份", [&](PatternDocument& d) {
        count = recalculateAllSeams(d);
        return count > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已重算全部 " + std::to_string(count) + " 片裁片的缝份轮廓与自交清理。");
    }
    return count;
}

bool ToolManager::createDartWithCapOnSelection(double widthMm, double depthMm, DartFoldDir foldDir) {
    if (selection_.segments.empty()) return false;
    defaultDartWidthMm = std::max(2.0, widthMm);
    defaultDartDepthMm = std::max(5.0, depthMm);
    defaultDartFoldDir = foldDir;
    auto sr = *selection_.segments.begin();
    EntityId did = kInvalidId;
    bool ok = history_.executeMutation("create_dart_cap", "创建带省帽省道", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        did = createDartWithCap(*pc, sr.segIdx, 0.5, defaultDartWidthMm, defaultDartDepthMm, foldDir, d.nextId);
        return did != kInvalidId;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已创建带省帽省道 (宽 " + formatMm(defaultDartWidthMm) + " / 深 " + formatMm(defaultDartDepthMm) + " mm)。");
    }
    return ok;
}

bool ToolManager::createDartByPivotAt(EntityId pieceId, Vec2 pivotWorld,
                                      int targetSegIdx, double targetT, double openAngleDeg) {
    defaultDartOpenAngleDeg = openAngleDeg;
    bool ok = history_.executeMutation("dart_pivot", "枢轴建省", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        Vec2 pivotLocal = pc->transform.inverseApply(pivotWorld);
        return createDartByPivot(*pc, pivotLocal, targetSegIdx, targetT, openAngleDeg, d.nextId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成枢轴建省（张开角 " + formatMm(openAngleDeg) + "°）。");
    }
    return ok;
}

bool ToolManager::rotateDartRigidOnPiece(EntityId pieceId, EntityId dartId,
                                         int targetSegIdx, double targetT, DartFoldDir foldDir) {
    bool ok = history_.executeMutation("rotate_dart_rigid", "刚体转省", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        return rotateDartRigid(*pc, dartId, targetSegIdx, targetT, foldDir, d.nextId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成刚体旋转转省并生成新省帽。");
    }
    return ok;
}

bool ToolManager::closeOrReopenDartRigid(EntityId pieceId, EntityId dartId) {
    bool closedAfter = false;
    bool ok = history_.executeMutation("toggle_dart_rigid", "收省/展省切换", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        for (const auto& ds : pc->darts) {
            if (ds.id == dartId) {
                if (ds.isClosed) {
                    closedAfter = false;
                    return reopenDartRigid(*pc, dartId, d.nextId);
                } else {
                    closedAfter = true;
                    return closeDartRigid(*pc, dartId);
                }
            }
        }
        return false;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(closedAfter ? "已收省闭合该省道。" : "已重新展开该省道并重建省帽。");
    }
    return ok;
}

bool ToolManager::createMultipleDartsOnSelection(int count, double widthMm, double depthMm, DartFoldDir foldDir) {
    if (selection_.segments.empty()) return false;
    defaultMultiDartCount = std::max(1, count);
    defaultDartWidthMm = std::max(2.0, widthMm);
    defaultDartDepthMm = std::max(5.0, depthMm);
    defaultDartFoldDir = foldDir;
    auto sr = *selection_.segments.begin();
    size_t created = 0;
    bool ok = history_.executeMutation("dart_multi", "批量生成多省道", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        auto ids = createMultipleDarts(*pc, sr.segIdx, defaultMultiDartCount,
                                       defaultDartWidthMm, defaultDartDepthMm, foldDir, d.nextId);
        created = ids.size();
        return !ids.empty();
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已沿轮廓边批量生成 " + std::to_string(created) + " 条省道。");
    }
    return ok;
}

bool ToolManager::fanSpreadDartsOnPiece(EntityId pieceId, Vec2 hingeWorld,
                                        const std::vector<Vec2>& slashTargetsWorld, double totalSpreadMm) {
    if (slashTargetsWorld.empty()) return false;
    defaultFanSpreadMm = totalSpreadMm;
    bool ok = history_.executeMutation("dart_fan", "扇形展省(FAN)", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        Vec2 hingeLocal = pc->transform.inverseApply(hingeWorld);
        std::vector<Vec2> targetsLocal;
        targetsLocal.reserve(slashTargetsWorld.size());
        for (const auto& w : slashTargetsWorld) {
            targetsLocal.push_back(pc->transform.inverseApply(w));
        }
        return fanSpreadDarts(*pc, hingeLocal, targetsLocal, totalSpreadMm, d.nextId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成扇形展省（总展开量 " + formatMm(totalSpreadMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::archAndCutSelectedDart(double archBulgeMm) {
    const auto& doc = history_.document();
    auto pids = targetPieceIdsForSelection(selection_, doc);
    if (pids.empty()) return false;
    EntityId pid = pids.front();
    const auto* pc = findPiecePtr(doc, pid);
    if (!pc || pc->darts.empty()) return false;
    EntityId dartId = pc->darts.back().id;
    bool ok = history_.executeMutation("arch_cut_dart", "省道弧化剪省", {pid}, [&](PatternDocument& d) {
        auto* p = findPiecePtr(d, pid);
        return p && archAndCutDart(*p, dartId, archBulgeMm, d.nextId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成省道弧化与剪省处理。");
    }
    return ok;
}

bool ToolManager::removeSelectedDartExcess() {
    const auto& doc = history_.document();
    auto pids = targetPieceIdsForSelection(selection_, doc);
    if (pids.empty()) return false;
    EntityId pid = pids.front();
    const auto* pc = findPiecePtr(doc, pid);
    if (!pc || pc->darts.empty()) return false;
    EntityId dartId = pc->darts.back().id;
    bool ok = history_.executeMutation("remove_dart_excess", "修剪省余量", {pid}, [&](PatternDocument& d) {
        auto* p = findPiecePtr(d, pid);
        return p && removeDartExcess(*p, dartId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已修剪选中省道多余余量。");
    }
    return ok;
}

bool ToolManager::createPleatWithCapOnSelection(PleatKind kind, double topDepthMm,
                                                double bottomDepthMm, bool foldRight) {
    if (selection_.segments.empty()) return false;
    defaultPleatKind = kind;
    defaultPleatDepthMm = std::max(1.0, topDepthMm);
    defaultPleatBottomDepthMm = std::max(0.0, bottomDepthMm);
    defaultPleatFoldRight = foldRight;
    auto sr = *selection_.segments.begin();
    EntityId plId = kInvalidId;
    bool ok = history_.executeMutation("create_pleat_cap", "创建参数化褶皱与褶帽",
                                       {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        plId = createPleatWithCap(*pc, sr.segIdx, 0.5, kind, defaultPleatDepthMm,
                                  defaultPleatBottomDepthMm, foldRight, d.nextId);
        return plId != kInvalidId;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已创建带褶帽参数化褶皱（上褶深 " + formatMm(defaultPleatDepthMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::createMultiplePleatsOnSelection(int count, PleatKind kind,
                                                  double depthMm, double spacingMm, bool foldRight) {
    if (selection_.segments.empty()) return false;
    defaultMultiPleatCount = std::max(1, count);
    defaultPleatKind = kind;
    defaultPleatDepthMm = std::max(1.0, depthMm);
    defaultPleatSpacingMm = std::max(2.0, spacingMm);
    defaultPleatFoldRight = foldRight;
    auto sr = *selection_.segments.begin();
    size_t created = 0;
    bool ok = history_.executeMutation("pleat_multi", "批量生成多褶皱", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        auto ids = createMultiplePleats(*pc, sr.segIdx, defaultMultiPleatCount, kind,
                                        defaultPleatDepthMm, defaultPleatSpacingMm, foldRight, d.nextId);
        created = ids.size();
        return !ids.empty();
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已沿轮廓边批量生成 " + std::to_string(created) + " 个褶皱。");
    }
    return ok;
}

bool ToolManager::toggleSelectedPleat(EntityId pleatId) {
    const auto& doc = history_.document();
    auto pids = targetPieceIdsForSelection(selection_, doc);
    if (pids.empty()) return false;
    EntityId pid = pids.front();
    const auto* pc = findPiecePtr(doc, pid);
    if (!pc || pc->pleats.empty()) return false;
    EntityId targetPleat = (pleatId != kInvalidId) ? pleatId : pc->pleats.back().id;
    bool isOpenAfter = true;
    bool ok = history_.executeMutation("pleat_toggle", "开/闭褶状态切换", {pid}, [&](PatternDocument& d) {
        auto* p = findPiecePtr(d, pid);
        if (!p) return false;
        if (!togglePleatOpenClosed(*p, targetPleat, d.nextId)) return false;
        for (const auto& pl : p->pleats) {
            if (pl.id == targetPleat) { isOpenAfter = pl.isOpen; break; }
        }
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(isOpenAfter ? "已切换为【展开褶】状态（含褶帽轮廓）。" : "已切换为【闭合褶】预览状态。");
    }
    return ok;
}

bool ToolManager::addFullnessTwoEndSlash(EntityId pieceId, Vec2 worldStart, Vec2 worldEnd,
                                         double spreadStartMm, double spreadEndMm) {
    bool ok = history_.executeMutation("fullness_two_end", "双端不等量加容位", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        Vec2 l1 = pc->transform.inverseApply(worldStart);
        Vec2 l2 = pc->transform.inverseApply(worldEnd);
        return addFullnessTwoEnd(*pc, l1, l2, spreadStartMm, spreadEndMm, d.nextId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成双端加容位（起点 " + formatMm(spreadStartMm) + " / 终点 " + formatMm(spreadEndMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::addNotchesAlongSelectedSegment(int count, NotchType type, double depthMm, double widthMm,
                                                 double startMarginMm, double endMarginMm) {
    if (selection_.segments.empty()) return false;
    defaultNotchAlongCount = std::max(1, count);
    auto sr = *selection_.segments.begin();
    size_t added = 0;
    bool ok = history_.executeMutation("notch_along_seg", "沿线均布刀口", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        auto ids = addNotchesAlongSegment(*pc, sr.segIdx, defaultNotchAlongCount, type,
                                          depthMm, widthMm, startMarginMm, endMarginMm, d.nextId);
        added = ids.size();
        return !ids.empty();
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已沿轮廓边均布添加 " + std::to_string(added) + " 个对位刀口。");
    }
    return ok;
}

bool ToolManager::addButtonsAlongSelectedSegment(int count, double radiusMm, double insetMm,
                                                 double startMarginMm, double endMarginMm) {
    if (selection_.segments.empty()) return false;
    defaultButtonAlongCount = std::max(1, count);
    defaultButtonInsetMm = insetMm;
    auto sr = *selection_.segments.begin();
    size_t added = 0;
    bool ok = history_.executeMutation("button_along_seg", "沿线均布钮位", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        auto ids = addButtonsAlongSegment(*pc, sr.segIdx, defaultButtonAlongCount, radiusMm,
                                          insetMm, startMarginMm, endMarginMm, d.nextId);
        added = ids.size();
        return !ids.empty();
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已沿轮廓边均布添加 " + std::to_string(added) + " 个钮位钻孔。");
    }
    return ok;
}

bool ToolManager::addTextAlongSelectedSegment(const std::string& text, double fontSizeMm,
                                              double offsetMm, double t) {
    if (selection_.segments.empty() || text.empty()) return false;
    auto sr = *selection_.segments.begin();
    EntityId tid = kInvalidId;
    bool ok = history_.executeMutation("text_along_seg", "沿边添加工艺文字", {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        if (!pc) return false;
        tid = addTextAlongSegment(*pc, sr.segIdx, t, text, fontSizeMm, offsetMm, d.nextId);
        return tid != kInvalidId;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已沿选定轮廓边添加文字：" + text);
    }
    return ok;
}

bool ToolManager::commitTracePiece() {
    auto chain = pendingTraceChain_;
    pendingTraceChain_.clear();
    preview_.hasRubberBand = false;
    preview_.rubberPoints.clear();
    return tracePieceFromChain(chain);
}

bool ToolManager::tracePieceFromChain(const std::vector<SegmentTarget>& chain) {
    if (chain.empty()) return false;
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("trace_piece", "描绘边界建新片", [&](PatternDocument& d) {
        auto traced = tracePieceFromSegments(d, chain, d.nextId);
        if (!traced.has_value()) return false;
        traced->transform.translation += Vec2{40.0, 20.0};
        newPid = traced->id;
        d.pieces.push_back(std::move(*traced));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已按描绘边界成功提取独立新裁片。");
    } else {
        setStatus("描绘线段不足以构成有效闭合区域，请重选。");
    }
    return ok;
}

bool ToolManager::foldPieceAlongTwoPoints(EntityId pieceId, Vec2 worldA, Vec2 worldB, bool foldLeftSide) {
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("fold_piece", "沿线对折纸样", [&](PatternDocument& d) {
        const auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        Vec2 lA = pc->transform.inverseApply(worldA);
        Vec2 lB = pc->transform.inverseApply(worldB);
        auto folded = foldPieceAlongLine(*pc, lA, lB, foldLeftSide, d.nextId);
        if (!folded.has_value()) return false;
        folded->transform.translation += Vec2{50.0, 0.0};
        newPid = folded->id;
        d.pieces.push_back(std::move(*folded));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已沿折线对折生成对称纸样。");
    } else {
        setStatus("折线未有效穿过裁片，请重新拉出对折线。");
    }
    return ok;
}

bool ToolManager::trimSelectedInternal() {
    if (selection_.internals.empty()) return false;
    auto ref = *selection_.internals.begin();
    bool ok = history_.executeMutation("trim_internal", "修剪内部线至边界", {ref.first}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, ref.first);
        return pc && trimInternalAtBoundary(*pc, ref.second);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将内部线超出轮廓的部分修剪干净。");
    }
    return ok;
}

bool ToolManager::joinSelectedOpenInternals(double tolMm) {
    if (selection_.internals.size() < 2) return false;
    auto it = selection_.internals.begin();
    auto a = *it++;
    auto b = *it;
    if (a.first != b.first) return false;
    bool ok = history_.executeMutation("join_internals", "连接开放内部线", {a.first}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, a.first);
        return pc && joinOpenInternals(*pc, a.second, b.second, tolMm);
    });
    if (ok) {
        selection_.internals.clear();
        selection_.internals.insert(a);
        rebuildSpatialIndex();
        setStatus("已将两条开放内部线首尾合并连接。");
    }
    return ok;
}

bool ToolManager::scaleSelectedPieces(double scaleXPercent, double scaleYPercent,
                                      bool preserveNotches, bool preserveDrills) {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    defaultScaleXPercent = scaleXPercent;
    defaultScaleYPercent = scaleYPercent;
    bool ok = history_.executeMutation("scale_piece",
                                       "缩水率缩放 " + formatMm(scaleXPercent) + "% × " + formatMm(scaleYPercent) + "%",
                                       affected, [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid);
                pc && scalePieceWithShrinkage(*pc, scaleXPercent, scaleYPercent, preserveNotches, preserveDrills)) {
                ++changed;
            }
        }
        return changed > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已完成缩水率缩放（X " + formatMm(scaleXPercent) + "% / Y " + formatMm(scaleYPercent) + "%）。");
    }
    return ok;
}

bool ToolManager::startMultiSegmentWalk(const std::vector<SegmentTarget>& stationaryChain,
                                        const std::vector<SegmentTarget>& walkingChain) {
    if (stationaryChain.empty() || walkingChain.empty()) return false;
    multiWalkStatChain_ = stationaryChain;
    multiWalkMoveChain_ = walkingChain;
    multiWalkArcMm_ = 0.0;
    multiWalkPhase_ = 2;
    activeTool_ = ToolId::WalkSegments;
    updateMultiWalkPreview();
    return preview_.hasWalkGhost;
}

bool ToolManager::stepMultiSegmentWalk(double deltaArcMm) {
    if (!isMultiWalkActive()) return false;
    multiWalkArcMm_ += deltaArcMm;
    updateMultiWalkPreview();
    return preview_.hasWalkGhost;
}

bool ToolManager::addEqualSegmentsConstraintFromSelection(const std::string& name, double tolMm) {
    if (selection_.segments.size() < 2) return false;
    std::vector<SegmentTarget> targets;
    targets.reserve(selection_.segments.size());
    for (const auto& sr : selection_.segments) {
        targets.push_back({sr.pieceId, sr.segIdx, false});
    }
    return addEqualSegmentsConstraint(targets, name, tolMm);
}

bool ToolManager::addEqualSegmentsConstraint(const std::vector<SegmentTarget>& targets,
                                             const std::string& name, double tolMm) {
    if (targets.size() < 2) return false;
    EntityId cid = kInvalidId;
    ConstraintSolveResult solveRes;
    bool ok = history_.executeFullMutation("equal_segments", "建立相等线段约束", [&](PatternDocument& d) {
        std::string cname = name.empty()
                                ? ("等长约束 #" + std::to_string(d.equalConstraints.size() + 1))
                                : name;
        cid = addEqualSegmentConstraint(d, cname, targets, tolMm);
        if (cid == kInvalidId) return false;
        solveRes = solveConstraints(d, targets.front().pieceId);
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已建立相等线段约束（共 " + std::to_string(targets.size()) +
                  " 段，最大残差 " + formatMm(solveRes.maxResidualMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::addPointConnection(EntityId pieceA, EntityId ptA,
                                     EntityId pieceB, EntityId ptB, const std::string& name) {
    if (pieceA == kInvalidId || ptA == kInvalidId || pieceB == kInvalidId || ptB == kInvalidId) return false;
    EntityId cid = kInvalidId;
    ConstraintSolveResult solveRes;
    bool ok = history_.executeFullMutation("point_connection", "建立跨片点连接约束", [&](PatternDocument& d) {
        std::string cname = name.empty()
                                ? ("点连接 #" + std::to_string(d.pointConnections.size() + 1))
                                : name;
        cid = addPointConnectionConstraint(d, cname, pieceA, ptA, pieceB, ptB);
        if (cid == kInvalidId) return false;
        solveRes = solveConstraints(d, pieceA);
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已建立跨片点连接约束并自动对齐（残差 " + formatMm(solveRes.maxResidualMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::removeConstraintById(EntityId constraintId) {
    if (constraintId == kInvalidId) return false;
    bool ok = history_.executeFullMutation("remove_constraint", "删除跨片约束", [&](PatternDocument& d) {
        return removeConstraint(d, constraintId);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已删除指定跨片约束。");
    }
    return ok;
}

bool ToolManager::solveAllConstraints(EntityId driverPieceId) {
    ConstraintSolveResult res;
    bool ok = history_.executeFullMutation("solve_constraints", "全局求解跨片约束", [&](PatternDocument& d) {
        if (d.equalConstraints.empty() && d.pointConnections.empty()) return false;
        res = solveConstraints(d, driverPieceId);
        return true;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus(std::string("跨片约束求解完成：迭代 ") + std::to_string(res.iterations) +
                  " 次，最大残差 " + formatMm(res.maxResidualMm) + " mm。");
    }
    return ok;
}

bool ToolManager::setSelectedSegmentLength(double newLengthMm, bool moveEndPoint) {
    if (selection_.segments.empty() || newLengthMm <= 0.1) return false;
    auto sr = *selection_.segments.begin();
    bool ok = history_.executeMutation("segment_length", "精确修改段长至 " + formatMm(newLengthMm) + "mm",
                                       {sr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, sr.pieceId);
        return pc && setSegmentLengthExact(*pc, sr.segIdx, newLengthMm, moveEndPoint);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已精确修改线段长度为 " + formatMm(newLengthMm) + " mm。");
    }
    return ok;
}

bool ToolManager::saveTrackLineOnSelection(const std::string& label) {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("save_track_line", "保存轮廓痕迹线对比", affected, [&](PatternDocument& d) {
        int saved = 0;
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) {
                std::string lbl = label.empty()
                                      ? ("痕迹 #" + std::to_string(pc->trackLines.size() + 1))
                                      : label;
                if (savePieceTrackLine(*pc, lbl, d.nextId) != kInvalidId) ++saved;
            }
        }
        return saved > 0;
    });
    if (ok) {
        setStatus("已为选中裁片保存轮廓痕迹线虚影，便于修改前后叠加对比。");
    }
    return ok;
}

bool ToolManager::clearTrackLinesOnSelection() {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeMutation("clear_track_lines", "清空轮廓痕迹线", affected, [&](PatternDocument& d) {
        int cleared = 0;
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid); pc && !pc->trackLines.empty()) {
                clearPieceTrackLines(*pc);
                ++cleared;
            }
        }
        return cleared > 0;
    });
    if (ok) {
        setStatus("已清空选中裁片的痕迹线对比快照。");
    }
    return ok;
}

bool ToolManager::chamferSelectedCorner(double cutDistMm) {
    if (selection_.points.empty() || cutDistMm <= 0.1) return false;
    defaultChamferDistMm = cutDistMm;
    auto pr = *selection_.points.begin();
    bool ok = history_.executeMutation("chamfer_corner", "切角倒角 " + formatMm(cutDistMm) + "mm",
                                       {pr.pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pr.pieceId);
        if (!pc) return false;
        int idx = findPointIndexById(*pc, pr.pointId);
        return idx >= 0 && chamferCorner(*pc, idx, cutDistMm, d.nextId);
    });
    if (ok) {
        selection_.points.clear();
        rebuildSpatialIndex();
        setStatus("已完成平直切角倒角 (" + formatMm(cutDistMm) + " mm)。");
    }
    return ok;
}

bool ToolManager::moveSelectedSubsegment(EntityId pieceId, int startIdx, int endIdx, Vec2 worldDelta) {
    bool ok = history_.executeMutation("subsegment_move", "平移轮廓子段", {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc) return false;
        Vec2 localDelta = worldDeltaToLocal(*pc, {0.0, 0.0}, worldDelta);
        return moveSubsegment(*pc, startIdx, endIdx, localDelta);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已平移轮廓子段 (ΔX " + formatMm(worldDelta.x) + ", ΔY " + formatMm(worldDelta.y) + " mm)。");
    }
    return ok;
}

bool ToolManager::rotateSelectedSubsegment(EntityId pieceId, int startIdx, int endIdx, double deltaDeg) {
    bool ok = history_.executeMutation("subsegment_rotate", "旋转轮廓子段 " + formatMm(deltaDeg) + "°",
                                       {pieceId}, [&](PatternDocument& d) {
        auto* pc = findPiecePtr(d, pieceId);
        if (!pc || pc->boundary.size() < 2) return false;
        int n = static_cast<int>(pc->boundary.size());
        int s = ((startIdx % n) + n) % n;
        int e = ((endIdx % n) + n) % n;
        Vec2 pivotLocal = (pc->boundary[s].pos + pc->boundary[e].pos) * 0.5;
        return rotateSubsegment(*pc, s, e, pivotLocal, deltaDeg);
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已绕子段中点旋转 " + formatMm(deltaDeg) + "°。");
    }
    return ok;
}

bool ToolManager::addSplineSupportPointsOnSelection(double maxBulgeMm) {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    int added = 0;
    bool ok = history_.executeMutation("add_spline_support", "曲线加密支撑点", affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) {
                added += addSplineSupportPoints(*pc, maxBulgeMm, d.nextId);
            }
        }
        return added > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已为选中裁片插入 " + std::to_string(added) + " 个曲线支撑点。");
    }
    return ok;
}

bool ToolManager::alignSelectedPointsByLine(Vec2 worldLineA, Vec2 worldLineB) {
    if (selection_.points.empty()) {
        setStatus("沿参考线对齐：请先选择需要对齐的控制点。");
        return false;
    }
    std::map<EntityId, std::vector<EntityId>> byPiece;
    for (const auto& pr : selection_.points) byPiece[pr.pieceId].push_back(pr.pointId);
    std::vector<EntityId> affected;
    for (const auto& [pid, _] : byPiece) affected.push_back(pid);

    int totalAligned = 0;
    bool ok = history_.executeMutation("align_by_line", "沿参考线对齐控制点", affected, [&](PatternDocument& d) {
        for (const auto& [pid, ids] : byPiece) {
            if (auto* pc = findPiecePtr(d, pid)) {
                Vec2 lA = pc->transform.inverseApply(worldLineA);
                Vec2 lB = pc->transform.inverseApply(worldLineB);
                totalAligned += alignPointsByLine(*pc, ids, lA, lB);
            }
        }
        return totalAligned > 0;
    });
    if (ok) {
        rebuildSpatialIndex();
        setStatus("已将 " + std::to_string(totalAligned) + " 个控制点沿参考线对齐。");
    }
    return ok;
}

bool ToolManager::addNewPolygonPiece(const std::string& name, int sides, double radiusMm,
                                     const std::string& fabric, double seamMm,
                                     std::optional<Vec2> placeAtWorld) {
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("new_polygon_piece", "新建多边形裁片", [&](PatternDocument& d) {
        BBox docBox = documentWorldBBox(d);
        Piece pc = makePolygonPiece(d.nextId, name.empty() ? "多边形裁片" : name,
                                    std::max(3, sides), std::max(5.0, radiusMm),
                                    fabric.empty() ? "主布" : fabric, std::max(0.0, seamMm));
        if (placeAtWorld.has_value()) {
            pc.transform.translation = *placeAtWorld;
        } else if (docBox.valid()) {
            pc.transform.translation = {docBox.maxX + radiusMm + 60.0, docBox.minY + radiusMm};
        }
        newPid = pc.id;
        d.pieces.push_back(std::move(pc));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已新建 " + std::to_string(std::max(3, sides)) + " 边形裁片（R=" + formatMm(radiusMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::addNewSectorPiece(const std::string& name, double innerRadiusMm, double outerRadiusMm,
                                    double sweepDeg, const std::string& fabric, double seamMm,
                                    std::optional<Vec2> placeAtWorld) {
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("new_sector_piece", "新建扇形裁片", [&](PatternDocument& d) {
        BBox docBox = documentWorldBBox(d);
        Piece pc = makeSectorPiece(d.nextId, name.empty() ? "扇形裁片" : name,
                                   std::max(0.0, innerRadiusMm), std::max(innerRadiusMm + 10.0, outerRadiusMm),
                                   std::clamp(sweepDeg, 5.0, 355.0), 24,
                                   fabric.empty() ? "主布" : fabric, std::max(0.0, seamMm));
        if (placeAtWorld.has_value()) {
            pc.transform.translation = *placeAtWorld;
        } else if (docBox.valid()) {
            pc.transform.translation = {docBox.maxX + 60.0, docBox.minY};
        }
        newPid = pc.id;
        d.pieces.push_back(std::move(pc));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已新建扇形裁片（圆心角 " + formatMm(sweepDeg) + "°）。");
    }
    return ok;
}

bool ToolManager::addNewArcPiece(const std::string& name, double bandWidthMm, double topLengthMm,
                                 double bottomLengthMm, const std::string& fabric, double seamMm,
                                 std::optional<Vec2> placeAtWorld) {
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("new_arc_piece", "新建弧形裁片", [&](PatternDocument& d) {
        BBox docBox = documentWorldBBox(d);
        Piece pc = makeArcPiece(d.nextId, name.empty() ? "弧形裁片" : name,
                                std::max(5.0, bandWidthMm), std::max(10.0, topLengthMm),
                                std::max(10.0, bottomLengthMm), 20,
                                fabric.empty() ? "主布" : fabric, std::max(0.0, seamMm));
        if (placeAtWorld.has_value()) {
            pc.transform.translation = *placeAtWorld;
        } else if (docBox.valid()) {
            pc.transform.translation = {docBox.maxX + 60.0, docBox.minY};
        }
        newPid = pc.id;
        d.pieces.push_back(std::move(pc));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已新建弧形裁片（带宽 " + formatMm(bandWidthMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::addNewSpiralPiece(const std::string& name, double turns, double innerRadiusMm,
                                    double bandWidthMm, const std::string& fabric, double seamMm,
                                    std::optional<Vec2> placeAtWorld) {
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("new_spiral_piece", "新建螺旋形裁片", [&](PatternDocument& d) {
        BBox docBox = documentWorldBBox(d);
        Piece pc = makeSpiralPiece(d.nextId, name.empty() ? "螺旋裁片" : name,
                                   std::max(0.25, turns), std::max(5.0, innerRadiusMm),
                                   std::max(5.0, bandWidthMm), 24,
                                   fabric.empty() ? "主布" : fabric, std::max(0.0, seamMm));
        if (placeAtWorld.has_value()) {
            pc.transform.translation = *placeAtWorld;
        } else if (docBox.valid()) {
            pc.transform.translation = {docBox.maxX + 120.0, docBox.minY + 120.0};
        }
        newPid = pc.id;
        d.pieces.push_back(std::move(pc));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已新建螺旋形荷叶边裁片（" + formatMm(turns) + " 圈）。");
    }
    return ok;
}

bool ToolManager::addNewGussetPiece(double widthMm, double lengthMm, double topCurveMm,
                                    const std::string& fabric, std::optional<Vec2> placeAtWorld) {
    EntityId newPid = kInvalidId;
    bool ok = history_.executeFullMutation("gusset_tool", "生成插角片", [&](PatternDocument& d) {
        auto gusset = createGussetPiece(std::max(5.0, widthMm), std::max(10.0, lengthMm),
                                        topCurveMm, d.nextId, fabric.empty() ? "主布" : fabric);
        if (!gusset.has_value()) return false;
        BBox docBox = documentWorldBBox(d);
        if (placeAtWorld.has_value()) {
            gusset->transform.translation = *placeAtWorld;
        } else if (docBox.valid()) {
            gusset->transform.translation = {docBox.maxX + 60.0, docBox.minY};
        }
        newPid = gusset->id;
        d.pieces.push_back(std::move(*gusset));
        return true;
    });
    if (ok) {
        selection_.clear();
        selection_.pieceIds.insert(newPid);
        rebuildSpatialIndex();
        setStatus("已生成插角片（宽 " + formatMm(widthMm) + " × 长 " + formatMm(lengthMm) + " mm）。");
    }
    return ok;
}

bool ToolManager::toggleLockSelectedPieces() {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) {
        setStatus("请先选择要锁定/解锁的裁片。");
        return false;
    }
    int lockedCount = 0;
    int unlockedCount = 0;
    bool ok = history_.executeMutation("toggle_lock_piece", "锁定/解锁裁片", affected, [&](PatternDocument& d) {
        for (EntityId pid : affected) {
            if (auto* pc = findPiecePtr(d, pid)) {
                pc->locked = !pc->locked;
                if (pc->locked) ++lockedCount;
                else ++unlockedCount;
            }
        }
        return (lockedCount + unlockedCount) > 0;
    });
    if (ok) {
        if (lockedCount > 0 && unlockedCount == 0) {
            setStatus("已锁定 " + std::to_string(lockedCount) + " 片裁片（再按 F3 解锁）。");
        } else if (unlockedCount > 0 && lockedCount == 0) {
            setStatus("已解锁 " + std::to_string(unlockedCount) + " 片裁片。");
        } else {
            setStatus("已切换裁片锁定状态（锁定 " + std::to_string(lockedCount) + " / 解锁 " + std::to_string(unlockedCount) + "）。");
        }
    }
    return ok;
}

bool ToolManager::separateSelectedFromLibrary() {
    auto affected = targetPieceIdsForSelection(selection_, history_.document());
    if (affected.empty()) return false;
    bool ok = history_.executeFullMutation("separate_library_f9", "从纸样库分离裁片 (F9)", [&](PatternDocument& d) {
        int changed = 0;
        for (EntityId pid : affected) {
            if (separatePieceFromLibrary(d, pid)) ++changed;
        }
        return changed > 0;
    });
    if (ok) {
        setStatus("已将选中裁片从纸样库分离为独立裁片 (F9)。");
    }
    return ok;
}

} // namespace pds::tools
