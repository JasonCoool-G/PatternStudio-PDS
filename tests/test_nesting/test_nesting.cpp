#include "pds_nesting/nesting_engine.hpp"
#include "pds_nesting/nesting_exporter.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_io/sample_patterns.hpp"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace pds::geo;
using namespace pds::nesting;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg)                                                                   \
    do {                                                                                   \
        if (!(cond)) {                                                                     \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " " << (msg) << "\n"; \
            ++g_failed;                                                                    \
            return;                                                                        \
        }                                                                                  \
    } while (0)

#define CHECK_KEEP(cond, msg)                                                              \
    do {                                                                                   \
        if (!(cond)) {                                                                     \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " " << (msg) << "\n"; \
            ++g_failed;                                                                    \
        }                                                                                  \
    } while (0)

static fs::path utf8Path(const std::string& s) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

static std::string toUtf8(const fs::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

static std::string readAllText(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

static bool angleInList(double angleDeg, const std::vector<double>& allowed) {
    double norm = normalizeAngleDeg(angleDeg);
    for (double a : allowed) {
        double diff = std::fabs(norm - normalizeAngleDeg(a));
        if (diff > 180.0) diff = 360.0 - diff;
        if (diff < 1e-3) return true;
    }
    return false;
}

static PatternDocument makeMultiFabricTestDoc() {
    PatternDocument doc;
    doc.styleName = "TestShirtStyle";
    doc.designer = "UnitTest";

    // Fabric 1: 主布 (3 pieces: Front bodice paired L/R Lock0, Back bodice Allow0And180, Sleeve paired Allow90)
    Piece front;
    front.id = doc.allocId();
    front.name = "前片";
    front.code = "FRT";
    front.fabricType = "主布";
    front.quantityPerSet = 1;
    front.isPairMirrored = true; // 1 pair = L + R (2 pieces per set)
    front.boundary = {
        {doc.allocId(), {0, 0}, false, false, 10.0, CornerType::Miter},
        {doc.allocId(), {240, 0}, false, false, 10.0, CornerType::Miter},
        {doc.allocId(), {240, 420}, false, false, 10.0, CornerType::Miter},
        {doc.allocId(), {180, 480}, true, false, 10.0, CornerType::Miter},
        {doc.allocId(), {110, 560}, false, false, 10.0, CornerType::Miter},
        {doc.allocId(), {0, 540}, false, false, 10.0, CornerType::Miter},
    };
    front.seamVisible = true;
    rebuildSeamOutline(front);
    front.grainline = {{100, 120}, {100, 460}, GrainConstraint::Lock0, true};
    addNotch(front, 1, 0.5, NotchType::VNotch, 4.0, 3.0, doc.nextId);
    addDrillHole(front, {120, 260}, 2.0, "BTN", doc.nextId);
    addInternalLine(front, {{40, 300}, {180, 300}}, false, InternalKind::InternalLine, "Pocket", doc.nextId);
    addTextAnnotation(front, {120, 180}, "CUT 1 PAIR", 10.0, 0.0, doc.nextId);
    doc.pieces.push_back(front);

    Piece back = makeRectanglePiece(doc.nextId, "后片", 280, 560, "主布", 10.0);
    back.code = "BCK";
    back.quantityPerSet = 1;
    back.isPairMirrored = false;
    back.grainline.constraint = GrainConstraint::Allow0And180;
    addNotch(back, 2, 0.5, NotchType::Slit, 4.0, 2.0, doc.nextId);
    doc.pieces.push_back(back);

    Piece sleeve = makeRectanglePiece(doc.nextId, "衣袖", 260, 440, "主布", 10.0);
    sleeve.code = "SLV";
    sleeve.quantityPerSet = 1;
    sleeve.isPairMirrored = true;
    sleeve.grainline.constraint = GrainConstraint::Allow90;
    doc.pieces.push_back(sleeve);

    // Fabric 2: 里布
    Piece lining = makeRectanglePiece(doc.nextId, "里布身片", 250, 480, "里布", 10.0);
    lining.code = "LIN";
    lining.quantityPerSet = 2;
    lining.isPairMirrored = false;
    lining.grainline.constraint = GrainConstraint::Allow0And180;
    doc.pieces.push_back(lining);

    // Fabric 3: 粘合衬
    Piece interlining = makeRectanglePiece(doc.nextId, "领衬", 380, 80, "粘合衬", 5.0);
    interlining.code = "INT";
    interlining.quantityPerSet = 2;
    interlining.isPairMirrored = false;
    interlining.grainline.constraint = GrainConstraint::Allow90;
    doc.pieces.push_back(interlining);

    return doc;
}

static void testListFabrics() {
    auto doc = makeMultiFabricTestDoc();
    auto fabrics = NestingEngine::listFabricTypes(doc);
    CHECK(fabrics.size() == 3, "Expected 3 fabric types");
    CHECK(fabrics[0] == "主布", "Expected fabric[0] == 主布");
    CHECK(fabrics[1] == "里布", "Expected fabric[1] == 里布");
    CHECK(fabrics[2] == "粘合衬", "Expected fabric[2] == 粘合衬");
    std::cout << "[PASS] testListFabrics\n";
    ++g_passed;
}

static void testFixedSetsMultiFabric() {
    auto doc = makeMultiFabricTestDoc();
    auto fabrics = NestingEngine::listFabricTypes(doc);
    const std::vector<int> setCounts = {1, 3, 5, 10};

    for (int sets : setCounts) {
        std::vector<FabricNestConfig> cfgs;
        for (const auto& f : fabrics) {
            FabricNestConfig cfg;
            cfg.fabricType = f;
            cfg.fabricWidthMm = (f == "粘合衬") ? 900.0 : 1500.0;
            cfg.marginMm = 10.0;
            cfg.pieceGapMm = 5.0;
            cfg.requestedSets = sets;
            cfg.mode = NestingMode::FixedSets;
            cfgs.push_back(cfg);
        }

        int cbCount = 0;
        auto results = NestingEngine::nestAllFabrics(doc, cfgs, nullptr, [&](int pct, const std::string&) {
            CHECK_KEEP(pct >= 0 && pct <= 100, "Progress percent out of range");
            ++cbCount;
        });

        CHECK(results.size() == fabrics.size(), "Result count mismatch");
        CHECK(cbCount > 0, "Expected progress callbacks");

        for (const auto& r : results) {
            CHECK(r.success, "Nesting failed for " + r.fabricType + " sets=" + std::to_string(sets) + ": " + r.message);
            CHECK(!r.cancelled, "Should not be cancelled");
            CHECK(r.placedSets == sets, "placedSets mismatch");
            int overlaps = NestingEngine::countOverlaps(r);
            CHECK(overlaps == 0, "Expected 0 overlaps for " + r.fabricType + " sets=" + std::to_string(sets) + ", got " + std::to_string(overlaps));
            CHECK(NestingEngine::allWithinWidth(r, 0.5), "Piece outside fabric width for " + r.fabricType);
            CHECK(r.usedLengthMm > 0.0, "usedLengthMm must be positive");
            CHECK(r.utilizationPercent > 10.0 && r.utilizationPercent <= 100.0,
                  "Unexpected utilizationPercent=" + std::to_string(r.utilizationPercent));

            // Expected piece count per set: 主布=2+1+2=5, 里布=2, 粘合衬=2
            int perSet = (r.fabricType == "主布") ? 5 : 2;
            CHECK(static_cast<int>(r.placements.size()) == sets * perSet,
                  "Piece count mismatch for " + r.fabricType);
        }
        std::cout << "[PASS] testFixedSets (" << sets << " sets) - main util="
                  << results[0].utilizationPercent << "% len=" << results[0].usedLengthMm << "mm\n";
    }
    ++g_passed;
}

static void testFitWithinLength() {
    auto doc = makeMultiFabricTestDoc();
    FabricNestConfig cfg;
    cfg.fabricType = "里布";
    cfg.fabricWidthMm = 1500.0;
    cfg.maxLengthMm = 1600.0;
    cfg.marginMm = 10.0;
    cfg.pieceGapMm = 5.0;
    cfg.mode = NestingMode::FitWithinLength;

    auto res = NestingEngine::nestFabric(doc, cfg);
    CHECK(res.success, "FitWithinLength should succeed: " + res.message);
    CHECK(res.placedSets >= 1, "Should fit at least 1 complete set");
    CHECK(res.usedLengthMm <= cfg.maxLengthMm + 0.05, "usedLengthMm exceeded maxLengthMm");
    CHECK(res.remainingLengthMm >= -0.05, "remainingLengthMm must be non-negative");
    CHECK(NestingEngine::countOverlaps(res) == 0, "Expected 0 overlaps in FitWithinLength");
    CHECK(NestingEngine::allWithinWidth(res, 0.5), "Expected all within width");
    // Must be COMPLETE sets (里布 has 2 pieces per set)
    CHECK(static_cast<int>(res.placements.size()) == res.placedSets * 2,
          "Must place complete integer sets only");

    // Verify K+1 sets does NOT fit within maxLengthMm
    FabricNestConfig checkNext = cfg;
    checkNext.mode = NestingMode::FixedSets;
    checkNext.requestedSets = res.placedSets + 1;
    auto resNext = NestingEngine::nestFabric(doc, checkNext);
    CHECK(resNext.success, "FixedSets K+1 should succeed");
    CHECK(resNext.usedLengthMm > cfg.maxLengthMm - 1e-4,
          "K+1 sets (" + std::to_string(resNext.usedLengthMm) + "mm) must NOT fit within maxLengthMm (" + std::to_string(cfg.maxLengthMm) + "mm)");

    // Test tiny maxLengthMm where even 1 set cannot fit
    FabricNestConfig tiny = cfg;
    tiny.maxLengthMm = 120.0;
    auto resTiny = NestingEngine::nestFabric(doc, tiny);
    CHECK(!resTiny.success, "Should fail when maxLengthMm cannot fit 1 set");
    CHECK(resTiny.placedSets == 0, "placedSets should be 0 when nothing fits");

    std::cout << "[PASS] testFitWithinLength (K=" << res.placedSets
              << ", len=" << res.usedLengthMm << "mm <= " << cfg.maxLengthMm
              << "mm, K+1 len=" << resNext.usedLengthMm << "mm)\n";
    ++g_passed;
}

static const Piece* findPieceById(const PatternDocument& doc, EntityId id) {
    for (const auto& p : doc.pieces) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

static void testMirroredPairsAndGrainConstraints() {
    auto doc = makeMultiFabricTestDoc();
    FabricNestConfig cfg;
    cfg.fabricType = "主布";
    cfg.fabricWidthMm = 1500.0;
    cfg.marginMm = 10.0;
    cfg.pieceGapMm = 5.0;
    cfg.requestedSets = 4;
    cfg.mode = NestingMode::FixedSets;

    auto res = NestingEngine::nestFabric(doc, cfg);
    CHECK(res.success, "Nesting failed: " + res.message);

    int frontNormal = 0, frontMirrored = 0;
    int sleeveNormal = 0, sleeveMirrored = 0;
    for (const auto& pp : res.placements) {
        const Piece* src = findPieceById(doc, pp.sourcePieceId);
        CHECK(src != nullptr, "Missing source piece");

        // Verify grainline angle constraint strictly honored
        if (src->grainline.constraint == GrainConstraint::Lock0) {
            CHECK(angleInList(pp.angleDeg, {0.0}),
                  "Lock0 violated for " + pp.pieceName + ": angle=" + std::to_string(pp.angleDeg));
        } else if (src->grainline.constraint == GrainConstraint::Allow0And180) {
            CHECK(angleInList(pp.angleDeg, {0.0, 180.0}),
                  "Allow0And180 violated for " + pp.pieceName + ": angle=" + std::to_string(pp.angleDeg));
        } else {
            CHECK(angleInList(pp.angleDeg, {0.0, 90.0, 180.0, 270.0}),
                  "Allow90 violated for " + pp.pieceName + ": angle=" + std::to_string(pp.angleDeg));
        }

        // Verify polygon winding is CCW (positive signed area)
        CHECK(polygonSignedArea(pp.worldCutPolygon) > 0.0,
              "worldCutPolygon must have CCW positive signed area");

        // Verify transform agrees with placed mirror state
        CHECK(pp.transform.mirrorX == (src->transform.mirrorX ^ pp.mirrored),
              "Transform mirrorX mismatch");

        if (pp.pieceName == "前片") {
            if (pp.mirrored) ++frontMirrored;
            else ++frontNormal;
        } else if (pp.pieceName == "衣袖") {
            if (pp.mirrored) ++sleeveMirrored;
            else ++sleeveNormal;
        }
    }

    CHECK(frontNormal == 4 && frontMirrored == 4, "Expected 4 L + 4 R front pieces");
    CHECK(sleeveNormal == 4 && sleeveMirrored == 4, "Expected 4 L + 4 R sleeve pieces");

    std::cout << "[PASS] testMirroredPairsAndGrainConstraints\n";
    ++g_passed;
}

static void testCancelFlagResponsiveness() {
    auto doc = makeMultiFabricTestDoc();
    FabricNestConfig cfg;
    cfg.fabricType = "主布";
    cfg.fabricWidthMm = 1500.0;
    cfg.marginMm = 10.0;
    cfg.pieceGapMm = 5.0;
    cfg.requestedSets = 20;
    cfg.mode = NestingMode::FixedSets;

    // 1. Pre-cancelled
    std::atomic<bool> preCancel{true};
    auto r1 = NestingEngine::nestFabric(doc, cfg, &preCancel);
    CHECK(r1.cancelled && !r1.success, "Pre-cancelled flag must stop immediately");

    // 2. Cancelled mid-run from progress callback
    std::atomic<bool> midCancel{false};
    int calls = 0;
    auto r2 = NestingEngine::nestFabric(doc, cfg, &midCancel, [&](int, const std::string&) {
        if (++calls >= 3) midCancel.store(true);
    });
    CHECK(r2.cancelled && !r2.success, "Mid-run cancel flag must abort nesting");

    std::cout << "[PASS] testCancelFlagResponsiveness (stopped after " << calls << " progress ticks)\n";
    ++g_passed;
}

static void testBatchExport() {
    auto doc = makeMultiFabricTestDoc();
    auto fabrics = NestingEngine::listFabricTypes(doc);
    std::vector<FabricNestConfig> cfgs;
    for (const auto& f : fabrics) {
        FabricNestConfig cfg;
        cfg.fabricType = f;
        cfg.fabricWidthMm = 1500.0;
        cfg.marginMm = 10.0;
        cfg.pieceGapMm = 5.0;
        cfg.requestedSets = 2;
        cfg.mode = NestingMode::FixedSets;
        cfgs.push_back(cfg);
    }

    auto results = NestingEngine::nestAllFabrics(doc, cfgs);
    CHECK(results.size() == 3, "Expected 3 fabric results");

    // Verify sheet projection contains cut (14), sew (1), notches (4), drills (11), internals (8), grainlines (7), and labels
    auto sheet0 = NestingExporter::buildSheet(doc, results[0]);
    bool hasLayer1 = false, hasLayer4 = false, hasLayer7 = false, hasLayer8 = false, hasLayer11 = false, hasLayer14 = false;
    for (const auto& pl : sheet0.polylines) {
        if (pl.layer == "1" && pl.penNumber == 2) hasLayer1 = true;
        else if (pl.layer == "4" && pl.penNumber == 2) hasLayer4 = true;
        else if (pl.layer == "7" && pl.penNumber == 3) hasLayer7 = true;
        else if (pl.layer == "8" && pl.penNumber == 2) hasLayer8 = true;
        else if (pl.layer == "11" && pl.penNumber == 2) hasLayer11 = true;
        else if (pl.layer == "14" && pl.penNumber == 1) hasLayer14 = true;
    }
    CHECK(hasLayer1 && hasLayer4 && hasLayer7 && hasLayer8 && hasLayer11 && hasLayer14,
          "ExportSheet missing one or more expected layers/pens (1/p2,4/p2,7/p3,8/p2,11/p2,14/p1)");
    CHECK(!sheet0.texts.empty(), "ExportSheet must include piece labels/annotations");

    // Export to temp dir
    fs::path outDir = fs::temp_directory_path() / "pds_test_nesting_export";
    std::error_code ec;
    fs::remove_all(outDir, ec);

    BatchExportOptions opts;
    opts.outputDir = toUtf8(outDir);
    opts.stylePrefix = "TestStyle";
    opts.exportPlt = true;
    opts.exportDxf = true;
    opts.dxfFormat = pds::io::DxfExportFormat::GenericAutoCad;
    opts.exportSummaryReport = true;

    auto exp = NestingExporter::exportByFabric(doc, results, opts);
    CHECK(exp.ok, "exportByFabric failed: " + exp.error);
    // 3 fabrics * (1 plt + 1 dxf) + 2 summary reports (.txt + .csv) = 8 files
    CHECK(exp.generatedFiles.size() == 8,
          "Expected 8 generated files, got " + std::to_string(exp.generatedFiles.size()));

    int pltCount = 0, dxfCount = 0, txtCount = 0, csvCount = 0;
    for (const auto& fStr : exp.generatedFiles) {
        fs::path fp = utf8Path(fStr);
        CHECK(fs::exists(fp), "Generated file missing: " + fStr);
        std::string content = readAllText(fp);
        CHECK(!content.empty(), "Generated file empty: " + fStr);

        std::string ext = toUtf8(fp.extension());
        if (ext == ".plt") {
            ++pltCount;
            CHECK(content.find("IN;") != std::string::npos, "PLT missing IN; header");
            CHECK(content.find("SP1;") != std::string::npos, "PLT missing SP1; cut pen");
            CHECK(content.find("PU") != std::string::npos && content.find("PD") != std::string::npos,
                  "PLT missing PU/PD commands");
        } else if (ext == ".dxf") {
            ++dxfCount;
            CHECK(content.find("SECTION") != std::string::npos, "DXF missing SECTION");
            CHECK(content.find("ENTITIES") != std::string::npos, "DXF missing ENTITIES");
            CHECK(content.find("EOF") != std::string::npos, "DXF missing EOF");
        } else if (ext == ".txt") {
            ++txtCount;
            CHECK(content.find("主布") != std::string::npos && content.find("里布") != std::string::npos,
                  "Summary txt missing fabric names");
        } else if (ext == ".csv") {
            ++csvCount;
            CHECK(content.find("主布") != std::string::npos && content.find("粘合衬") != std::string::npos,
                  "Summary csv missing fabric names");
        }
    }
    CHECK(pltCount == 3 && dxfCount == 3 && txtCount == 1 && csvCount == 1,
          "Unexpected file type counts");

    fs::remove_all(outDir, ec);
    std::cout << "[PASS] testBatchExport (3 PLT, 3 DXF, 1 TXT, 1 CSV verified)\n";
    ++g_passed;
}

static void testRealClassicShirtSample() {
    auto doc = pds::io::SamplePatterns::loadSample(1);
    CHECK(!doc.pieces.empty(), "Classic Shirt sample must have pieces");
    auto fabrics = NestingEngine::listFabricTypes(doc);
    CHECK(fabrics.size() >= 2, "Classic Shirt sample should have multiple fabrics");

    std::vector<FabricNestConfig> cfgs;
    for (const auto& f : fabrics) {
        FabricNestConfig cfg;
        cfg.fabricType = f;
        cfg.fabricWidthMm = (f == "粘合衬") ? 900.0 : 1500.0;
        cfg.marginMm = 10.0;
        cfg.pieceGapMm = 5.0;
        cfg.requestedSets = 3;
        cfg.mode = NestingMode::FixedSets;
        cfgs.push_back(cfg);
    }

    auto results = NestingEngine::nestAllFabrics(doc, cfgs);
    for (const auto& r : results) {
        CHECK(r.success, "Classic Shirt nesting failed for " + r.fabricType + ": " + r.message);
        CHECK(NestingEngine::countOverlaps(r) == 0,
              "Classic Shirt overlap detected for " + r.fabricType);
        CHECK(NestingEngine::allWithinWidth(r, 0.5),
              "Classic Shirt out of width for " + r.fabricType);
        CHECK(r.utilizationPercent > 15.0 && r.utilizationPercent <= 100.0,
              "Classic Shirt unexpected util=" + std::to_string(r.utilizationPercent));
        std::cout << "  [shirt] " << r.fabricType << ": sets=" << r.placedSets
                  << " pcs=" << r.placements.size()
                  << " len=" << r.usedLengthMm << "mm"
                  << " util=" << r.utilizationPercent << "%\n";
    }
    std::cout << "[PASS] testRealClassicShirtSample\n";
    ++g_passed;
}

int main() {
    testListFabrics();
    testFixedSetsMultiFabric();
    testFitWithinLength();
    testMirroredPairsAndGrainConstraints();
    testCancelFlagResponsiveness();
    testBatchExport();
    testRealClassicShirtSample();

    std::cout << "\nSummary: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
