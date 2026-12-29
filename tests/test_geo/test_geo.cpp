#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_spatial.hpp"
#include "pds_geo/pattern_model.hpp"
#include <chrono>
#include <cmath>
#include <iostream>

using namespace pds::geo;

static int g_failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::cerr << "[FAIL] " << msg << " (line " << __LINE__ << ")\n"; \
        ++g_failures; \
    } \
} while (0)

int main() {
    uint64_t nextId = 1;
    // 1. Rectangle & seam outline
    Piece p = makeRectanglePiece(nextId, "前片", 200.0, 300.0, "主布", 10.0);
    CHECK(std::fabs(pieceNetAreaMm2(p) - 60000.0) < 1.0, "Rect area should be 60000");
    CHECK(p.cachedSeamOutline.size() == 4, "Seam outline should have 4 vertices");
    double seamArea = polygonArea(p.cachedSeamOutline);
    CHECK(std::fabs(seamArea - (220.0 * 320.0)) < 5.0, "Seam area should be 220*320");

    // 2. Corner types, F5 vertex-preserving 10x round-trip invariance, Shift+F5 geometry swap, remove
    setSegmentSeam(p, 0, 20.0, CornerType::Square);
    CHECK(p.cachedSeamOutline.size() >= 4, "Square corner seam rebuilt");
    double sewArea0 = polygonArea(pieceWorldSewPolygon(p));
    double cutArea0 = polygonArea(pieceWorldCutPolygon(p));
    size_t nVerts0 = p.boundary.size();
    auto origPos0 = rawBoundaryPoints(p);
    for (int iter = 0; iter < 10; ++iter) {
        CHECK(toggleSewCutMode(p), "F5 toggle ok");
        CHECK(p.boundary.size() == nVerts0, "F5 must preserve exact vertex count");
        double curSewA = polygonArea(pieceWorldSewPolygon(p));
        double curCutA = polygonArea(pieceWorldCutPolygon(p));
        CHECK(curCutA > curSewA + 100.0, "Physical cut area must always exceed sew area");
        CHECK(std::fabs(curSewA - sewArea0) / sewArea0 < 0.01, "F5 must preserve sew area < 1%");
        CHECK(std::fabs(curCutA - cutArea0) / cutArea0 < 0.01, "F5 must preserve cut area < 1%");
    }
    CHECK(!p.isCutLinePrimary, "10x F5 toggles return to sew-primary");
    for (size_t i = 0; i < nVerts0; ++i) {
        CHECK((p.boundary[i].pos - origPos0[i]).length() < 0.05, "10x F5 returns exact vertex within 0.05mm");
    }

    // Curved piece F5 invariance check (preserves isCurve flags!)
    Piece pCurved = makeRectanglePiece(nextId, "CurvedF5", 200.0, 260.0, "主布", 10.0);
    EntityId midC = addPointOnSegment(pCurved, 1, 0.5, true, nextId);
    movePoints(pCurved, {midC}, {25.0, 0.0});
    size_t nc0 = pCurved.boundary.size();
    std::vector<bool> curveFlags0;
    for (const auto& cp : pCurved.boundary) curveFlags0.push_back(cp.isCurve);
    double cSewA0 = polygonArea(pieceWorldSewPolygon(pCurved));
    double cCutA0 = polygonArea(pieceWorldCutPolygon(pCurved));
    for (int iter = 0; iter < 6; ++iter) {
        CHECK(toggleSewCutMode(pCurved), "Curved F5 toggle ok");
        CHECK(pCurved.boundary.size() == nc0, "Curved F5 keeps exact vertex count");
        for (size_t i = 0; i < nc0; ++i) {
            CHECK(pCurved.boundary[i].isCurve == curveFlags0[i], "Curved F5 preserves isCurve flag");
        }
    }
    CHECK(std::fabs(polygonArea(pieceWorldSewPolygon(pCurved)) - cSewA0) / cSewA0 < 0.005, "Curved F5 sew area preserved");
    CHECK(std::fabs(polygonArea(pieceWorldCutPolygon(pCurved)) - cCutA0) / cCutA0 < 0.005, "Curved F5 cut area preserved");

    // Shift+F5 actual geometry swap
    uint64_t swapId = nextId;
    Piece pSwap = makeRectanglePiece(swapId, "SwapTest", 200.0, 300.0, "主布", 10.0);
    double sewA0 = polygonArea(pieceWorldSewPolygon(pSwap));
    double cutA0 = polygonArea(pieceWorldCutPolygon(pSwap));
    CHECK(swapSewAndCutGeometry(pSwap, swapId) && pSwap.isCutLinePrimary, "Shift+F5 swap geometry to cut-primary");
    CHECK(std::fabs(polygonArea(pieceWorldCutPolygon(pSwap)) - cutA0) < 10.0, "Cut polygon physically stayed put");
    CHECK(std::fabs(polygonArea(pieceWorldSewPolygon(pSwap)) - sewA0) < 10.0, "Sew polygon physically stayed put");
    CHECK(swapSewAndCutGeometry(pSwap, swapId) && !pSwap.isCutLinePrimary, "Shift+F5 swap geometry back to sew-primary");
    CHECK(std::fabs(polygonArea(rawBoundaryPoints(pSwap)) - sewA0) < 15.0, "Boundary swapped back to sew");

    removeSeam(p);
    CHECK(!p.seamVisible && p.cachedSeamOutline.empty(), "Remove seam");
    setPieceSeam(p, 10.0, CornerType::Miter);

    // 3. Add point, toggle curve, move multi-point, slide, delete
    EntityId midId = addPointOnSegment(p, 1, 0.5, true, nextId);
    CHECK(midId != kInvalidId && p.boundary.size() == 5, "Add point on segment");
    CHECK(movePoints(p, {midId}, {15.0, 0.0}) == 1, "Move curve point");
    auto tess = tessellateBoundary(p.boundary, true, 0.5);
    CHECK(tess.size() > p.boundary.size(), "Curved boundary tessellates smoothly");
    CHECK(togglePointCurve(p, {midId}) == 1, "Toggle curve off");
    CHECK(slidePointAlongContour(p, 2, 10.0), "Slide point");
    CHECK(deletePoints(p, {midId}) == 1 && p.boundary.size() == 4, "Delete point");

    // 4. Proportional & parallel move, align, round corner, arc
    CHECK(moveSegmentParallel(p, 1, 10.0), "Parallel move segment");
    CHECK(roundCorner(p, 0, 15.0, nextId, 4), "Round corner");
    CHECK(p.boundary.size() > 4, "Round corner added vertices");
    Piece pArc = makeRectanglePiece(nextId, "ArcTest", 100, 100, "主布", 5);
    CHECK(createArcBetweenPoints(pArc, 0, 1, 20.0, nextId, 5), "Create arc");
    CHECK(moveSegmentProportional(pArc, 0, 2, {10, 5}) == 3, "Proportional move");
    CHECK(alignPoints(pArc, {pArc.boundary[0].id, pArc.boundary[1].id}, true, 0.0) == 2, "Align points");

    // 5. Notches, drills, internals, darts, parallel internal, extend
    Piece pDet = makeRectanglePiece(nextId, "Detail", 200, 300, "主布", 10);
    EntityId nId = addNotch(pDet, 0, 0.5, NotchType::VNotch, 5, 4, nextId);
    CHECK(nId != kInvalidId && pDet.notches.size() == 1, "Add notch");
    Vec2 nSeam = projectNotchToSeam(pDet, pDet.notches[0]);
    CHECK(nSeam.y < -9.5, "Notch projects outward to seam");
    EntityId dId = addDrillHole(pDet, {100, 150}, 2.0, "扣眼", nextId);
    CHECK(dId != kInvalidId && pDet.drillHoles.size() == 1, "Add drill hole");
    EntityId inId = addInternalLine(pDet, {{20, 100}, {180, 100}}, false, InternalKind::InternalLine, "腰线", nextId);
    CHECK(extendInternalToBoundary(pDet, inId, true, true), "Extend internal to boundary");
    EntityId dartId = createDart(pDet, 0, 0.5, 24.0, 90.0, nextId);
    CHECK(dartId != kInvalidId, "Create dart");
    CHECK(rotateDart(pDet, dartId, 1, 0.5, nextId), "Rotate dart");
    CHECK(addParallelInternal(pDet, 0, 30.0, nextId) != kInvalidId, "Add parallel internal");
    CHECK(addInternalCircle(pDet, {60, 60}, 25.0, nextId) != kInvalidId, "Add internal circle");
    CHECK(addTextAnnotation(pDet, {100, 200}, "前片×1", 12, 0, nextId) != kInvalidId, "Add text");

    // 6. Cut piece, join pieces, half fold/unfold, build from internal
    Piece pCutSrc = makeRectanglePiece(nextId, "原片", 200, 300, "主布", 10);
    auto cutRes = cutPieceByLine(pCutSrc, {100, -10}, {100, 310}, nextId);
    CHECK(cutRes.has_value(), "Cut piece by line");
    if (cutRes) {
        double aSum = pieceNetAreaMm2(cutRes->first) + pieceNetAreaMm2(cutRes->second);
        CHECK(std::fabs(aSum - 60000.0) < 5.0, "Cut pieces preserve total area");
        auto joined = joinPieces(cutRes->first, 1, cutRes->second, 3, nextId);
        CHECK(joined.has_value(), "Join pieces");
        if (joined) {
            CHECK(std::fabs(pieceNetAreaMm2(*joined) - 60000.0) < 10.0, "Joined area preserved");
        }
    }
    Piece pHalf = makeRectanglePiece(nextId, "半片", 100, 200, "主布", 10);
    CHECK(foldHalfPiece(pHalf, 3), "Fold half piece");
    CHECK(unfoldHalfPiece(pHalf, nextId), "Unfold half piece");
    CHECK(std::fabs(pieceNetAreaMm2(pHalf) - 40000.0) < 5.0, "Unfolded area doubled");

    // Build from internal polygon
    Piece pParent = makeRectanglePiece(nextId, "母片", 200, 300, "主布", 10);
    EntityId pocketId = addInternalLine(pParent, {{30, 30}, {90, 30}, {90, 100}, {30, 100}}, true, InternalKind::Cutout, "贴袋", nextId);
    auto extracted = buildPieceFromInternal(pParent, pocketId, nextId);
    CHECK(extracted.has_value() && std::fabs(pieceNetAreaMm2(*extracted) - 4200.0) < 2.0, "Build piece from internal");

    // 7. Walk (legacy + continuous multi-segment edge-to-edge kissing) & Compare & Rotation
    Piece s1 = makeRectanglePiece(nextId, "衣身", 200, 300, "主布", 10);
    Piece s2 = makeRectanglePiece(nextId, "侧片", 100, 305, "主布", 10);
    auto cmp = compareSegments(s1, 1, s2, 3);
    CHECK(std::fabs(cmp.diffMm - 5.0) < 0.01, "Compare segment diff = 5mm");
    auto wk = computeWalkPose(s1, 1, 100.0, s2, 3, 100.0, true);
    CHECK(wk.valid, "Walk pose computed");

    // Continuous Walk edge-to-edge zero-overlap test (outside-to-outside!)
    auto sampS = projectPointOntoPieceContour(s1, {200.0, 50.0}, true);
    auto sampW = projectPointOntoPieceContour(s2, {0.0, 50.0}, true);
    CHECK(sampS.valid && sampW.valid, "Contour arc projection valid");
    auto cwk = computeContinuousWalkPose(s1, sampS.arcMm, 80.0, s2, sampW.arcMm, true, true);
    CHECK(cwk.valid && cwk.stationaryTrailWorld.size() >= 2 && cwk.walkingTrailWorld.size() >= 2, "Continuous walk computed trails");
    std::vector<Vec2> s1Poly = pieceWorldSewPolygon(s1);
    std::vector<Vec2> s2WalkedPoly;
    for (const auto& lp : tessellateBoundary(s2.boundary, true, 0.5)) {
        s2WalkedPoly.push_back(cwk.walkingWorldTransform.apply(lp));
    }
    CHECK(!polygonsOverlap(s1Poly, s2WalkedPoly, 0.1), "Continuous walk kissing pieces must NOT overlap");

    // Curved-edge F12 dual notch accuracy (< 0.5mm!)
    Piece cStat = makeRectanglePiece(nextId, "CurvedStat", 200, 300, "主布", 10);
    Piece cWalk = makeRectanglePiece(nextId, "CurvedWalk", 180, 300, "主布", 10);
    EntityId cwMid = addPointOnSegment(cWalk, 3, 0.5, true, nextId);
    movePoints(cWalk, {cwMid}, {-28.0, 0.0});
    auto cSampS = projectPointOntoPieceContour(cStat, {200.0, 80.0}, true);
    auto cSampW = projectPointOntoPieceContour(cWalk, {-10.0, 120.0}, true);
    auto cWalkRes = computeContinuousWalkPose(cStat, cSampS.arcMm, 110.0, cWalk, cSampW.arcMm, true, true);
    CHECK(cWalkRes.valid, "Curved walk valid");
    Notch nsTmp{nextId++, cWalkRes.stationarySegIdx, cWalkRes.stationarySegT, NotchType::VNotch, 4, 3, 0};
    Notch nwTmp{nextId++, cWalkRes.walkingSegIdx, cWalkRes.walkingSegT, NotchType::VNotch, 4, 3, 0};
    Vec2 nsW = cStat.transform.apply(notchAnchorLocal(cStat, nsTmp));
    Vec2 nwW = cWalkRes.walkingWorldTransform.apply(notchAnchorLocal(cWalk, nwTmp));
    double notchErr = (nsW - nwW).length();
    std::cout << "[CHECK] Curved Walk F12 notch alignment err = " << notchErr << " mm\n";
    CHECK(notchErr < 0.5, "Curved F12 dual notches must match within 0.5mm");

    // Round 4 Ctrl+W ratio + nearest-vertex prev/next distances + pivot check
    auto r4Walk = computeContinuousWalkPose(cStat, cSampS.arcMm, 100.0, cWalk, cSampW.arcMm, true, true, 1.1, 1.0, 0.0872665);
    CHECK(r4Walk.valid, "R4 walk with ratio+pivot valid");
    CHECK(std::fabs(r4Walk.walkingMovedArcMm - 110.0) < 0.1, "R4 walk ratio 1.1 scales moving arc to 110mm");
    double sSegSum = r4Walk.stationaryDistPrevPtMm + r4Walk.stationaryDistNextPtMm;
    double sSegExp = segmentArcLength(cStat, r4Walk.stationarySegIdx);
    CHECK(std::fabs(sSegSum - sSegExp) < 0.1, "R4 stationary prev+next == segmentArcLength");
    double wSegSum = r4Walk.walkingDistPrevPtMm + r4Walk.walkingDistNextPtMm;
    double wSegExp = segmentArcLength(cWalk, r4Walk.walkingSegIdx);
    CHECK(std::fabs(wSegSum - wSegExp) < 0.1, "R4 walking prev+next == segmentArcLength");
    rotatePiece(s1, 15.0);

    // 10. Round 5 complete PDS 19 geometry ops
    Piece pCirc = makeCirclePiece(nextId, "圆形片", 60.0, "主布", 10.0, 24);
    CHECK(pCirc.boundary.size() == 24 && pieceNetAreaMm2(pCirc) > 10000.0, "Circle piece valid");

    Piece pPleat = makeRectanglePiece(nextId, "裙片", 200.0, 300.0, "主布", 10.0);
    double wBeforePleat = pieceLocalBBox(pPleat).width();
    EntityId pleatId = createPleat(pPleat, 0, 0.5, 15.0, true, nextId);
    CHECK(pleatId != kInvalidId, "Create box pleat");
    CHECK(pieceLocalBBox(pPleat).width() > wBeforePleat + 55.0, "Box pleat expands piece width by 4x depth");

    Piece pFull = makeRectanglePiece(nextId, "袖片加容", 200.0, 300.0, "主布", 10.0);
    CHECK(addFullnessSlashSpread(pFull, {100.0, 0.0}, {100.0, 300.0}, 35.0, nextId), "Slash and spread fullness");

    Piece pDartC = makeRectanglePiece(nextId, "闭省", 200.0, 300.0, "主布", 10.0);
    EntityId dCloseId = createDart(pDartC, 0, 0.5, 24.0, 80.0, nextId);
    CHECK(closeDart(pDartC, dCloseId), "Close dart succeeds");

    Piece pSym = makeRectanglePiece(nextId, "对称关闭", 200.0, 300.0, "主布", 10.0);
    CHECK(closeHalfPiece(pSym, 3, nextId) && pSym.isHalfFolded, "Close half piece");
    CHECK(std::fabs(pieceNetAreaMm2(pSym) - 30000.0) < 5.0, "Closed half piece area is halved");

    Piece pClean = makeRectanglePiece(nextId, "清理点", 200.0, 300.0, "主布", 10.0);
    addPointOnSegment(pClean, 0, 0.5, false, nextId);
    CHECK(cleanupRedundantPoints(pClean, 0.25) == 1 && pClean.boundary.size() == 4, "Cleanup collinear point");

    Piece pI2S = makeRectanglePiece(nextId, "内部转缝份", 200.0, 300.0, "主布", 10.0);
    EntityId inLoop = addInternalLine(pI2S, {{15, 15}, {185, 15}, {185, 285}, {15, 285}}, true, InternalKind::InternalLine, "内框", nextId);
    CHECK(convertInternalToSeam(pI2S, inLoop, nextId) && pI2S.seamVisible, "Convert internal to seam");

    setVerticalGrainline(pI2S);
    CHECK(std::fabs(pI2S.grainline.start.x - pI2S.grainline.end.x) < 1e-4, "Vertical grainline");
    addInternalLine(pI2S, {{30, 50}, {70, 50}}, false, InternalKind::Reference, "标线", nextId);
    CHECK(mirrorInternalsAcrossSegment(pI2S, 3, nextId) == 1, "Mirror internals across segment");

    PatternDocument arrDoc;
    arrDoc.nextId = nextId;
    arrDoc.pieces.push_back(makeRectanglePiece(arrDoc.nextId, "A", 200, 300, "主布", 10));
    arrDoc.pieces.push_back(makeRectanglePiece(arrDoc.nextId, "B", 220, 260, "主布", 10));
    arrDoc.pieces.push_back(makeRectanglePiece(arrDoc.nextId, "C", 180, 240, "里布", 10));
    CHECK(arrangeWorkspacePieces(arrDoc, 30.0, 1200.0) == 3, "Arrange workspace");
    CHECK(!pieceWorldBBox(arrDoc.pieces[0]).intersects(pieceWorldBBox(arrDoc.pieces[1])), "Arranged pieces do not overlap");

    // 11. Round 6: internal closed-shape seam S + 10x F5 invariance + strict 7-way granular filter
    Piece pR6 = makeRectanglePiece(nextId, "R6Test", 300.0, 360.0, "主布", 10.0);
    // Make one outer curve point
    pR6.boundary[1].isCurve = true;
    EntityId openInId = addInternalLine(pR6, {{40, 80}, {260, 80}}, false, InternalKind::InternalLine, "内部线段", nextId);
    EntityId closedInId = addInternalLine(pR6, {{80, 150}, {220, 150}, {220, 280}, {80, 280}}, true, InternalKind::Cutout, "内部闭合袋框", nextId);
    CHECK(openInId != kInvalidId && closedInId != kInvalidId, "Created open & closed internals");
    CHECK(setInternalSeam(pR6, closedInId, 8.0), "Set internal seam 8mm");
    auto* cIn = &pR6.internals.back();
    CHECK(cIn->seamVisible && cIn->cachedSeamOutline.size() == 4, "Internal seam outline built");
    double intBaseA0 = polygonArea(rawBoundaryPoints(Piece{0, "", "", "", 1, false, false, -1, false, false, false, true, cIn->points}));
    double intSecA0 = polygonArea(cIn->cachedSeamOutline);
    CHECK(intSecA0 > intBaseA0 + 500.0, "Default internal seam expands outward");
    for (int iter = 0; iter < 10; ++iter) {
        CHECK(toggleInternalSewCutMode(pR6, closedInId), "Internal F5 toggle ok");
        CHECK(cIn->points.size() == 4, "Internal F5 preserves vertex count");
        double curBase = polygonArea(rawBoundaryPoints(Piece{0, "", "", "", 1, false, false, -1, false, false, false, true, cIn->points}));
        double curSec = polygonArea(cIn->cachedSeamOutline);
        double curSew = cIn->isCutLinePrimary ? curSec : curBase;
        double curCut = cIn->isCutLinePrimary ? curBase : curSec;
        CHECK(std::fabs(curSew - intBaseA0) / intBaseA0 < 0.005, "Internal F5 sew area drift < 0.5%");
        CHECK(std::fabs(curCut - intSecA0) / intSecA0 < 0.005, "Internal F5 cut area drift < 0.5%");
    }

    // Strict 7-way granular filter test
    PatternDocument fDoc;
    fDoc.pieces.push_back(pR6);
    SpatialIndex fSp;
    fSp.rebuild(fDoc);
    BBox allBox{-50, -50, 400, 450};
    auto mPiece = fSp.marqueeSelect(fDoc, allBox, false, FilterPiece);
    CHECK(mPiece.pieceIds.size() == 1 && mPiece.points.empty() && mPiece.internals.empty(), "FilterPiece only");
    auto mCurve = fSp.marqueeSelect(fDoc, allBox, false, FilterCurvePoint);
    CHECK(mCurve.points.size() == 1 && mCurve.pieceIds.empty(), "FilterCurvePoint only hits 1 outer curve pt");
    auto mCorner = fSp.marqueeSelect(fDoc, allBox, false, FilterCornerPoint);
    CHECK(mCorner.points.size() == 3 && mCorner.pieceIds.empty(), "FilterCornerPoint only hits 3 outer corner pts");
    auto mAllPts = fSp.marqueeSelect(fDoc, allBox, false, FilterPoint);
    CHECK(mAllPts.points.size() == 10, "FilterPoint hits all 4 outer + 6 internal pts");
    auto mIntPts = fSp.marqueeSelect(fDoc, allBox, false, FilterInternalPoint);
    CHECK(mIntPts.points.size() == 6, "FilterInternalPoint hits ONLY 6 internal pts");
    auto mIntLine = fSp.marqueeSelect(fDoc, allBox, false, FilterInternal);
    CHECK(mIntLine.internals.size() == 1 && mIntLine.internals[0].second == openInId, "FilterInternal hits ONLY open internal line");
    auto mIntClosed = fSp.marqueeSelect(fDoc, allBox, false, FilterInternalClosed);
    CHECK(mIntClosed.internals.size() == 1 && mIntClosed.internals[0].second == closedInId, "FilterInternalClosed hits ONLY closed internal shape");
    flipPieceHorizontal(s1);
    flipPieceVertical(s1);
    alignPieceToGrainline(s1);

    // 8. Heavy Spatial Index perf test (100 pieces, 20,000+ vertices)
    PatternDocument heavy;
    for (int i = 0; i < 100; ++i) {
        Piece hp;
        hp.id = heavy.allocId();
        hp.name = "P" + std::to_string(i);
        hp.transform.translation = {(i % 10) * 260.0, (i / 10) * 260.0};
        const int verts = 200;
        for (int v = 0; v < verts; ++v) {
            double ang = (2.0 * kPi * v) / verts;
            hp.boundary.push_back({heavy.allocId(), {100.0 * std::cos(ang), 100.0 * std::sin(ang)}, (v % 2 == 0), false, 5.0, CornerType::Miter});
        }
        heavy.pieces.push_back(std::move(hp));
    }
    SpatialIndex sp;
    auto t0 = std::chrono::high_resolution_clock::now();
    sp.rebuild(heavy);
    auto t1 = std::chrono::high_resolution_clock::now();
    auto hit = sp.hitTest(heavy, {100.0, 0.0}, 8.0, FilterPoint);
    auto mq = sp.marqueeSelect(heavy, {-150, -150, 400, 400}, false, FilterPoint | FilterPiece);
    auto t2 = std::chrono::high_resolution_clock::now();
    double buildMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double queryMs = std::chrono::duration<double, std::milli>(t2 - t1).count();
    std::cout << "[PERF] SpatialIndex 100pc/20k verts: rebuild=" << buildMs << "ms query=" << queryMs << "ms hits=" << mq.points.size() << "\n";
    CHECK(hit.kind == HitKind::Point, "Spatial hitTest found point");
    CHECK(mq.points.size() >= 200 && mq.pieceIds.size() >= 4, "Marquee multi-point + piece selection");
    CHECK(queryMs < 10.0, "Spatial query < 10ms");

    // 9. Polygon overlap sanity
    std::vector<Vec2> sq1{{0,0},{100,0},{100,100},{0,100}};
    std::vector<Vec2> sq2{{100,0},{200,0},{200,100},{100,100}};
    std::vector<Vec2> sq3{{50,50},{150,50},{150,150},{50,150}};
    CHECK(!polygonsOverlap(sq1, sq2), "Touching squares should not overlap");
    CHECK(polygonsOverlap(sq1, sq3), "Overlapping squares must overlap");

    // 10. All 6 notch types polyline geometry (I/V/T/BOX/U/L)
    {
        uint64_t nid = 5000;
        Piece np = makeRectanglePiece(nid, "NotchTest", 200.0, 120.0, "主布", 10.0);
        const NotchType allTypes[] = {
            NotchType::Slit,
            NotchType::VNotch,
            NotchType::TNotch,
            NotchType::Castle,
            NotchType::UNotch,
            NotchType::LNotch
        };
        for (NotchType nt : allTypes) {
            Notch n{nid++, 0, 0.5, nt, 5.0, 4.0, 0.0};
            auto polys = notchLocalPolylines(np, n, false);
            CHECK(!polys.empty() && polys[0].size() >= 2, "notchLocalPolylines valid for all 6 types");
            if (nt == NotchType::TNotch) CHECK(polys.size() == 2, "TNotch has 2 strokes");
            if (nt == NotchType::Castle) CHECK(polys[0].size() == 4, "Castle/BOX notch has 4 vertices");
            if (nt == NotchType::UNotch) CHECK(polys[0].size() >= 10, "UNotch has smooth arc");
            if (nt == NotchType::LNotch) CHECK(polys[0].size() == 3, "LNotch has 3 vertices");
        }
    }

    // 11. Non-curve corner natural Bezier (no spurious S-bend inflection) & 0mm curved seam
    {
        uint64_t cid = 6000;
        Piece yoke;
        yoke.id = cid++;
        yoke.name = "YokeCurveCheck";
        yoke.boundary = {
            {cid++, {0, 0}, false, false, 10.0, CornerType::Miter},
            {cid++, {230, 0}, false, false, 10.0, CornerType::Miter},
            {cid++, {240, 95}, true, false, 10.0, CornerType::Miter},
            {cid++, {210, 130}, false, false, 10.0, CornerType::Miter},
            {cid++, {88, 165}, false, false, 10.0, CornerType::Miter},
            {cid++, {36, 135}, true, false, 10.0, CornerType::Miter},
            {cid++, {0, 125}, false, false, 10.0, CornerType::Miter}
        };
        Vec2 c1, c2;
        computeSegmentBezier(yoke.boundary, 2, true, c1, c2);
        // Sample curvature sign along curve->corner seg 2->3: must be strictly monotonic (0 sign flips)
        const Vec2 p0 = yoke.boundary[2].pos;
        const Vec2 p3 = yoke.boundary[3].pos;
        int prevSign = 0, flips = 0;
        for (int k = 1; k < 20; ++k) {
            const double t = k / 20.0;
            const double om = 1.0 - t;
            const Vec2 d1 = (c1 - p0) * (3.0 * om * om) + (c2 - c1) * (6.0 * om * t) + (p3 - c2) * (3.0 * t * t);
            const Vec2 d2 = (c2 - c1 * 2.0 + p0) * (6.0 * om) + (p3 - c2 * 2.0 + c1) * (6.0 * t);
            const double cr = d1.cross(d2);
            if (std::fabs(cr) > 1e-3) {
                const int s = cr > 0 ? 1 : -1;
                if (prevSign != 0 && s != prevSign) ++flips;
                prevSign = s;
            }
        }
        CHECK(flips == 0, "Curve-to-corner Bezier must have zero spurious inflection flips");

        // Curved seam with 10mm allowance must be densely sampled
        rebuildSeamOutline(yoke);
        CHECK(yoke.cachedSeamOutline.size() > yoke.boundary.size() * 2, "Curved seam outline must be smooth & dense");

        // 0mm curved piece (like 领座衬) must return tessellated curve, NOT raw chord polygon
        Piece zeroSeam = yoke;
        for (auto& cp : zeroSeam.boundary) cp.seamAllowance = 0.0;
        auto zeroOutline = computeSeamOutline(zeroSeam);
        CHECK(zeroOutline.size() > zeroSeam.boundary.size(), "0mm seam curved outline must stay tessellated");
    }

    if (g_failures == 0) {
        std::cout << "[PASS] All pds_geo tests passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " test(s) failed.\n";
    return 1;
}
