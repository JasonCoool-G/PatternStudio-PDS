#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <optional>
#include <utility>
#include <vector>

namespace pds::geo {

struct MeasureResult {
    double straightDistMm = 0.0;
    double dxMm = 0.0;
    double dyMm = 0.0;
    double angleDeg = 0.0;
};

struct SegmentCompareResult {
    double lengthAMm = 0.0;
    double lengthBMm = 0.0;
    double diffMm = 0.0;
    double easePercent = 0.0;
};

struct WalkResult {
    bool valid = false;
    Transform2D walkingWorldTransform;
    Vec2 contactPointWorld;
    double stationaryLengthMm = 0.0;
    double walkingLengthMm = 0.0;
    double diffMm = 0.0;
};

struct ContourArcSample {
    bool valid = false;
    double arcMm = 0.0;
    double totalArcMm = 0.0;
    Vec2 posWorld;
    Vec2 tangentWorld;
    Vec2 outwardNormalWorld;
    int segIdx = -1;
    double segT = 0.0;
};

struct ContinuousWalkResult {
    bool valid = false;
    Transform2D walkingWorldTransform;
    Vec2 contactPointWorld;
    double walkedArcMm = 0.0;
    double stationaryTotalArcMm = 0.0;
    double walkingTotalArcMm = 0.0;
    std::vector<Vec2> stationaryTrailWorld;
    std::vector<Vec2> walkingTrailWorld;
    int stationarySegIdx = -1;
    double stationarySegT = 0.0;
    int walkingSegIdx = -1;
    double walkingSegT = 0.0;
    // Round 4 PDS Ctrl+W fields:
    double walkingMovedArcMm = 0.0;
    double stationaryDistPrevPtMm = 0.0;
    double stationaryDistNextPtMm = 0.0;
    double walkingDistPrevPtMm = 0.0;
    double walkingDistNextPtMm = 0.0;
};

// Point & segment edits
PDS_GEO_API int movePoints(Piece& piece, const std::vector<EntityId>& ptIds, Vec2 localDelta);
PDS_GEO_API int moveSegmentProportional(Piece& piece, int startIdx, int endIdx, Vec2 localDelta);
PDS_GEO_API bool moveSegmentParallel(Piece& piece, int segIdx, double offsetMm);
PDS_GEO_API bool slidePointAlongContour(Piece& piece, int ptIdx, double deltaArcMm);
PDS_GEO_API EntityId addPointOnSegment(Piece& piece, int segIdx, double t, bool isCurve, uint64_t& nextId);
PDS_GEO_API int deletePoints(Piece& piece, const std::vector<EntityId>& ptIds);
PDS_GEO_API int togglePointCurve(Piece& piece, const std::vector<EntityId>& ptIds);
PDS_GEO_API bool createArcBetweenPoints(Piece& piece, int idxA, int idxB, double bulgeHeightMm, uint64_t& nextId, int segments = 6);
PDS_GEO_API bool roundCorner(Piece& piece, int ptIdx, double radiusMm, uint64_t& nextId, int segments = 5);
PDS_GEO_API int alignPoints(Piece& piece, const std::vector<EntityId>& ptIds, bool alignHorizontal, double refCoord);

// Notches, drills, internals, darts
PDS_GEO_API EntityId addNotch(Piece& piece, int segIdx, double t, NotchType type, double depthMm, double widthMm, uint64_t& nextId);
PDS_GEO_API bool deleteNotch(Piece& piece, EntityId notchId);
PDS_GEO_API EntityId addDrillHole(Piece& piece, Vec2 localPos, double radiusMm, const std::string& label, uint64_t& nextId);
PDS_GEO_API bool deleteDrillHole(Piece& piece, EntityId holeId);
PDS_GEO_API EntityId addInternalLine(Piece& piece, const std::vector<Vec2>& localPts, bool closed, InternalKind kind, const std::string& name, uint64_t& nextId);
PDS_GEO_API EntityId addInternalCircle(Piece& piece, Vec2 centerLocal, double radiusMm, uint64_t& nextId, int segments = 24);
PDS_GEO_API EntityId addParallelInternal(Piece& piece, int segIdx, double offsetMm, uint64_t& nextId);
PDS_GEO_API bool extendInternalToBoundary(Piece& piece, EntityId internalId, bool extendStart, bool extendEnd);
PDS_GEO_API bool deleteInternal(Piece& piece, EntityId internalId);
PDS_GEO_API EntityId createDart(Piece& piece, int segIdx, double t, double widthMm, double depthMm, uint64_t& nextId);
PDS_GEO_API bool rotateDart(Piece& piece, EntityId dartId, int targetSegIdx, double targetT, uint64_t& nextId);
PDS_GEO_API EntityId addTextAnnotation(Piece& piece, Vec2 localPos, const std::string& text, double fontSizeMm, double angleDeg, uint64_t& nextId);

// Piece structural edits
PDS_GEO_API std::optional<std::pair<Piece, Piece>> cutPieceByLine(const Piece& piece, Vec2 localP1, Vec2 localP2, uint64_t& nextId);
PDS_GEO_API std::optional<std::pair<Piece, Piece>> cutPieceByInternal(const Piece& piece, EntityId internalId, uint64_t& nextId);
PDS_GEO_API std::optional<Piece> joinPieces(const Piece& a, int segA, const Piece& b, int segB, uint64_t& nextId);
PDS_GEO_API bool foldHalfPiece(Piece& piece, int axisSegIdx);
PDS_GEO_API bool unfoldHalfPiece(Piece& piece, uint64_t& nextId);
PDS_GEO_API std::optional<Piece> buildPieceFromInternal(const Piece& piece, EntityId internalId, uint64_t& nextId);

// Transforms & grainline
PDS_GEO_API void rotatePiece(Piece& piece, double deltaDeg);
PDS_GEO_API void flipPieceHorizontal(Piece& piece);
PDS_GEO_API void flipPieceVertical(Piece& piece);
PDS_GEO_API bool rotateSegmentHorizontal(Piece& piece, int segIdx);
PDS_GEO_API bool rotateSegmentVertical(Piece& piece, int segIdx);
PDS_GEO_API void alignPieceToGrainline(Piece& piece);
PDS_GEO_API void setGrainline(Piece& piece, Vec2 localStart, Vec2 localEnd, GrainConstraint constraint);
PDS_GEO_API void resetGrainlineCenter(Piece& piece);
PDS_GEO_API void setVerticalGrainline(Piece& piece);

// Round 5 complete Optitex PDS 19 toolbox geometry ops
PDS_GEO_API EntityId createPleat(Piece& piece, int segIdx, double t, double pleatDepthMm, bool boxPleat, uint64_t& nextId);
PDS_GEO_API bool addFullnessSlashSpread(Piece& piece, Vec2 localSlashStart, Vec2 localSlashEnd, double spreadMm, uint64_t& nextId);
PDS_GEO_API bool closeDart(Piece& piece, EntityId dartId);
PDS_GEO_API bool closeHalfPiece(Piece& piece, int axisSegIdx, uint64_t& nextId);
PDS_GEO_API int cleanupRedundantPoints(Piece& piece, double collinearTolMm = 0.25);
PDS_GEO_API bool convertInternalToSeam(Piece& piece, EntityId internalId, uint64_t& nextId);
PDS_GEO_API int arrangeWorkspacePieces(PatternDocument& doc, double gapMm = 40.0, double maxRowWidthMm = 1800.0);
PDS_GEO_API int mirrorInternalsAcrossSegment(Piece& piece, int segIdx, uint64_t& nextId);

// Measurement & Walk
PDS_GEO_API MeasureResult measureDistance(Vec2 a, Vec2 b);
PDS_GEO_API SegmentCompareResult compareSegments(const Piece& a, int segA, const Piece& b, int segB);
PDS_GEO_API WalkResult computeWalkPose(const Piece& stationary, int segS, double distS,
                                       const Piece& walking, int segW, double distW, bool clockwise);
PDS_GEO_API ContourArcSample projectPointOntoPieceContour(const Piece& piece, Vec2 worldPos, bool useSewLine = true);
PDS_GEO_API ContinuousWalkResult computeContinuousWalkPose(const Piece& stationary, double startArcS, double deltaArcMm,
                                                           const Piece& walking, double startArcW, bool clockwise,
                                                           bool useSewLine = true,
                                                           double ratioMoving = 1.0, double ratioStationary = 1.0,
                                                           double extraPivotRad = 0.0);

// --- Tier 2 M21 省道刚体变换与省帽 ---
PDS_GEO_API EntityId createDartWithCap(Piece& piece, int segIdx, double t,
                                       double widthMm, double depthMm,
                                       DartFoldDir foldDir, uint64_t& nextId);
PDS_GEO_API bool rotateDartRigid(Piece& piece, EntityId dartId,
                                 int targetSegIdx, double targetT,
                                 DartFoldDir foldDir, uint64_t& nextId);
PDS_GEO_API bool closeDartRigid(Piece& piece, EntityId dartId);
PDS_GEO_API bool reopenDartRigid(Piece& piece, EntityId dartId, uint64_t& nextId);
PDS_GEO_API std::vector<EntityId> createMultipleDarts(Piece& piece, int segIdx, int count,
                                                      double widthMm, double depthMm,
                                                      DartFoldDir foldDir, uint64_t& nextId);
PDS_GEO_API bool createDartByPivot(Piece& piece, Vec2 pivotLocal, int targetSegIdx,
                                   double targetT, double openAngleDeg, uint64_t& nextId);
PDS_GEO_API bool archAndCutDart(Piece& piece, EntityId dartId, double archBulgeMm, uint64_t& nextId);
PDS_GEO_API bool fanSpreadDarts(Piece& piece, Vec2 hingeLocal, const std::vector<Vec2>& slashTargets,
                                double totalSpreadMm, uint64_t& nextId);
PDS_GEO_API bool removeDartExcess(Piece& piece, EntityId dartId);

// --- Tier 2 M22 刀褶/工字褶/反褶/变量褶与褶帽 + 双端加容位 ---
PDS_GEO_API EntityId createPleatWithCap(Piece& piece, int segIdx, double t,
                                        PleatKind kind, double topDepthMm, double bottomDepthMm,
                                        bool foldRight, uint64_t& nextId);
PDS_GEO_API std::vector<EntityId> createMultiplePleats(Piece& piece, int segIdx, int count,
                                                       PleatKind kind, double depthMm,
                                                       double spacingMm, bool foldRight, uint64_t& nextId);
PDS_GEO_API bool togglePleatOpenClosed(Piece& piece, EntityId pleatId, uint64_t& nextId);
PDS_GEO_API bool addFullnessTwoEnd(Piece& piece, Vec2 slashStartLocal, Vec2 slashEndLocal,
                                   double spreadStartMm, double spreadEndMm, uint64_t& nextId);

// --- Tier 2 M15 参数化原型建片补齐 ---
PDS_GEO_API Piece makePolygonPiece(uint64_t& nextId, const std::string& name, int sides,
                                   double radiusMm, const std::string& fabric = "主布", double seamMm = 10.0);
PDS_GEO_API Piece makeSectorPiece(uint64_t& nextId, const std::string& name, double innerRadiusMm,
                                  double outerRadiusMm, double sweepDeg, int arcSegs = 24,
                                  const std::string& fabric = "主布", double seamMm = 10.0);
PDS_GEO_API Piece makeArcPiece(uint64_t& nextId, const std::string& name, double bandWidthMm,
                               double topLengthMm, double bottomLengthMm, int arcSegs = 20,
                               const std::string& fabric = "主布", double seamMm = 10.0);
PDS_GEO_API Piece makeSpiralPiece(uint64_t& nextId, const std::string& name, double turns,
                                  double innerRadiusMm, double bandWidthMm, int ptsPerTurn = 24,
                                  const std::string& fabric = "主布", double seamMm = 10.0);

// --- Tier 2 M16/M17/M18/M19 绘图/修剪/描绘建片/对折/缩水率 ---
PDS_GEO_API bool trimInternalAtBoundary(Piece& piece, EntityId internalId);
PDS_GEO_API bool joinOpenInternals(Piece& piece, EntityId idA, EntityId idB, double tolMm = 2.0);
PDS_GEO_API bool chamferCorner(Piece& piece, int ptIdx, double cutDistMm, uint64_t& nextId);
PDS_GEO_API bool setSegmentLengthExact(Piece& piece, int segIdx, double newLengthMm, bool moveEndPoint = true);
PDS_GEO_API int addSplineSupportPoints(Piece& piece, double maxBulgeMm, uint64_t& nextId);
PDS_GEO_API int alignPointsByLine(Piece& piece, const std::vector<EntityId>& ptIds, Vec2 lineA, Vec2 lineB);
PDS_GEO_API bool moveSubsegment(Piece& piece, int startIdx, int endIdx, Vec2 localDelta);
PDS_GEO_API bool rotateSubsegment(Piece& piece, int startIdx, int endIdx, Vec2 pivotLocal, double deltaDeg);
PDS_GEO_API bool scalePieceWithShrinkage(Piece& piece, double scaleXPercent, double scaleYPercent,
                                         bool preserveNotches = true, bool preserveDrills = true);
PDS_GEO_API std::optional<Piece> tracePieceFromSegments(const PatternDocument& doc,
                                                        const std::vector<SegmentTarget>& chain,
                                                        uint64_t& nextId);
PDS_GEO_API std::optional<Piece> foldPieceAlongLine(const Piece& piece, Vec2 lineA, Vec2 lineB,
                                                    bool foldLeftSide, uint64_t& nextId);
PDS_GEO_API std::optional<Piece> createGussetPiece(double widthMm, double lengthMm, double topCurveMm,
                                                   uint64_t& nextId, const std::string& fabric = "主布");
PDS_GEO_API bool liveMirrorHalfSync(Piece& piece, EntityId editedPointId);

// --- Tier 2 M23 刀口/钮位沿线均布、沿边文字、痕迹线 ---
PDS_GEO_API std::vector<EntityId> addNotchesAlongSegment(Piece& piece, int segIdx, int count,
                                                         NotchType type, double depthMm, double widthMm,
                                                         double startMarginMm, double endMarginMm, uint64_t& nextId);
PDS_GEO_API std::vector<EntityId> addButtonsAlongSegment(Piece& piece, int segIdx, int count,
                                                         double radiusMm, double insetMm,
                                                         double startMarginMm, double endMarginMm, uint64_t& nextId);
PDS_GEO_API EntityId addTextAlongSegment(Piece& piece, int segIdx, double t, const std::string& text,
                                         double fontSizeMm, double offsetMm, uint64_t& nextId);
PDS_GEO_API EntityId savePieceTrackLine(Piece& piece, const std::string& label, uint64_t& nextId);
PDS_GEO_API void clearPieceTrackLines(Piece& piece);

// --- Tier 2 M26 多段连续步行拼合（Walk Segments）---
struct MultiWalkResult {
    bool valid = false;
    double stationaryTotalMm = 0.0;
    double walkingTotalMm = 0.0;
    double walkedArcMm = 0.0;
    double diffMm = 0.0;
    double easePercent = 0.0;
    EntityId activeWalkingPieceId = kInvalidId;
    Transform2D activeWalkingTransform;
    Vec2 contactPointWorld;
    std::vector<Vec2> stationaryChainWorld;
    std::vector<Vec2> walkingChainWorld;
};

PDS_GEO_API MultiWalkResult computeMultiSegmentWalkPose(
    const PatternDocument& doc,
    const std::vector<SegmentTarget>& stationaryChain,
    const std::vector<SegmentTarget>& walkingChain,
    double walkedArcMm, bool clockwise = true,
    double ratioMoving = 1.0, double ratioStationary = 1.0,
    bool useSewLine = true);

} // namespace pds::geo
