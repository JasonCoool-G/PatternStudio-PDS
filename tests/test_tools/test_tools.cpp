#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_guide/novice_guide_dialog.hpp"
#include "pds_guide/rich_tooltip.hpp"
#include "pds_guide/tool_help_registry.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_tools/selection_filter.hpp"
#include "pds_tools/shortcut_profile.hpp"
#include "pds_tools/tool_ids.hpp"
#include "pds_tools/tool_manager.hpp"
#include "pds_geo/geo_workspace.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

using namespace pds::geo;
using namespace pds::history;
using namespace pds::tools;
using namespace pds::guide;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (cond) {                                                                      \
            ++g_passed;                                                                  \
        } else {                                                                         \
            ++g_failed;                                                                  \
            std::fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                                                \
    } while (0)

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))

static PatternDocument makeTwoPieceDoc() {
    PatternDocument doc;
    doc.styleName = "TestStyle";
    Piece a = makeRectanglePiece(doc.nextId, "前片", 200.0, 300.0, "主布", 10.0);
    a.transform.translation = {0.0, 0.0};
    Piece b = makeRectanglePiece(doc.nextId, "后片", 200.0, 300.0, "主布", 10.0);
    b.transform.translation = {320.0, 0.0};
    doc.pieces.push_back(a);
    doc.pieces.push_back(b);
    return doc;
}

static void testSelectionFilterAndState() {
    SelectionFilter flt;
    CHECK(flt.mask() == FilterAll);

    // Verify all 11 individual flags
    const FilterFlag all11[11] = {
        FilterPoint, FilterCurvePoint, FilterCornerPoint, FilterSegment,
        FilterInternal, FilterNotch, FilterDrillHole, FilterDart,
        FilterGrainline, FilterText, FilterPiece
    };
    for (auto f : all11) {
        CHECK(flt.isEnabled(f));
        flt.toggle(f);
        CHECK(!flt.isEnabled(f));
        flt.setEnabled(f, true);
        CHECK(flt.isEnabled(f));
    }

    flt.applyPreset(FilterPreset::PointsOnly);
    CHECK(flt.isEnabled(FilterPoint));
    CHECK(flt.isEnabled(FilterCurvePoint));
    CHECK(flt.isEnabled(FilterCornerPoint));
    CHECK(!flt.isEnabled(FilterPiece));
    CHECK(!flt.isEnabled(FilterSegment));

    flt.applyPreset(FilterPreset::InternalsOnly);
    CHECK(flt.isEnabled(FilterInternal));
    CHECK(flt.isEnabled(FilterNotch));
    CHECK(flt.isEnabled(FilterDrillHole));
    CHECK(flt.isEnabled(FilterDart));
    CHECK(flt.isEnabled(FilterGrainline));
    CHECK(flt.isEnabled(FilterText));
    CHECK(!flt.isEnabled(FilterPoint));
    CHECK(!flt.isEnabled(FilterPiece));

    flt.applyPreset(FilterPreset::PiecesOnly);
    CHECK(flt.isEnabled(FilterPiece));
    CHECK(!flt.isEnabled(FilterPoint));
    CHECK(!flt.isEnabled(FilterInternal));

    flt.applyPreset(FilterPreset::All);
    CHECK(flt.mask() == FilterAll);

    // Marquee window vs crossing + Shift-add / Ctrl-sub
    PatternDocument doc = makeTwoPieceDoc();
    SpatialIndex idx;
    idx.rebuild(doc);
    SelectionState sel;
    BBox boxA = pieceWorldBBox(doc.pieces[0]);
    // Window fully enclosing piece A's points
    auto mqWin = idx.marqueeSelect(doc, boxA.inflated(5.0), false, FilterPoint | FilterPiece);
    sel.applyMarquee(mqWin, false, false);
    CHECK(sel.points.size() == 4);
    CHECK(sel.pieceIds.count(doc.pieces[0].id) == 1);
    CHECK(sel.pointIdsForPiece(doc.pieces[0].id).size() == 4);

    // Crossing marquee touching left edge of piece B
    BBox boxCross{310.0, -10.0, 360.0, 50.0};
    auto mqCross = idx.marqueeSelect(doc, boxCross, true, FilterPiece);
    CHECK(mqCross.pieceIds.size() == 1 && mqCross.pieceIds[0] == doc.pieces[1].id);
    // Window mode should NOT include piece B (not fully enclosed)
    auto mqWinMiss = idx.marqueeSelect(doc, boxCross, false, FilterPiece);
    CHECK(mqWinMiss.pieceIds.empty());

    // Shift-add piece B, then Ctrl-sub piece A
    sel.applyMarquee(mqCross, true, false);
    CHECK(sel.pieceIds.size() == 2);
    HitRef hitA;
    hitA.kind = HitKind::Piece;
    hitA.pieceId = doc.pieces[0].id;
    sel.applyHit(hitA, false, true);
    CHECK(sel.pieceIds.size() == 1);
    CHECK(sel.pieceIds.count(doc.pieces[1].id) == 1);
}

static void testToolDescriptorsAndShortcuts() {
    const auto& list = allToolDescriptors();
    CHECK(list.size() == static_cast<size_t>(kToolCount));
    CHECK(list.size() == 76);
    std::set<int> ids;
    std::set<std::string> keys;
    for (const auto& d : list) {
        CHECK(ids.insert(static_cast<int>(d.id)).second);
        CHECK(keys.insert(d.key).second);
        CHECK(d.nameZh != nullptr && d.nameZh[0] != '\0');
        CHECK(d.nameEn != nullptr && d.nameEn[0] != '\0');
        CHECK(d.shortcut != nullptr);
        CHECK(d.hintZh != nullptr && d.hintZh[0] != '\0');
        CHECK(d.categoryZh != nullptr && d.categoryZh[0] != '\0');
        CHECK(d.iconId != nullptr && d.iconId[0] != '\0');
        CHECK(findToolDescriptor(d.id) == &d);
        CHECK(&toolInfo(d.id) == &d);
        CHECK(findToolByKey(d.key) == &d);
    }

    HistoryManager hist;
    hist.reset(makeTwoPieceDoc());
    ToolManager tm(hist);

    CHECK(tm.handleKeyPress("M") && tm.activeTool() == ToolId::MovePoint);
    CHECK(tm.handleKeyPress("Q") && tm.activeTool() == ToolId::MultiMove);
    CHECK(tm.handleKeyPress("Ctrl+M") && tm.activeTool() == ToolId::MoveProportional);
    CHECK(tm.handleKeyPress("Ctrl+Shift+M") && tm.activeTool() == ToolId::MoveParallel);
    CHECK(tm.handleKeyPress("Shift+M") && tm.activeTool() == ToolId::SlidePoint);
    CHECK(tm.handleKeyPress("O") && tm.activeTool() == ToolId::AddPoint);
    CHECK(tm.handleKeyPress("Shift+O") && tm.activeTool() == ToolId::ToggleCurve);
    CHECK(tm.handleKeyPress("A") && tm.activeTool() == ToolId::ArcTool);
    CHECK(tm.handleKeyPress("Ctrl+R") && tm.activeTool() == ToolId::RoundCorner);
    CHECK(tm.handleKeyPress("S") && tm.activeTool() == ToolId::SeamAllowance);
    CHECK(tm.handleKeyPress("Shift+S") && tm.activeTool() == ToolId::RemoveSeam);
    CHECK(tm.handleKeyPress("F5"));
    CHECK(tm.handleKeyPress("Shift+F5"));
    CHECK(tm.handleKeyPress("Ctrl+F5"));
    CHECK(tm.handleKeyPress("N") && tm.activeTool() == ToolId::AddNotch);
    CHECK(tm.handleKeyPress("Shift+N") && tm.activeTool() == ToolId::AddNotchOnPoint);
    CHECK(tm.handleKeyPress("Ctrl+Alt+B") && tm.activeTool() == ToolId::DrillHole);
    CHECK(tm.handleKeyPress("D") && tm.activeTool() == ToolId::InternalLine);
    CHECK(tm.handleKeyPress("P") && tm.activeTool() == ToolId::ParallelInternal);
    CHECK(tm.handleKeyPress("E") && tm.activeTool() == ToolId::ExtendInternal);
    CHECK(tm.handleKeyPress("Ctrl+Alt+C") && tm.activeTool() == ToolId::InternalCircle);
    CHECK(tm.handleKeyPress("Ctrl+Alt+D") && tm.activeTool() == ToolId::DartTool);
    CHECK(tm.handleKeyPress("T") && tm.activeTool() == ToolId::TextTool);
    CHECK(tm.handleKeyPress("C") && tm.activeTool() == ToolId::CutPiece);
    CHECK(tm.handleKeyPress("Ctrl+Shift+C") && tm.activeTool() == ToolId::CutByInternal);
    CHECK(tm.handleKeyPress("J") && tm.activeTool() == ToolId::JoinPieces);
    CHECK(tm.handleKeyPress("H") && tm.activeTool() == ToolId::HalfFold);
    CHECK(tm.handleKeyPress("Shift+H") && tm.activeTool() == ToolId::HalfUnfold);
    CHECK(tm.handleKeyPress("B") && tm.activeTool() == ToolId::BuildPiece);
    CHECK(tm.handleKeyPress("R") && tm.activeTool() == ToolId::RotatePiece);
    CHECK(tm.handleKeyPress("G") && tm.activeTool() == ToolId::AlignPoints);
    CHECK(tm.handleKeyPress("/") && tm.activeTool() == ToolId::Grainline);
    CHECK(tm.handleKeyPress("Ctrl+D") && tm.activeTool() == ToolId::MeasureDistance);
    CHECK(tm.handleKeyPress("5") && tm.activeTool() == ToolId::CompareSegments);
    CHECK(tm.handleKeyPress("W") && tm.activeTool() == ToolId::WalkPiece);
    CHECK(tm.handleKeyPress("Esc") && tm.activeTool() == ToolId::Select);
}

static void testAllToolOperations() {
    HistoryManager hist;
    hist.reset(makeTwoPieceDoc());
    ToolManager tm(hist);

    EntityId pidA = hist.document().pieces[0].id;
    EntityId pidB = hist.document().pieces[1].id;

    // 1. MultiMove marquee (select top 2 points of piece A) + drag coalesced 1-step undo
    BBox bA = pieceWorldBBox(hist.document().pieces[0]);
    tm.setActiveTool(ToolId::MultiMove);
    tm.onMousePress({bA.minX - 20.0, bA.maxY - 40.0}, 8.0, false, false);
    tm.onMouseMove({bA.maxX + 20.0, bA.maxY + 20.0}, 8.0, false, false);
    tm.onMouseRelease({bA.maxX + 20.0, bA.maxY + 20.0}, 8.0, false, false);
    CHECK(tm.selection().points.size() == 2);

    size_t histBeforeDrag = hist.cursor();
    Vec2 firstPt = hist.document().pieces[0].transform.apply(
        hist.document().pieces[0].boundary[2].pos);
    // Drag top 2 points upward by +30mm in 3 small moves -> MUST coalesce into 1 history step!
    CHECK(tm.onMousePress(firstPt, 12.0, false, false));
    tm.onMouseMove({firstPt.x, firstPt.y + 10.0}, 12.0, false, false);
    tm.onMouseMove({firstPt.x, firstPt.y + 20.0}, 12.0, false, false);
    tm.onMouseMove({firstPt.x, firstPt.y + 30.0}, 12.0, false, false);
    CHECK(tm.onMouseRelease({firstPt.x, firstPt.y + 30.0}, 12.0, false, false));
    CHECK(hist.cursor() == histBeforeDrag + 1);
    CHECK_NEAR(pieceWorldBBox(hist.document().pieces[0]).maxY, bA.maxY + 30.0, 1.0);

    // Undo cleanly returns both points in 1 step
    CHECK(hist.undo());
    CHECK_NEAR(pieceWorldBBox(hist.document().pieces[0]).maxY, bA.maxY, 1.0);
    tm.rebuildSpatialIndex();

    // 2. Numeric ΔX / ΔY move on selected points
    tm.selection().clear();
    tm.selection().points.insert({pidA, hist.document().pieces[0].boundary[0].id});
    tm.selection().points.insert({pidA, hist.document().pieces[0].boundary[1].id});
    tm.setActiveTool(ToolId::MovePoint);
    double y0Before = hist.document().pieces[0].boundary[0].pos.y;
    double y1Before = hist.document().pieces[0].boundary[1].pos.y;
    CHECK(tm.applyNumericInput(0.0, -25.0));
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.y, y0Before - 25.0, 1e-4);
    CHECK_NEAR(hist.document().pieces[0].boundary[1].pos.y, y1Before - 25.0, 1e-4);
    hist.undo();
    tm.rebuildSpatialIndex();

    // 3. Whole piece drag via Select
    tm.setActiveTool(ToolId::Select);
    Vec2 centerA = pieceWorldBBox(hist.document().pieces[0]).center();
    double txBefore = hist.document().pieces[0].transform.translation.x;
    tm.filter().applyPreset(FilterPreset::PiecesOnly);
    CHECK(tm.onMousePress(centerA, 8.0, false, false));
    tm.onMouseMove({centerA.x + 40.0, centerA.y + 10.0}, 8.0, false, false);
    CHECK(tm.onMouseRelease({centerA.x + 40.0, centerA.y + 10.0}, 8.0, false, false));
    CHECK_NEAR(hist.document().pieces[0].transform.translation.x, txBefore + 40.0, 1e-3);
    hist.undo();
    tm.filter().applyPreset(FilterPreset::All);
    tm.rebuildSpatialIndex();

    // 4. AddPoint + ToggleCurve + RoundCorner + ArcTool + SlidePoint + MoveParallel + MoveProportional
    Vec2 edgeMidA = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos) +
                     hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos)) * 0.5;
    size_t nBefore = hist.document().pieces[0].boundary.size();
    tm.setActiveTool(ToolId::AddPoint);
    CHECK(tm.onMousePress(edgeMidA, 12.0, false, false));
    CHECK(hist.document().pieces[0].boundary.size() == nBefore + 1);

    tm.setActiveTool(ToolId::ToggleCurve);
    CHECK(tm.onMousePress(edgeMidA, 12.0, false, false));
    // Verify at least one point is now curve
    bool anyCurve = false;
    for (const auto& cp : hist.document().pieces[0].boundary) anyCurve |= cp.isCurve;
    CHECK(anyCurve);

    // MoveParallel numeric
    tm.selection().clear();
    tm.selection().segments.insert({pidA, 0});
    tm.setActiveTool(ToolId::MoveParallel);
    CHECK(tm.applyNumericInput(10.0, 0.0));

    // SlidePoint numeric
    tm.selection().clear();
    tm.selection().points.insert({pidA, hist.document().pieces[0].boundary[1].id});
    tm.setActiveTool(ToolId::SlidePoint);
    CHECK(tm.applyNumericInput(5.0, 0.0));

    // MoveProportional drag
    Vec2 pA0 = hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos);
    tm.setActiveTool(ToolId::MoveProportional);
    CHECK(tm.onMousePress(pA0, 15.0, false, false));
    tm.onMouseMove({pA0.x + 8.0, pA0.y + 4.0}, 15.0, false, false);
    CHECK(tm.onMouseRelease({pA0.x + 8.0, pA0.y + 4.0}, 15.0, false, false));

    // RoundCorner on corner point of piece B
    Vec2 pB0 = hist.document().pieces[1].transform.apply(hist.document().pieces[1].boundary[0].pos);
    size_t nBBefore = hist.document().pieces[1].boundary.size();
    tm.setActiveTool(ToolId::RoundCorner);
    tm.defaultFilletRadiusMm = 15.0;
    CHECK(tm.onMousePress(pB0, 15.0, false, false));
    CHECK(hist.document().pieces[1].boundary.size() > nBBefore);

    // ArcTool on piece A (first two vertices)
    hist.reset(makeTwoPieceDoc());
    pidA = hist.document().pieces[0].id;
    pidB = hist.document().pieces[1].id;
    tm.rebuildSpatialIndex();
    Vec2 v0 = hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos);
    Vec2 v1 = hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos);
    tm.setActiveTool(ToolId::ArcTool);
    CHECK(tm.onMousePress(v0, 15.0, false, false));
    CHECK(tm.onMousePress(v1, 15.0, false, false));
    CHECK(hist.document().pieces[0].boundary.size() > 4);

    // 5. SeamAllowance / F5 inner-outer toggle / Shift+F5 geometry swap / Ctrl+F5 / RemoveSeam / Notches / DrillHole
    hist.reset(makeTwoPieceDoc());
    pidA = hist.document().pieces[0].id;
    pidB = hist.document().pieces[1].id;
    tm.rebuildSpatialIndex();

    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.applySeamAllowance(15.0));
    CHECK_NEAR(hist.document().pieces[0].boundary[0].seamAllowance, 15.0, 1e-4);

    // F5: 1-to-1 vertex-preserving toggle (10x round-trip ZERO vertex/area drift!)
    const Piece origP = hist.document().pieces[0];
    const size_t origVerts = origP.boundary.size();
    const double origSewArea = polygonArea(pieceWorldSewPolygon(origP, 0.5));
    const double origCutArea = polygonArea(pieceWorldCutPolygon(origP, 0.5));
    for (int k = 0; k < 10; ++k) {
        CHECK(tm.toggleSewCutModeOnSelection());
    }
    CHECK(hist.document().pieces[0].isCutLinePrimary == origP.isCutLinePrimary);
    CHECK(hist.document().pieces[0].boundary.size() == origVerts);
    CHECK_NEAR(polygonArea(pieceWorldSewPolygon(hist.document().pieces[0], 0.5)), origSewArea, 0.5);
    CHECK_NEAR(polygonArea(pieceWorldCutPolygon(hist.document().pieces[0], 0.5)), origCutArea, 0.5);
    for (size_t i = 0; i < origVerts; ++i) {
        CHECK(hist.document().pieces[0].boundary[i].id == origP.boundary[i].id);
        CHECK(hist.document().pieces[0].boundary[i].isCurve == origP.boundary[i].isCurve);
        CHECK_NEAR(hist.document().pieces[0].boundary[i].seamAllowance, origP.boundary[i].seamAllowance, 1e-4);
    }

    // Shift+F5: swap actual primary boundary with secondary seam outline so physical positions stay put
    const double sewBeforeSwap = polygonArea(pieceWorldSewPolygon(hist.document().pieces[0], 0.5));
    const double cutBeforeSwap = polygonArea(pieceWorldCutPolygon(hist.document().pieces[0], 0.5));
    CHECK(tm.swapSewCutOnSelection());
    CHECK(hist.document().pieces[0].isCutLinePrimary);
    CHECK_NEAR(polygonArea(pieceWorldSewPolygon(hist.document().pieces[0], 0.5)), sewBeforeSwap, 1.0);
    CHECK_NEAR(polygonArea(pieceWorldCutPolygon(hist.document().pieces[0], 0.5)), cutBeforeSwap, 1.0);

    // Reset piece A back to sew-primary via F5 (pidA still selected), then test empty-selection F5 & Ctrl+F5
    CHECK(tm.handleKeyPress("F5"));
    CHECK(!hist.document().pieces[0].isCutLinePrimary && !hist.document().pieces[1].isCutLinePrimary);
    // Ctrl+F5 sets all visible pieces to cut-primary, then toggles all back to sew-primary
    tm.selection().clear();
    CHECK(tm.handleKeyPress("Ctrl+F5"));
    CHECK(hist.document().pieces[0].isCutLinePrimary && hist.document().pieces[1].isCutLinePrimary);
    CHECK(tm.handleKeyPress("Ctrl+F5"));
    CHECK(!hist.document().pieces[0].isCutLinePrimary && !hist.document().pieces[1].isCutLinePrimary);
    // Empty-selection F5 flips ALL visible pieces to cut-primary
    CHECK(tm.handleKeyPress("F5"));
    CHECK(hist.document().pieces[0].isCutLinePrimary && hist.document().pieces[1].isCutLinePrimary);
    // Reset both back to sew-primary for subsequent tests
    CHECK(tm.handleKeyPress("F5"));
    CHECK(!hist.document().pieces[0].isCutLinePrimary && !hist.document().pieces[1].isCutLinePrimary);

    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.removeSelectedSeam());
    CHECK_NEAR(hist.document().pieces[0].boundary[0].seamAllowance, 0.0, 1e-4);

    Vec2 segMid = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos) +
                   hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos)) * 0.5;
    tm.setActiveTool(ToolId::AddNotch);
    CHECK(tm.onMousePress(segMid, 12.0, false, false));
    CHECK(hist.document().pieces[0].notches.size() == 1);

    Vec2 pt0 = hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos);
    tm.setActiveTool(ToolId::AddNotchOnPoint);
    CHECK(tm.onMousePress(pt0, 12.0, false, false));
    CHECK(hist.document().pieces[0].notches.size() == 2);

    Vec2 ctrA = pieceWorldBBox(hist.document().pieces[0]).center();
    tm.setActiveTool(ToolId::DrillHole);
    CHECK(tm.onMousePress(ctrA, 12.0, false, false));
    CHECK(hist.document().pieces[0].drillHoles.size() == 1);

    // 6. InternalLine (multi-point draft + right click finish), ParallelInternal, ExtendInternal, InternalCircle, DartTool, TextTool
    tm.setActiveTool(ToolId::InternalLine);
    CHECK(tm.onMousePress({ctrA.x - 40.0, ctrA.y}, 10.0, false, false));
    CHECK(tm.onMousePress({ctrA.x + 40.0, ctrA.y}, 10.0, false, false));
    CHECK(tm.onRightClickFinish());
    CHECK(hist.document().pieces[0].internals.size() == 1);
    EntityId inId = hist.document().pieces[0].internals[0].id;

    tm.selection().clear();
    tm.selection().internals.insert({pidA, inId});
    CHECK(tm.extendSelectedInternal());

    tm.selection().clear();
    tm.selection().segments.insert({pidA, 0});
    CHECK(tm.createParallelInternalOnSelection(25.0));
    CHECK(hist.document().pieces[0].internals.size() == 2);

    CHECK(tm.createInternalCircleAt(pidA, ctrA, 30.0));
    CHECK(hist.document().pieces[0].internals.size() == 3);
    EntityId circleId = hist.document().pieces[0].internals.back().id;

    CHECK(tm.createDartOnSelection(24.0, 90.0));
    CHECK(hist.document().pieces[0].internals.size() == 4);
    EntityId dartId = hist.document().pieces[0].internals.back().id;

    // Transfer dart to segment 2 via DartTool
    Vec2 seg2Mid = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[2].pos) +
                    hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[3].pos)) * 0.5;
    tm.setActiveTool(ToolId::DartTool);
    const auto& dartShape = hist.document().pieces[0].internals.back();
    Vec2 dartWorld = hist.document().pieces[0].transform.apply(
        (dartShape.points[0].pos + dartShape.points[1].pos) * 0.5);
    CHECK(tm.onMousePress(dartWorld, 20.0, false, false));
    CHECK(tm.onMousePress(seg2Mid, 20.0, false, false));
    CHECK(dartId != kInvalidId);

    CHECK(tm.addTextAt(pidA, ctrA, "烫衬区", 12.0));
    CHECK(hist.document().pieces[0].texts.size() == 1);

    // BuildPiece from closed circle internal
    tm.selection().clear();
    tm.selection().internals.insert({pidA, circleId});
    CHECK(tm.buildPieceFromSelectedInternal());
    CHECK(hist.document().pieces.size() == 3);

    // CutByInternal on extended horizontal internal line
    tm.selection().clear();
    tm.selection().internals.insert({pidA, inId});
    CHECK(tm.cutSelectedPieceByInternal());
    CHECK(hist.document().pieces.size() == 4);

    // CutPiece (2 points) on piece B
    BBox bB = pieceWorldBBox(hist.document().pieces[1]);
    CHECK(tm.cutPieceByTwoPoints(pidB, {bB.minX - 20.0, bB.center().y}, {bB.maxX + 20.0, bB.center().y}));
    CHECK(hist.document().pieces.size() == 5);

    // JoinPieces on two fresh pieces
    hist.reset(makeTwoPieceDoc());
    pidA = hist.document().pieces[0].id;
    pidB = hist.document().pieces[1].id;
    tm.rebuildSpatialIndex();
    tm.selection().clear();
    tm.selection().segments.insert({pidA, 1});
    tm.selection().segments.insert({pidB, 3});
    CHECK(tm.joinSelectedSegments());
    CHECK(hist.document().pieces.size() == 1);

    // HalfFold & HalfUnfold
    hist.reset(makeTwoPieceDoc());
    pidA = hist.document().pieces[0].id;
    pidB = hist.document().pieces[1].id;
    tm.rebuildSpatialIndex();
    Vec2 axisMid = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[3].pos) +
                    hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos)) * 0.5;
    tm.setActiveTool(ToolId::HalfFold);
    CHECK(tm.onMousePress(axisMid, 12.0, false, false));
    CHECK(hist.document().pieces[0].isHalfFolded);
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.unfoldSelectedHalfPiece());
    CHECK(!hist.document().pieces[0].isHalfFolded);
    CHECK(hist.document().pieces[0].boundary.size() >= 6);

    // RotatePiece, FlipH/V, RotateSegmentAxis, AlignPoints, Grainline, AlignToGrainline, ResetGrainline
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.rotateSelectedPieces(45.0));
    CHECK_NEAR(hist.document().pieces[0].transform.rotationDeg(), 45.0, 1e-3);
    CHECK(tm.flipSelectedPieces(true));
    CHECK(hist.document().pieces[0].transform.mirrorX);
    CHECK(tm.flipSelectedPieces(false));
    tm.selection().clear();
    tm.selection().segments.insert({pidA, 0});
    CHECK(tm.rotateSelectedSegmentAxis(true));
    CHECK(tm.alignSelectedPieceToGrainline());
    // Move grainline off-center via Grainline drag tool, then verify resetSelectedGrainlineCenter restores center
    {
        Vec2 pcCtr = pieceWorldBBox(hist.document().pieces[0]).center();
        tm.setActiveTool(ToolId::Grainline);
        CHECK(tm.onMousePress({pcCtr.x - 30.0, pcCtr.y - 30.0}, 10.0, false, false));
        tm.onMouseMove({pcCtr.x + 10.0, pcCtr.y - 20.0}, 10.0, false, false);
        CHECK(tm.onMouseRelease({pcCtr.x + 10.0, pcCtr.y - 20.0}, 10.0, false, false));
        tm.selection().clear();
        tm.selection().pieceIds.insert(pidA);
        CHECK(tm.resetSelectedGrainlineCenter());
        Vec2 gMid = (hist.document().pieces[0].grainline.start + hist.document().pieces[0].grainline.end) * 0.5;
        Vec2 lCtr = pieceLocalBBox(hist.document().pieces[0]).center();
        CHECK_NEAR(gMid.x, lCtr.x, 1e-2);
        CHECK_NEAR(gMid.y, lCtr.y, 1e-2);
    }

    tm.selection().clear();
    // Pick two points with different Y coordinates so horizontal alignment actually mutates
    const auto& bdA = hist.document().pieces[0].boundary;
    size_t diffIdx = 1;
    for (size_t i = 1; i < bdA.size(); ++i) {
        if (std::fabs(bdA[i].pos.y - bdA[0].pos.y) > 10.0) { diffIdx = i; break; }
    }
    tm.selection().points.insert({pidA, bdA[0].id});
    tm.selection().points.insert({pidA, bdA[diffIdx].id});
    CHECK(tm.alignSelectedPoints(true));
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.y,
               hist.document().pieces[0].boundary[diffIdx].pos.y, 1e-3);

    // DeleteEntity (whole piece)
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidB);
    CHECK(tm.deleteSelection(true));
    CHECK(hist.document().pieces.size() == 1);

    // MeasureDistance, CompareSegments, WalkPiece (+ toggleWalkDirection)
    hist.reset(makeTwoPieceDoc());
    pidA = hist.document().pieces[0].id;
    pidB = hist.document().pieces[1].id;
    tm.rebuildSpatialIndex();

    tm.setActiveTool(ToolId::MeasureDistance);
    tm.onMousePress({0.0, 0.0}, 8.0, false, false);
    tm.onMouseMove({30.0, 40.0}, 8.0, false, false);
    tm.onMouseRelease({30.0, 40.0}, 8.0, false, false);
    CHECK(tm.preview().hasMeasureLine);
    CHECK(tm.preview().measureLabel.find("50.00") != std::string::npos);

    tm.selection().clear();
    tm.selection().segments.insert({pidA, 0});
    tm.selection().segments.insert({pidB, 0});
    CHECK(tm.compareSelectedSegments());
    CHECK(tm.preview().statusMessage.find("差值") != std::string::npos);

    // Rotate & Grainline keyboard shortcuts (PatternStudioHabit preset for - / = micro-rotate)
    tm.shortcuts().setProfile(ShortcutProfile::PatternStudioHabit);
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    double rot0 = hist.document().pieces[0].transform.rotationDeg();
    CHECK(tm.handleKeyPress("]"));
    CHECK_NEAR(hist.document().pieces[0].transform.rotationDeg(), rot0 + 90.0, 1e-3);
    CHECK(tm.handleKeyPress("["));
    CHECK_NEAR(hist.document().pieces[0].transform.rotationDeg(), rot0, 1e-3);
    CHECK(tm.handleKeyPress("="));
    CHECK_NEAR(hist.document().pieces[0].transform.rotationDeg(), rot0 + 1.0, 1e-3);
    CHECK(tm.handleKeyPress("Shift+="));
    CHECK_NEAR(hist.document().pieces[0].transform.rotationDeg(), rot0 + 6.0, 1e-3);
    CHECK(tm.handleKeyPress("-"));
    CHECK_NEAR(hist.document().pieces[0].transform.rotationDeg(), rot0 + 5.0, 1e-3);
    CHECK(tm.handleKeyPress("Shift+-"));
    CHECK_NEAR(hist.document().pieces[0].transform.rotationDeg(), rot0, 1e-3);
    CHECK(tm.handleKeyPress("Ctrl+/"));
    tm.shortcuts().setProfile(ShortcutProfile::OptitexNative);

    // Empirical Optitex PDS 19 Click-to-Walk (W):
    //   Click 1: Moving piece (RED DOT), Click 2: Stationary piece (snap, RED DOT, ZERO overlap),
    //   Hover move MUST NOT move piece (0.000mm drift!),
    //   Click 3+: Walk along Stationary contour (BIG RED X!), Ctrl+W options, stepWalk, ratio, pivot, reconnect, F11/F12, Esc restore keeping notches
    Vec2 walkPtA = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos) +
                    hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[2].pos)) * 0.5;
    Vec2 statPtB = (hist.document().pieces[1].transform.apply(hist.document().pieces[1].boundary[3].pos) +
                    hist.document().pieces[1].transform.apply(hist.document().pieces[1].boundary[0].pos)) * 0.5;
    tm.setActiveTool(ToolId::WalkPiece);
    // Click 1: Moving piece (A) -> RED DOT pick-1 anchor marker
    CHECK(tm.onMousePress(walkPtA, 15.0, false, false));
    CHECK(tm.preview().statusMessage.find("固定纸样") != std::string::npos);
    CHECK(!tm.preview().hasWalkGhost);
    CHECK(tm.preview().hasWalkPick1);
    CHECK(!tm.preview().walkShowRedX);
    CHECK(tm.preview().walkPick1PieceId == pidA);
    CHECK(!tm.isWalkPairActive());

    // Click 2: Stationary piece (B) -> immediate kissing snap, RED DOT (!walkShowRedX), ZERO interior overlap
    CHECK(tm.onMousePress(statPtB, 15.0, false, false));
    CHECK(!tm.preview().hasWalkPick1);
    CHECK(!tm.preview().walkShowRedX);
    CHECK(tm.isWalkPairActive());
    CHECK(tm.preview().hasWalkGhost);
    CHECK(tm.preview().walkPieceId == pidA);
    CHECK(tm.preview().walkHudText.find("Ctrl+W") != std::string::npos);
    // Mouse release after Click 2 must NEVER exit Walk!
    tm.onMouseRelease(statPtB, 15.0, false, false);
    CHECK(tm.isWalkPairActive());
    CHECK(tm.activeTool() == ToolId::WalkPiece);
    {
        Piece ghost = hist.document().pieces[0];
        ghost.transform = tm.preview().walkTransform;
        auto ghostPoly = pieceWorldSewPolygon(ghost, 1.0);
        auto statPoly = pieceWorldSewPolygon(hist.document().pieces[1], 1.0);
        CHECK(!pointInPolygon(polygonCentroid(ghostPoly), statPoly));
    }

    // CRITICAL: Hover move WITHOUT clicking MUST NOT move walking piece (0.000mm drift!)
    BBox bBWalk = pieceWorldBBox(hist.document().pieces[1]);
    double distBeforeHover = tm.walkState().distStationaryMm;
    Transform2D tfBeforeHover = tm.preview().walkTransform;
    tm.onMouseMove({bBWalk.minX, bBWalk.maxY - 20.0}, 15.0, false, false);
    tm.onMouseMove({bBWalk.minX + 60.0, bBWalk.maxY}, 15.0, false, false);
    CHECK_NEAR(tm.walkState().distStationaryMm, distBeforeHover, 1e-6);
    CHECK_NEAR(tm.preview().walkTransform.translation.x, tfBeforeHover.translation.x, 1e-6);
    CHECK_NEAR(tm.preview().walkTransform.translation.y, tfBeforeHover.translation.y, 1e-6);
    CHECK(!tm.preview().walkShowRedX);

    // Click 3 & Click 4: Click-to-Walk around corner -> walkShowRedX == true + trails!
    CHECK(tm.onMousePress({bBWalk.minX, bBWalk.maxY - 20.0}, 15.0, false, false));
    CHECK(tm.preview().walkShowRedX);
    CHECK(tm.onMousePress({bBWalk.minX + 60.0, bBWalk.maxY}, 15.0, false, false));
    CHECK(tm.preview().walkShowRedX);
    CHECK(tm.preview().walkTrailStationary.size() >= 2);
    CHECK(tm.preview().walkTrailWalking.size() >= 2);

    // stepWalk(+1 / -1) moves by exact stepMm (3.20mm default)
    double dStep0 = tm.walkState().distStationaryMm;
    CHECK(tm.stepWalk(1));
    CHECK_NEAR(tm.walkState().distStationaryMm, dStep0 + 3.2, 1e-2);
    CHECK(tm.stepWalk(-1));
    CHECK_NEAR(tm.walkState().distStationaryMm, dStep0, 1e-2);

    // applyWalkOptions: distance & ratio scaling
    {
        auto opts = tm.walkState();
        opts.distStationaryMm = 120.0;
        opts.ratioMoving = 1.25;
        opts.notchType = NotchType::TNotch;
        CHECK(tm.applyWalkOptions(opts, true));
        CHECK_NEAR(tm.walkState().distStationaryMm, 120.0, 0.2);
        CHECK_NEAR(tm.walkState().distMovingMm, 120.0 * 1.25, 0.5);
        CHECK(tm.walkState().notchType == NotchType::TNotch);
    }

    // F11 flips direction live, Shift+F11 / Ctrl+F11 pivot piece around contact
    bool cwBefore = tm.walkState().clockwise;
    CHECK(tm.handleKeyPress("F11"));
    CHECK(tm.walkState().clockwise == !cwBefore);
    double rotBeforePivot = tm.preview().walkTransform.rotationDeg();
    CHECK(tm.handleKeyPress("Shift+F11"));
    CHECK_NEAR(std::fabs(tm.preview().walkTransform.rotationDeg() - rotBeforePivot), 5.0, 0.1);
    CHECK(tm.handleKeyPress("Ctrl+F11"));
    CHECK_NEAR(tm.preview().walkTransform.rotationDeg(), rotBeforePivot, 0.1);

    // F12 dual-piece notch, Ctrl+F12 stationary only, Shift+F12 walking only (uses TNotch from walkOpts!)
    size_t nA0 = hist.document().pieces[0].notches.size();
    size_t nB0 = hist.document().pieces[1].notches.size();
    CHECK(tm.handleKeyPress("F12"));
    CHECK(hist.document().pieces[0].notches.size() == nA0 + 1);
    CHECK(hist.document().pieces[1].notches.size() == nB0 + 1);
    CHECK(hist.document().pieces[0].notches.back().type == NotchType::TNotch);
    CHECK(tm.handleKeyPress("Ctrl+F12"));
    CHECK(hist.document().pieces[0].notches.size() == nA0 + 1);
    CHECK(hist.document().pieces[1].notches.size() == nB0 + 2);
    CHECK(tm.handleKeyPress("Shift+F12"));
    CHECK(hist.document().pieces[0].notches.size() == nA0 + 2);
    CHECK(hist.document().pieces[1].notches.size() == nB0 + 2);

    // Verify F12 matching notch accuracy < 0.1 mm in world coords
    {
        Piece ghost = hist.document().pieces[0];
        ghost.transform = tm.preview().walkTransform;
        Vec2 nWWorld = ghost.transform.apply(notchAnchorLocal(ghost, ghost.notches.back()));
        Vec2 nSWorld = hist.document().pieces[1].transform.apply(
            notchAnchorLocal(hist.document().pieces[1], hist.document().pieces[1].notches.back()));
        CHECK((nWWorld - nSWorld).length() < 0.1);
    }

    // reconnectWalk resets delta=0 & walkShowRedX=false
    CHECK(tm.reconnectWalk());
    CHECK(!tm.preview().walkShowRedX);
    CHECK_NEAR(tm.walkState().distStationaryMm, 0.0, 1e-4);

    // finishWalkAndRestore(false) restores piece, PRESERVES notches, and STAYS in Walk tool!
    tm.finishWalkAndRestore(false);
    CHECK(!tm.preview().hasWalkGhost);
    CHECK(!tm.isWalkPairActive());
    CHECK(tm.activeTool() == ToolId::WalkPiece);
    CHECK(hist.document().pieces[0].notches.size() == nA0 + 2);
    CHECK(hist.document().pieces[1].notches.size() == nB0 + 2);

    // Test commitWalkPiecePosition drops walking piece permanently in HistoryManager
    CHECK(tm.onMousePress(walkPtA, 15.0, false, false));
    CHECK(tm.onMousePress(statPtB, 15.0, false, false));
    CHECK(tm.isWalkPairActive());
    Transform2D targetTf = tm.preview().walkTransform;
    CHECK(tm.commitWalkPiecePosition());
    CHECK(!tm.isWalkPairActive());
    CHECK_NEAR(hist.document().pieces[0].transform.translation.x, targetTf.translation.x, 1e-3);
    CHECK_NEAR(hist.document().pieces[0].transform.translation.y, targetTf.translation.y, 1e-3);

    // Esc exits cleanly to Select
    CHECK(tm.handleKeyPress("Esc"));
    CHECK(tm.activeTool() == ToolId::Select);
}

static void testRound3InteractionsAndHover() {
    HistoryManager hist;
    hist.reset(makeTwoPieceDoc());
    ToolManager tm(hist);
    EntityId pidA = hist.document().pieces[0].id;
    Vec2 p0 = hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos);
    Vec2 pMid0 = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos) +
                  hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos)) * 0.5;

    // 1. Hover feedback across tools
    tm.setActiveTool(ToolId::Select);
    CHECK(tm.onMouseMove(p0, 12.0, false, false));
    CHECK(tm.preview().hasHover && tm.preview().hoverKind == HitKind::Point);

    tm.setActiveTool(ToolId::AddPoint);
    CHECK(tm.onMouseMove(pMid0, 12.0, false, false));
    CHECK(tm.preview().hasHover && tm.preview().hoverLabel.find("距起点") != std::string::npos);

    tm.setActiveTool(ToolId::AddNotch);
    CHECK(tm.onMouseMove(pMid0, 12.0, false, false));
    CHECK(tm.preview().hasHover && tm.preview().hoverLabel.find("距终点") != std::string::npos);

    tm.setActiveTool(ToolId::SeamAllowance);
    CHECK(tm.onMouseMove(pMid0, 12.0, false, false));
    CHECK(tm.preview().hasHover && tm.preview().hoverLabel.find("当前缝份") != std::string::npos);

    tm.setActiveTool(ToolId::CutPiece);
    CHECK(tm.onMouseMove({pMid0.x, pMid0.y + 4.0}, 12.0, false, false));
    CHECK(tm.preview().hasHover);
    CHECK_NEAR(tm.preview().hoverPosWorld.y, pMid0.y, 1e-2);

    tm.setActiveTool(ToolId::WalkPiece);
    CHECK(tm.onMouseMove(pMid0, 12.0, false, false));
    CHECK(tm.preview().hasHover && tm.preview().hoverLabel.find("移动片起点") != std::string::npos);

    // 2. MovePoint (M): Click-Move-Click (commit + cancel) + hasMoveHud
    double origX = hist.document().pieces[0].boundary[0].pos.x;
    double origY = hist.document().pieces[0].boundary[0].pos.y;
    tm.setActiveTool(ToolId::MovePoint);
    CHECK(tm.onMousePress(p0, 12.0, false, false));
    CHECK(tm.onMouseRelease(p0, 12.0, false, false));
    CHECK(tm.isClickMoveActive());
    CHECK(tm.onMouseMove({p0.x + 25.0, p0.y + 15.0}, 12.0, false, false));
    CHECK(tm.preview().hasMoveHud);
    CHECK(tm.preview().moveHudText.find("ΔX") != std::string::npos);
    // Cancel via right-click restores exact original coords
    CHECK(tm.onRightClickFinish());
    CHECK(!tm.isClickMoveActive());
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.x, origX, 1e-4);
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.y, origY, 1e-4);

    // Click-Move-Click commit -> populates pendingMoveConfirm_ for MovePointDialog!
    CHECK(tm.onMousePress(p0, 12.0, false, false));
    CHECK(tm.onMouseRelease(p0, 12.0, false, false));
    CHECK(tm.isClickMoveActive());
    CHECK(tm.onMouseMove({p0.x + 20.0, p0.y - 10.0}, 12.0, false, false));
    CHECK(tm.onMousePress({p0.x + 20.0, p0.y - 10.0}, 12.0, false, false));
    CHECK(!tm.isClickMoveActive());
    CHECK(tm.pendingMoveConfirm().active);
    CHECK_NEAR(tm.pendingMoveConfirm().dxMm, 20.0, 1e-3);
    CHECK_NEAR(tm.pendingMoveConfirm().dyMm, -10.0, 1e-3);
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.x, origX + 20.0, 1e-3);
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.y, origY - 10.0, 1e-3);

    // adjustLastPointMove updates coordinates precisely & clears pending confirm
    CHECK(tm.adjustLastPointMove(30.0, -5.0));
    CHECK(!tm.pendingMoveConfirm().active);
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.x, origX + 30.0, 1e-3);
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.y, origY - 5.0, 1e-3);

    // cancelLastPointMove reverts back to exact original coordinates
    CHECK(tm.cancelLastPointMove());
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.x, origX, 1e-3);
    CHECK_NEAR(hist.document().pieces[0].boundary[0].pos.y, origY, 1e-3);
    tm.rebuildSpatialIndex();

    // 3. MultiMove (Q): clicking inside selection BBox (not directly on a vertex) drags ALL selected points
    BBox bA = pieceWorldBBox(hist.document().pieces[0]);
    tm.setActiveTool(ToolId::MultiMove);
    tm.onMousePress({bA.minX - 15.0, bA.maxY - 30.0}, 8.0, false, false);
    tm.onMouseMove({bA.maxX + 15.0, bA.maxY + 15.0}, 8.0, false, false);
    tm.onMouseRelease({bA.maxX + 15.0, bA.maxY + 15.0}, 8.0, false, false);
    CHECK(tm.selection().points.size() == 2);
    // Click directly at midpoint between the two selected top vertices (inside selection BBox, not on a vertex!)
    const auto& pMulti = hist.document().pieces[0];
    Vec2 insideTop = (pMulti.transform.apply(pMulti.boundary[2].pos) +
                      pMulti.transform.apply(pMulti.boundary[3].pos)) * 0.5;
    CHECK(tm.onMousePress(insideTop, 10.0, false, false));
    CHECK(tm.onMouseMove({insideTop.x, insideTop.y + 18.0}, 10.0, false, false));
    CHECK(tm.onMouseRelease({insideTop.x, insideTop.y + 18.0}, 10.0, false, false));
    CHECK_NEAR(pieceWorldBBox(hist.document().pieces[0]).maxY, bA.maxY + 18.0, 1.0);
    hist.undo();
    tm.rebuildSpatialIndex();

    // 4. SeamAllowance (S): Shift-click segment range keeps tool active
    tm.setActiveTool(ToolId::SeamAllowance);
    tm.defaultSeamMm = 18.0;
    Vec2 s0 = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos) +
               hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos)) * 0.5;
    Vec2 s2 = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[2].pos) +
               hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[3].pos)) * 0.5;
    CHECK(tm.onMousePress(s0, 12.0, false, false));
    CHECK(tm.activeTool() == ToolId::SeamAllowance);
    CHECK_NEAR(hist.document().pieces[0].boundary[0].seamAllowance, 18.0, 1e-4);
    CHECK(tm.onMousePress(s2, 12.0, true, false));
    CHECK_NEAR(hist.document().pieces[0].boundary[1].seamAllowance, 18.0, 1e-4);
    CHECK_NEAR(hist.document().pieces[0].boundary[2].seamAllowance, 18.0, 1e-4);

    // 5. CutPiece (C): snapped two-point cut preserves seam allowance
    BBox bCut = pieceWorldBBox(hist.document().pieces[0]);
    tm.setActiveTool(ToolId::CutPiece);
    CHECK(tm.onMousePress({bCut.minX - 5.0, bCut.center().y}, 15.0, false, false));
    CHECK(tm.onMousePress({bCut.maxX + 5.0, bCut.center().y}, 15.0, false, false));
    CHECK(hist.document().pieces.size() == 3);
    // Find resulting child pieces belonging to old piece name
    for (const auto& pc : hist.document().pieces) {
        if (pc.name.find("前片_") != std::string::npos) {
            CHECK(pc.boundary[0].seamAllowance > 1.0);
        }
    }
    (void)pidA;
}

static void testRound5Complete12CategoryTools() {
    HistoryManager hist;
    hist.reset(makeTwoPieceDoc());
    ToolManager tm(hist);
    EntityId pidA = hist.document().pieces[0].id;
    EntityId pidB = hist.document().pieces[1].id;

    // 1. NewRectPiece & NewCirclePiece
    CHECK(tm.addNewRectanglePiece("贴袋", 120.0, 140.0, "主布", 10.0));
    CHECK(hist.document().pieces.size() == 3);
    CHECK(tm.addNewCirclePiece("垫肩", 45.0, "粘合衬", 8.0));
    CHECK(hist.document().pieces.size() == 4);

    // 2. Copy / Paste / Duplicate (Ctrl+C / Ctrl+V)
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.handleKeyPress("Ctrl+C"));
    CHECK(tm.handleKeyPress("Ctrl+V"));
    CHECK(hist.document().pieces.size() == 5);
    CHECK(tm.duplicateSelectedPiece());
    CHECK(hist.document().pieces.size() == 6);

    // 3. ArrangeWorkspace (Ctrl+K) -> 0 overlapping piece BBoxes!
    CHECK(tm.handleKeyPress("Ctrl+K"));
    {
        const auto& pcs = hist.document().pieces;
        for (size_t i = 0; i < pcs.size(); ++i) {
            BBox bi = pieceWorldBBox(pcs[i]);
            for (size_t j = i + 1; j < pcs.size(); ++j) {
                BBox bj = pieceWorldBBox(pcs[j]);
                // Allow edge touch within 0.5mm
                bool sep = (bi.maxX <= bj.minX + 0.5) || (bj.maxX <= bi.minX + 0.5) ||
                           (bi.maxY <= bj.minY + 0.5) || (bj.maxY <= bi.minY + 0.5);
                CHECK(sep);
            }
        }
    }

    // 4. RestorePiecePos (Ctrl+Alt+R)
    Transform2D baseTfA = hist.baseSnapshot().pieces[0].transform;
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    tm.rotateSelectedPieces(30.0);
    CHECK(tm.handleKeyPress("Ctrl+Alt+R"));
    CHECK_NEAR(hist.document().pieces[0].transform.translation.x, baseTfA.translation.x, 1e-3);
    CHECK_NEAR(hist.document().pieces[0].transform.translation.y, baseTfA.translation.y, 1e-3);
    CHECK_NEAR(hist.document().pieces[0].transform.rotationRad, baseTfA.rotationRad, 1e-3);

    // 5. VerticalGrainline
    CHECK(tm.setSelectedVerticalGrainline());
    {
        Vec2 gd = hist.document().pieces[0].grainline.end - hist.document().pieces[0].grainline.start;
        CHECK_NEAR(gd.x, 0.0, 1e-2);
        CHECK(std::fabs(gd.y) > 10.0);
    }

    // 6. CleanupPoints (Ctrl+Q) removes collinear redundant point
    {
        Vec2 segMid = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos) +
                       hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos)) * 0.5;
        tm.setActiveTool(ToolId::AddPoint);
        CHECK(tm.onMousePress(segMid, 12.0, false, false));
        size_t nWithExtra = hist.document().pieces[0].boundary.size();
        tm.selection().clear();
        tm.selection().pieceIds.insert(pidA);
        CHECK(tm.handleKeyPress("Ctrl+Q"));
        CHECK(hist.document().pieces[0].boundary.size() < nWithExtra);
    }

    // 7. CreatePleat (L) & PleatLine (Shift+L)
    CHECK(tm.handleKeyPress("L") && tm.activeTool() == ToolId::CreatePleat);
    tm.selection().clear();
    tm.selection().segments.insert({pidA, 0});
    double widthBeforePleat = pieceLocalBBox(hist.document().pieces[0]).width();
    CHECK(tm.createPleatOnSelection(20.0, true));
    CHECK(pieceLocalBBox(hist.document().pieces[0]).width() >= widthBeforePleat);
    CHECK(tm.handleKeyPress("Shift+L") && tm.activeTool() == ToolId::PleatLine);
    CHECK(tm.addPleatLineOnSelection());

    // 8. CloseDart
    tm.selection().clear();
    tm.selection().segments.insert({pidB, 0});
    CHECK(tm.createDartOnSelection(24.0, 80.0));
    CHECK(tm.closeSelectedDart());

    // 9. AddFullness (slash & spread)
    double wB0 = pieceLocalBBox(hist.document().pieces[1]).width();
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidB);
    CHECK(tm.addFullnessOnSelection(30.0));
    CHECK(pieceLocalBBox(hist.document().pieces[1]).width() > wB0 + 10.0);

    // 10. HalfClose (Ctrl+H)
    tm.selection().clear();
    tm.selection().segments.insert({pidB, 0});
    CHECK(tm.handleKeyPress("Ctrl+H"));
    CHECK(hist.document().pieces[1].isHalfFolded);

    // 11. MirrorInternals across segment 0
    {
        tm.selection().clear();
        Vec2 ctrA = pieceWorldBBox(hist.document().pieces[0]).center();
        CHECK(tm.addTextAt(pidA, ctrA, "参考", 10.0));
        size_t inBefore = hist.document().pieces[0].internals.size();
        tm.selection().clear();
        tm.selection().segments.insert({pidA, 0});
        CHECK(tm.mirrorSelectedInternals());
        CHECK(hist.document().pieces[0].internals.size() > inBefore);
    }

    // 12. ConvertInternalToSeam (requires >=3 point internal contour)
    {
        Vec2 ctrA = pieceWorldBBox(hist.document().pieces[0]).center();
        CHECK(tm.createInternalCircleAt(pidA, ctrA, 35.0));
        EntityId circleInId = hist.document().pieces[0].internals.back().id;
        tm.selection().clear();
        tm.selection().internals.insert({pidA, circleInId});
        CHECK(tm.convertSelectedInternalToSeam());
    }
}

static void testRound6GranularFiltersInternalSeamAndColors() {
    // 1. All granular filter presets + new bits
    SelectionFilter flt;
    CHECK(flt.mask() == FilterAll);
    CHECK(flt.isEnabled(FilterInternalPoint));
    CHECK(flt.isEnabled(FilterInternalClosed));

    flt.applyPreset(FilterPreset::CurvePointsOnly);
    CHECK(flt.mask() == FilterCurvePoint);

    flt.applyPreset(FilterPreset::CornerPointsOnly);
    CHECK(flt.mask() == FilterCornerPoint);

    flt.applyPreset(FilterPreset::InternalPointsOnly);
    CHECK(flt.mask() == FilterInternalPoint);

    flt.applyPreset(FilterPreset::InternalLinesOnly);
    CHECK(flt.mask() == FilterInternal);

    flt.applyPreset(FilterPreset::InternalClosedOnly);
    CHECK(flt.mask() == FilterInternalClosed);

    flt.applyPreset(FilterPreset::PointsOnly);
    CHECK(flt.isEnabled(FilterPoint) && flt.isEnabled(FilterCurvePoint) &&
          flt.isEnabled(FilterCornerPoint) && flt.isEnabled(FilterInternalPoint));
    CHECK(!flt.isEnabled(FilterPiece));

    flt.applyPreset(FilterPreset::InternalsOnly);
    CHECK(flt.isEnabled(FilterInternal) && flt.isEnabled(FilterInternalClosed) &&
          flt.isEnabled(FilterInternalPoint) && flt.isEnabled(FilterNotch));
    CHECK(!flt.isEnabled(FilterPiece));

    // 2. Closed internal shape seam S + 10x F5 swap + remove seam
    HistoryManager hist;
    hist.reset(makeTwoPieceDoc());
    ToolManager tm(hist);
    EntityId pidA = hist.document().pieces[0].id;
    Vec2 ctrA = pieceWorldBBox(hist.document().pieces[0]).center();
    CHECK(tm.createInternalCircleAt(pidA, ctrA, 40.0));
    EntityId cid = hist.document().pieces[0].internals.back().id;

    tm.selection().clear();
    tm.selection().internals.insert({pidA, cid});
    CHECK(tm.applySeamAllowance(8.0));
    {
        const auto& sh = hist.document().pieces[0].internals.back();
        CHECK(sh.seamVisible);
        CHECK_NEAR(sh.seamAllowance, 8.0, 1e-4);
        CHECK(!sh.cachedSeamOutline.empty());
    }

    // 10x F5 toggle on selected internal closed shape
    bool origCutFlag = hist.document().pieces[0].internals.back().isCutLinePrimary;
    for (int i = 0; i < 10; ++i) {
        CHECK(tm.toggleSewCutModeOnSelection());
    }
    CHECK(hist.document().pieces[0].internals.back().isCutLinePrimary == origCutFlag);

    // toggleInternalSeamModeOnSelection with no explicit internal selected toggles all closed internals with seam
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.toggleInternalSeamModeOnSelection());
    CHECK(hist.document().pieces[0].internals.back().isCutLinePrimary == !origCutFlag);

    // Remove seam on selected internal
    tm.selection().clear();
    tm.selection().internals.insert({pidA, cid});
    CHECK(tm.removeSelectedSeam());
    CHECK_NEAR(hist.document().pieces[0].internals.back().seamAllowance, 0.0, 1e-4);

    // 3. setFabricColor / resetFabricColor + undo/redo
    CHECK(tm.setFabricColor("主布", "#2B6CB0"));
    CHECK(hist.document().fabricColors.count("主布") == 1);
    CHECK(hist.document().fabricColors.at("主布") == "#2B6CB0");
    CHECK(hist.undo());
    CHECK(hist.document().fabricColors.count("主布") == 0);
    CHECK(hist.redo());
    CHECK(hist.document().fabricColors.at("主布") == "#2B6CB0");
    CHECK(tm.resetFabricColor("主布"));
    CHECK(hist.document().fabricColors.count("主布") == 0);

    // 4. activeToolCursorHint across tools & walk steps
    tm.setActiveTool(ToolId::Select);
    CHECK(tm.activeToolCursorHint().find("选择") != std::string::npos);
    tm.setActiveTool(ToolId::MovePoint);
    CHECK(tm.activeToolCursorHint().find("移动点") != std::string::npos);
    tm.setActiveTool(ToolId::WalkPiece);
    CHECK(tm.activeToolCursorHint().find("移动片起点") != std::string::npos);
    Vec2 walkPtA = (hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos) +
                    hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[2].pos)) * 0.5;
    Vec2 statPtB = (hist.document().pieces[1].transform.apply(hist.document().pieces[1].boundary[3].pos) +
                    hist.document().pieces[1].transform.apply(hist.document().pieces[1].boundary[0].pos)) * 0.5;
    CHECK(tm.onMousePress(walkPtA, 15.0, false, false));
    CHECK(tm.activeToolCursorHint().find("固定片贴合") != std::string::npos);
    CHECK(tm.onMousePress(statPtB, 15.0, false, false));
    CHECK(tm.activeToolCursorHint().find("Ctrl+W") != std::string::npos);
}

static void testHelpRegistryAndDialogs() {
    const auto& reg = ToolHelpRegistry::instance();
    CHECK(reg.allItems().size() >= 165);

    // Every single ToolId descriptor key must exist in ToolHelpRegistry
    for (const auto& d : allToolDescriptors()) {
        const auto* item = reg.find(d.key);
        CHECK(item != nullptr);
        if (item) {
            CHECK(!item->titleZh.empty());
            CHECK(!item->summary.empty());
            CHECK(!item->steps.empty());
        }
    }

    // All 11 filter toggles + 4 presets + Round 2/4 PDS alignment help IDs
    const char* extraIds[] = {
        "filter_point", "filter_curve_point", "filter_corner_point", "filter_segment",
        "filter_internal", "filter_notch", "filter_drill", "filter_dart",
        "filter_grainline", "filter_text", "filter_piece",
        "filter_preset_all", "filter_preset_points", "filter_preset_internals", "filter_preset_pieces",
        "toggle_sew_cut_f5", "swap_sew_cut", "convert_all_cut_f5",
        "walk_piece", "walk_notch_f12", "toggle_piece_panel",
        "walk_options_ctrl_w", "walk_step_prev", "walk_step_next",
        "walk_notch_both", "walk_notch_stat", "walk_notch_move",
        "walk_reconnect", "walk_apply", "walk_ratio_move", "walk_ratio_stat",
        "walk_dist_move", "walk_dist_stat", "walk_step_size",
        "walk_notch_type", "walk_notch_cmd", "walk_skip_dart", "walk_skip_pleat",
        "walk_notch_on_pt", "walk_dir_cw", "walk_dir_ccw",
        "toolbox_tab_tools", "toolbox_tab_pieces", "status_seam_mode",
        // Round 5 complete 12-category Optitex PDS 19 entries
        "cat_favorites", "cat_general", "cat_input", "cat_points",
        "cat_move", "cat_rotate", "cat_build_cut", "cat_geometry",
        "cat_seam", "cat_dart_pleat", "cat_symmetry", "cat_grainline",
        "edit_copy", "edit_paste", "edit_duplicate", "basic_seam_dlg",
        // Round 6 granular filters, internal seam, fabric color, cursor hint & CATIA toolbars
        "filter_internal_point", "filter_internal_closed",
        "preset_curve_pts", "preset_corner_pts", "preset_int_pts", "preset_int_lines", "preset_int_closed",
        "ribbon_collapse", "fabric_color_mgr", "cursor_hint_toggle",
        "toggle_internal_seam_f5", "piece_tree", "catia_reset_layout",
        "catia_tb_0", "catia_tb_1", "catia_tb_2", "catia_tb_3",
        "catia_tb_4", "catia_tb_5", "catia_tb_6", "catia_tb_7",
        "catia_tb_8", "catia_tb_9", "catia_tb_10", "catia_tb_11",
        // Round 7 window controls, floating spec tree & animated drawers
        "toggle_spec_tree", "spec_tree_props", "toggle_inspector_drawer", "toggle_history_drawer",
        "win_minimize", "win_maximize", "win_close",
        "theme_dark", "theme_light"
    };
    for (const char* fid : extraIds) {
        CHECK(reg.find(fid) != nullptr);
    }

    // Search works for Chinese, English, shortcut
    CHECK(!reg.search("缝份").empty());
    CHECK(!reg.search("Multi Move").empty());
    CHECK(!reg.search("Ctrl+D").empty());

    // RichTooltipManager auditWidgetTree
    QWidget host;
    auto* lay = new QVBoxLayout(&host);
    auto* b1 = new QPushButton("OK", &host);
    auto* b2 = new QToolButton(&host);
    auto* cb = new QCheckBox("Opt", &host);
    auto* sp = new QSpinBox(&host);
    auto* cmb = new QComboBox(&host);
    lay->addWidget(b1);
    lay->addWidget(b2);
    lay->addWidget(cb);
    lay->addWidget(sp);
    lay->addWidget(cmb);

    std::vector<std::string> missing;
    CHECK(!RichTooltipManager::auditWidgetTree(&host, missing));
    CHECK(missing.size() == 5);

    auto& rt = RichTooltipManager::instance();
    rt.attach(b1, "select");
    rt.attach(b2, "move_point");
    rt.attach(cb, "filter_point");
    rt.attach(sp, "nest_sets_spin");
    rt.attach(cmb, "panel_fabric_filter");
    CHECK(RichTooltipManager::auditWidgetTree(&host, missing));
    CHECK(missing.empty());

    // Round 7 dark theme default + toggle + popupWidget()
    CHECK(rt.isDarkTheme());
    rt.setDarkTheme(false);
    CHECK(!rt.isDarkTheme());
    rt.setDarkTheme(true);
    CHECK(rt.isDarkTheme());
    rt.showTooltipFor(b1, "select");
    CHECK(rt.popupWidget() != nullptr);
    rt.hideTooltip();

    // NoviceGuideDialog
    NoviceGuideDialog guide;
    CHECK(guide.chapterCount() == 8);
    guide.openSection(7);
    guide.searchAndHighlight("排料");
    guide.searchAndHighlight("");

    // OnboardingTourDialog
    OnboardingTourDialog tour;
    CHECK(tour.stepCount() == 5);
}

void testAddNotchPointFirstAndConfirmDialog() {
    HistoryManager hist;
    hist.reset(makeTwoPieceDoc());
    ToolManager tm(hist);
    const EntityId pid = hist.document().pieces[0].id;
    const size_t origVerts = hist.document().pieces[0].boundary.size();
    const size_t origNotches = hist.document().pieces[0].notches.size();
    const size_t origHistSteps = hist.entries().size();

    const Vec2 pA = hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[0].pos);
    const Vec2 pB = hist.document().pieces[0].transform.apply(hist.document().pieces[0].boundary[1].pos);
    const Vec2 mid = (pA + pB) * 0.5;
    const double segLen = (pB - pA).length();

    // 1. Click edge with AddNotch: inserts vertex first AND attaches notch on it
    tm.setActiveTool(ToolId::AddNotch);
    CHECK(tm.onMousePress(mid, 12.0, false, false));
    CHECK(hist.document().pieces[0].boundary.size() == origVerts + 1);
    CHECK(hist.document().pieces[0].notches.size() == origNotches + 1);
    CHECK_NEAR(hist.document().pieces[0].notches.back().t, 0.0, 1e-6);
    CHECK(tm.pendingNotchConfirm().active);
    CHECK(!tm.pendingNotchConfirm().isOnExistingPoint);
    CHECK_NEAR(tm.pendingNotchConfirm().segLenMm, segLen, 0.05);
    CHECK_NEAR(tm.pendingNotchConfirm().distFromPrevMm, segLen * 0.5, 0.5);
    CHECK_NEAR(tm.pendingNotchConfirm().distToNextMm, segLen * 0.5, 0.5);

    // 2. Adjust to 30mm from previous point with UNotch (W=4.5, D=6.0) keeping 1 history step
    CHECK(tm.adjustLastNotchPlacement(30.0, true, NotchType::UNotch, 6.0, 4.5));
    CHECK(!tm.pendingNotchConfirm().active);
    CHECK(hist.entries().size() == origHistSteps + 1);
    CHECK(hist.document().pieces[0].boundary.size() == origVerts + 1);
    CHECK(hist.document().pieces[0].notches.size() == origNotches + 1);
    const auto& nPlaced = hist.document().pieces[0].notches.back();
    CHECK(nPlaced.type == NotchType::UNotch);
    CHECK_NEAR(nPlaced.depthMm, 6.0, 1e-4);
    CHECK_NEAR(nPlaced.widthMm, 4.5, 1e-4);
    CHECK_NEAR(nPlaced.t, 0.0, 1e-6);
    const Vec2 insertedPos = hist.document().pieces[0].transform.apply(
        hist.document().pieces[0].boundary[nPlaced.segmentIndex].pos);
    CHECK_NEAR((insertedPos - pA).length(), 30.0, 0.1);

    // 3. Cancel restores exact original vertices & notches
    CHECK(tm.onMousePress(mid, 12.0, false, false));
    CHECK(tm.pendingNotchConfirm().active);
    CHECK(tm.cancelLastNotchPlacement());
    CHECK(!tm.pendingNotchConfirm().active);
    CHECK(hist.document().pieces[0].boundary.size() == origVerts + 1);
    CHECK(hist.document().pieces[0].notches.size() == origNotches + 1);

    // 4. All 6 notch types exist cleanly and match expected enum ints
    CHECK(static_cast<int>(NotchType::Slit) == 0);
    CHECK(static_cast<int>(NotchType::VNotch) == 1);
    CHECK(static_cast<int>(NotchType::TNotch) == 2);
    CHECK(static_cast<int>(NotchType::Castle) == 3);
    CHECK(static_cast<int>(NotchType::UNotch) == 4);
    CHECK(static_cast<int>(NotchType::LNotch) == 5);
    (void)pid;
}

void testHiddenSpaceSwitching() {
    HistoryManager hist;
    hist.reset(makeTwoPieceDoc());
    ToolManager tm(hist);
    const EntityId pidA = hist.document().pieces[0].id;
    const EntityId pidB = hist.document().pieces[1].id;
    const Vec2 ctrA = pieceWorldBBox(hist.document().pieces[0]).center();
    const Vec2 ctrB = pieceWorldBBox(hist.document().pieces[1]).center();

    // Hide piece A
    CHECK(hist.executeMutation("hide_a", "隐藏片A", {pidA}, [pidA](PatternDocument& d) {
        auto* p = d.findPiece(pidA);
        if (!p) return false;
        p->visible = false;
        return true;
    }));
    tm.rebuildSpatialIndex();

    // In Visible Space: piece A is NOT hit, piece B IS hit
    CHECK(!tm.viewingHiddenSpace());
    CHECK(tm.spatialIndex().hitTest(hist.document(), ctrA, 10.0, FilterPiece).pieceId == kInvalidId);
    CHECK(tm.spatialIndex().hitTest(hist.document(), ctrB, 10.0, FilterPiece).pieceId == pidB);

    // Switch to Hidden Space: piece A IS hit, piece B is NOT hit
    tm.setViewingHiddenSpace(true);
    CHECK(tm.viewingHiddenSpace());
    CHECK(tm.spatialIndex().hitTest(hist.document(), ctrA, 10.0, FilterPiece).pieceId == pidA);
    CHECK(tm.spatialIndex().hitTest(hist.document(), ctrB, 10.0, FilterPiece).pieceId == kInvalidId);

    // Switch back to Visible Space
    tm.setViewingHiddenSpace(false);
    CHECK(!tm.viewingHiddenSpace());
    CHECK(tm.spatialIndex().hitTest(hist.document(), ctrB, 10.0, FilterPiece).pieceId == pidB);
}

static void testTier2ShortcutsAndInteractiveUndoRedo() {
    // 1. ShortcutProfileManager dual profiles, independent override, custom key & JSON round-trip
    ShortcutProfileManager spm;
    CHECK(spm.profile() == ShortcutProfile::OptitexNative);
    CHECK(!spm.isIndependentOverride());
    CHECK(spm.allBindings().size() >= 76);

    // OptitexNative vs PatternStudioHabit key differences
    std::string f3Optitex = spm.resolveActionForKey("F3");
    CHECK(!f3Optitex.empty());
    std::string eqOptitex = spm.resolveActionForKey("=");
    CHECK(!eqOptitex.empty());
    CHECK(!spm.resolveActionForKey("\\").empty());

    spm.setProfile(ShortcutProfile::PatternStudioHabit);
    CHECK(spm.profile() == ShortcutProfile::PatternStudioHabit);
    std::string f3Modern = spm.resolveActionForKey("F3");
    CHECK(f3Modern != f3Optitex);
    std::string eqModern = spm.resolveActionForKey("=");
    CHECK(eqModern != eqOptitex);

    // Independent override & custom key
    spm.setIndependentOverride(true);
    CHECK(spm.isIndependentOverride());
    spm.setCustomKey("tool:seam_corner", "Ctrl+Alt+S");
    CHECK(ShortcutProfileManager::normalizeKeySequence(spm.effectiveKey("tool:seam_corner")) ==
          ShortcutProfileManager::normalizeKeySequence("Ctrl+Alt+S"));
    CHECK(spm.resolveActionForKey("Ctrl+Alt+S") == "tool:seam_corner");

    std::string stateJson = spm.exportStateJson();
    CHECK(!stateJson.empty());
    ShortcutProfileManager spmLoaded;
    CHECK(spmLoaded.importStateJson(stateJson));
    CHECK(spmLoaded.profile() == ShortcutProfile::PatternStudioHabit);
    CHECK(spmLoaded.isIndependentOverride());
    CHECK(spmLoaded.resolveActionForKey("Ctrl+Alt+S") == "tool:seam_corner");

    spmLoaded.resetCustomKeys();
    CHECK(spmLoaded.customKeyMap().empty());

    // 2. Tier 2 interactive tools & Undo/Redo closed loop
    HistoryManager hist;
    PatternDocument doc = makeTwoPieceDoc();
    syncInitialLibrary(doc);
    hist.reset(doc);
    ToolManager tm(hist);
    EntityId pidA = hist.document().pieces[0].id;
    EntityId pidB = hist.document().pieces[1].id;

    // 2a. SeamCornerTool & MatchSeam + Undo/Redo
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.applySeamCorner(CornerType::FoldedHem, 10.0));
    CHECK(hist.document().pieces[0].boundary[0].cornerType == CornerType::FoldedHem);
    CHECK(hist.undo());
    CHECK(hist.document().pieces[0].boundary[0].cornerType == CornerType::Miter);
    CHECK(hist.redo());
    CHECK(hist.document().pieces[0].boundary[0].cornerType == CornerType::FoldedHem);

    CHECK(tm.applySeamAllowance(16.0));
    CHECK(tm.matchSeamBetweenPieces(pidA, pidB));
    CHECK_NEAR(hist.document().pieces[1].boundary[0].seamAllowance, 16.0, 1e-4);
    CHECK(hist.undo());
    CHECK_NEAR(hist.document().pieces[1].boundary[0].seamAllowance, 10.0, 1e-4);
    tm.rebuildSpatialIndex();

    // 2b. DartWithCap, DartMulti, PleatWithCap, PleatToggle, FullnessTwoEnd + Undo/Redo
    tm.selection().clear();
    tm.selection().segments.insert({pidA, 0});
    CHECK(tm.createDartWithCapOnSelection(22.0, 85.0, DartFoldDir::TowardsLeg1));
    CHECK(hist.document().pieces[0].darts.size() == 1);
    CHECK(hist.undo() && hist.document().pieces[0].darts.empty());
    CHECK(hist.redo() && hist.document().pieces[0].darts.size() == 1);

    tm.selection().clear();
    tm.selection().segments.insert({pidB, 0});
    CHECK(tm.createPleatWithCapOnSelection(PleatKind::Variable, 18.0, 8.0, true));
    CHECK(hist.document().pieces[1].pleats.size() == 1);
    EntityId plId = hist.document().pieces[1].pleats[0].id;
    CHECK(tm.toggleSelectedPleat(plId));
    CHECK(!hist.document().pieces[1].pleats[0].isOpen);
    CHECK(hist.undo() && hist.document().pieces[1].pleats[0].isOpen);
    CHECK(hist.redo() && !hist.document().pieces[1].pleats[0].isOpen);

    // 2c. Notches & Buttons along segment, TrackLine, Exact segment length, Chamfer, Scale + Undo/Redo
    PatternDocument doc2 = makeTwoPieceDoc();
    syncInitialLibrary(doc2);
    hist.reset(doc2);
    pidA = hist.document().pieces[0].id;
    pidB = hist.document().pieces[1].id;
    tm.rebuildSpatialIndex();

    tm.selection().clear();
    tm.selection().segments.insert({pidA, 0});
    CHECK(tm.addNotchesAlongSelectedSegment(3, NotchType::VNotch, 5.0, 3.0, 15.0, 15.0));
    CHECK(hist.document().pieces[0].notches.size() == 3);
    CHECK(hist.undo() && hist.document().pieces[0].notches.empty());

    tm.selection().clear();
    tm.selection().segments.insert({pidA, 1});
    CHECK(tm.addButtonsAlongSelectedSegment(4, 2.5, 15.0, 15.0, 15.0));
    CHECK(hist.document().pieces[0].drillHoles.size() == 4);
    CHECK(hist.undo() && hist.document().pieces[0].drillHoles.empty());

    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.saveTrackLineOnSelection("快照1"));
    CHECK(hist.document().pieces[0].trackLines.size() == 1);
    CHECK(tm.clearTrackLinesOnSelection());
    CHECK(hist.document().pieces[0].trackLines.empty());
    CHECK(hist.undo() && hist.document().pieces[0].trackLines.size() == 1);

    tm.selection().clear();
    tm.selection().segments.insert({pidA, 0});
    CHECK(tm.setSelectedSegmentLength(240.0, true));
    CHECK_NEAR(segmentArcLength(hist.document().pieces[0], 0), 240.0, 0.2);
    CHECK(hist.undo());
    CHECK_NEAR(segmentArcLength(hist.document().pieces[0], 0), 200.0, 0.2);

    tm.selection().clear();
    tm.selection().points.insert({pidA, hist.document().pieces[0].boundary[0].id});
    CHECK(tm.chamferSelectedCorner(12.0));
    CHECK(hist.document().pieces[0].boundary.size() == 5);
    CHECK(hist.undo() && hist.document().pieces[0].boundary.size() == 4);

    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.scaleSelectedPieces(105.0, 102.0, true, true));
    CHECK_NEAR(computeBBox(rawBoundaryPoints(hist.document().pieces[0])).width(), 210.0, 0.5);
    CHECK(hist.undo());
    CHECK_NEAR(computeBBox(rawBoundaryPoints(hist.document().pieces[0])).width(), 200.0, 0.5);

    // 2d. 4 Parametric primitives + Gusset + TracePiece + FoldPiece
    CHECK(tm.addNewPolygonPiece("六角片", 6, 70.0));
    CHECK(tm.addNewSectorPiece("扇形片", 50.0, 160.0, 90.0));
    CHECK(tm.addNewArcPiece("弧腰头", 35.0, 200.0, 240.0));
    CHECK(tm.addNewSpiralPiece("螺旋片", 1.2, 30.0, 35.0));
    CHECK(tm.addNewGussetPiece(60.0, 120.0, 12.0));
    CHECK(hist.document().pieces.size() == 7);
    for (int u = 0; u < 5; ++u) CHECK(hist.undo());
    CHECK(hist.document().pieces.size() == 2);

    // 2e. M05 Constraints + Solve + Undo
    CHECK(tm.addEqualSegmentsConstraint({{pidA, 1, false}, {pidB, 3, false}}, "侧缝约束", 0.25));
    CHECK(hist.document().equalConstraints.size() == 1);
    CHECK(tm.addPointConnection(pidA, hist.document().pieces[0].boundary[0].id,
                                pidB, hist.document().pieces[1].boundary[0].id, "点连"));
    CHECK(hist.document().pointConnections.size() == 1);
    CHECK(tm.solveAllConstraints(pidA));
    CHECK(hist.undo());

    // 2f. F3 Lock piece & F9 Separate from library + Tool switching for 48..75
    tm.shortcuts().setProfile(ShortcutProfile::OptitexNative);
    tm.selection().clear();
    tm.selection().pieceIds.insert(pidA);
    CHECK(tm.handleKeyPress("F3"));
    CHECK(hist.document().pieces[0].locked);
    CHECK(tm.handleKeyPress("F3"));
    CHECK(!hist.document().pieces[0].locked);
    CHECK(tm.separateSelectedFromLibrary());
    CHECK(hist.document().pieces[0].librarySourceId == kInvalidId);

    for (int tid = 48; tid < kToolCount; ++tid) {
        ToolId tool = static_cast<ToolId>(tid);
        tm.setActiveTool(tool);
        CHECK(!tm.activeToolCursorHint().empty());
    }
    tm.escapeToSelect();
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);

    testSelectionFilterAndState();
    testToolDescriptorsAndShortcuts();
    testAllToolOperations();
    testRound3InteractionsAndHover();
    testRound5Complete12CategoryTools();
    testRound6GranularFiltersInternalSeamAndColors();
    testHelpRegistryAndDialogs();
    testAddNotchPointFirstAndConfirmDialog();
    testHiddenSpaceSwitching();
    testTier2ShortcutsAndInteractiveUndoRedo();

    std::printf("test_tools: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
