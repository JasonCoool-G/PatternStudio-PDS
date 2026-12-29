#include "pds_history/autosave_guard.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_history/project_serializer.hpp"
#include "pds_geo/geo_constraints.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_workspace.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <string>

using namespace pds::geo;
using namespace pds::history;

namespace {

int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << std::endl;
        ++g_failed;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

Piece* findP(PatternDocument& d, EntityId id) {
    for (auto& p : d.pieces) if (p.id == id) return &p;
    return nullptr;
}
const Piece* findP(const PatternDocument& d, EntityId id) {
    for (const auto& p : d.pieces) if (p.id == id) return &p;
    return nullptr;
}
int findPIdx(const PatternDocument& d, EntityId id) {
    for (size_t i = 0; i < d.pieces.size(); ++i) if (d.pieces[i].id == id) return static_cast<int>(i);
    return -1;
}

PatternDocument makeSampleDoc() {
    PatternDocument doc;
    doc.styleName = "历史测试款式";
    doc.designer = "测试设计师";
    Piece p1 = makeRectanglePiece(doc.nextId, "前片", 300.0, 450.0, "主布", 10.0);
    p1.code = "F-01";
    p1.transform.translation = {100.0, 100.0};
    rebuildSeamOutline(p1);
    doc.pieces.push_back(std::move(p1));

    Piece p2 = makeRectanglePiece(doc.nextId, "后片", 280.0, 450.0, "里布", 12.0);
    p2.code = "B-01";
    p2.isPairMirrored = true;
    p2.quantityPerSet = 2;
    p2.transform.translation = {500.0, 100.0};
    rebuildSeamOutline(p2);
    doc.pieces.push_back(std::move(p2));
    ensureValidIds(doc);
    return doc;
}

void testBasicUndoRedoAndJump() {
    HistoryManager hm;
    PatternDocument doc = makeSampleDoc();
    const EntityId p1Id = doc.pieces[0].id;
    const double origX0 = doc.pieces[0].boundary[0].pos.x;
    hm.reset(doc, "初始化");

    CHECK(!hm.canUndo());
    CHECK(!hm.canRedo());
    CHECK(hm.cursor() == 0);

    // Step 1: move vertex 0 by +25mm
    bool ok = hm.executeMutation("move_pt", "移动角点+25", {p1Id}, [&](PatternDocument& d) {
        Piece* p = findP(d, p1Id);
        if (!p) return false;
        p->boundary[0].pos.x += 25.0;
        rebuildSeamOutline(*p);
        return true;
    });
    CHECK(ok);
    CHECK(hm.cursor() == 1);
    CHECK(hm.canUndo());
    CHECK(hm.isDirty());
    CHECK(std::fabs(findP(hm.document(), p1Id)->boundary[0].pos.x - (origX0 + 25.0)) < 1e-6);

    // Step 2: full mutation adds a piece
    ok = hm.executeFullMutation("add_piece", "新增裁片", [&](PatternDocument& d) {
        d.pieces.push_back(makeRectanglePiece(d.nextId, "袋布", 120.0, 140.0, "里布", 10.0));
        return true;
    });
    CHECK(ok);
    CHECK(hm.cursor() == 2);
    CHECK(hm.document().pieces.size() == 3);

    // Jump to 0
    CHECK(hm.jumpTo(0));
    CHECK(hm.cursor() == 0);
    CHECK(hm.document().pieces.size() == 2);
    CHECK(std::fabs(findP(hm.document(), p1Id)->boundary[0].pos.x - origX0) < 1e-6);

    // Jump to 2
    CHECK(hm.jumpTo(2));
    CHECK(hm.cursor() == 2);
    CHECK(hm.document().pieces.size() == 3);
    CHECK(std::fabs(findP(hm.document(), p1Id)->boundary[0].pos.x - (origX0 + 25.0)) < 1e-6);

    // Invalid jumpTo rejected
    CHECK(!hm.jumpTo(99));
}

void testStress1000Steps() {
    HistoryManager hm;
    PatternDocument doc = makeSampleDoc();
    const EntityId p1Id = doc.pieces[0].id;
    const double baseX = doc.pieces[0].boundary[0].pos.x;
    hm.reset(doc);

    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; ++i) {
        bool ok = hm.executeMutation("stress_move", "微调第" + std::to_string(i + 1) + "步", {p1Id},
            [&](PatternDocument& d) {
                Piece* p = findP(d, p1Id);
                p->boundary[0].pos.x += 0.5;
                return true;
            });
        CHECK(ok);
    }
    auto t1 = std::chrono::steady_clock::now();
    const double execMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "[INFO] 1000-step executeMutation time: " << execMs << " ms" << std::endl;

    CHECK(hm.entries().size() == 1000);
    CHECK(hm.cursor() == 1000);
    CHECK(std::fabs(findP(hm.document(), p1Id)->boundary[0].pos.x - (baseX + 500.0)) < 1e-5);

    // Undo all 1000
    for (int i = 0; i < 1000; ++i) {
        CHECK(hm.undo());
    }
    CHECK(hm.cursor() == 0);
    CHECK(!hm.canUndo());
    CHECK(std::fabs(findP(hm.document(), p1Id)->boundary[0].pos.x - baseX) < 1e-5);

    // Redo 500
    CHECK(hm.jumpTo(500));
    CHECK(hm.cursor() == 500);
    CHECK(std::fabs(findP(hm.document(), p1Id)->boundary[0].pos.x - (baseX + 250.0)) < 1e-5);

    // Redo remaining 500
    CHECK(hm.jumpTo(1000));
    CHECK(hm.cursor() == 1000);
    CHECK(std::fabs(findP(hm.document(), p1Id)->boundary[0].pos.x - (baseX + 500.0)) < 1e-5);
}

void testBranchArchiving() {
    HistoryManager hm;
    PatternDocument doc = makeSampleDoc();
    const EntityId p1Id = doc.pieces[0].id;
    hm.reset(doc);

    for (int i = 0; i < 4; ++i) {
        hm.executeMutation("move", "步骤" + std::to_string(i + 1), {p1Id}, [&](PatternDocument& d) {
            findP(d, p1Id)->transform.translation.x += 10.0;
            return true;
        });
    }
    CHECK(hm.entries().size() == 4);
    CHECK(hm.archivedBranches().empty());

    // Undo 2 steps and make a new edit -> old steps 3 & 4 must be archived!
    CHECK(hm.undo());
    CHECK(hm.undo());
    CHECK(hm.cursor() == 2);

    bool ok = hm.executeMutation("branch_edit", "分支新修改", {p1Id}, [&](PatternDocument& d) {
        findP(d, p1Id)->transform.translation.y += 50.0;
        return true;
    });
    CHECK(ok);
    CHECK(hm.entries().size() == 3);
    CHECK(hm.cursor() == 3);
    CHECK(hm.archivedBranches().size() == 1);
    CHECK(hm.archivedBranches()[0].forkedFromCursor == 2);
    CHECK(hm.archivedBranches()[0].entries.size() == 2);
}

void testDragCoalescing() {
    HistoryManager hm;
    PatternDocument doc = makeSampleDoc();
    const EntityId p1Id = doc.pieces[0].id;
    const double origTx = doc.pieces[0].transform.translation.x;
    hm.reset(doc);

    // Committed coalesce
    hm.beginCoalesce("drag_1", "move_piece", "拖拽裁片", {p1Id});
    for (int i = 0; i < 50; ++i) {
        hm.updateCoalesced([&](PatternDocument& d) {
            findP(d, p1Id)->transform.translation.x += 1.0;
        });
    }
    hm.endCoalesce(true);

    CHECK(hm.entries().size() == 1);
    CHECK(hm.cursor() == 1);
    CHECK(std::fabs(findP(hm.document(), p1Id)->transform.translation.x - (origTx + 50.0)) < 1e-6);

    // Undo rolls back all 50 updates in ONE step
    CHECK(hm.undo());
    CHECK(std::fabs(findP(hm.document(), p1Id)->transform.translation.x - origTx) < 1e-6);

    // Cancelled coalesce leaves zero extra entries and restores original
    hm.beginCoalesce("drag_cancel", "move_piece", "取消拖拽", {p1Id});
    for (int i = 0; i < 20; ++i) {
        hm.updateCoalesced([&](PatternDocument& d) {
            findP(d, p1Id)->transform.translation.x += 5.0;
        });
    }
    hm.endCoalesce(false);
    CHECK(hm.entries().size() == 1);
    CHECK(hm.cursor() == 0);
    CHECK(std::fabs(findP(hm.document(), p1Id)->transform.translation.x - origTx) < 1e-6);
}

void testOriginalDiff() {
    HistoryManager hm;
    PatternDocument doc = makeSampleDoc();
    const EntityId p1Id = doc.pieces[0].id;
    const EntityId p2Id = doc.pieces[1].id;
    hm.reset(doc);

    CHECK(hm.maxOriginalDeviationMm() < 1e-6);

    // Translate p1 by +15mm in X
    hm.executeMutation("move", "平移15mm", {p1Id}, [&](PatternDocument& d) {
        findP(d, p1Id)->transform.translation.x += 15.0;
        return true;
    });
    // Delete p2 and add p3
    hm.executeFullMutation("replace", "替换裁片", [&](PatternDocument& d) {
        d.pieces.erase(d.pieces.begin() + findPIdx(d, p2Id));
        d.pieces.push_back(makeRectanglePiece(d.nextId, "新片", 100.0, 100.0, "粘合衬", 5.0));
        return true;
    });

    auto diffs = hm.computeOriginalDiff();
    CHECK(diffs.size() == 3);
    bool sawModified = false, sawDeleted = false, sawNew = false;
    for (const auto& d : diffs) {
        if (d.pieceId == p1Id) {
            sawModified = true;
            CHECK(!d.isNew && !d.isDeleted);
            CHECK(std::fabs(d.maxDisplacementMm - 15.0) < 0.05);
        } else if (d.pieceId == p2Id) {
            sawDeleted = d.isDeleted;
        } else {
            sawNew = d.isNew;
        }
    }
    CHECK(sawModified && sawDeleted && sawNew);
    CHECK(std::fabs(hm.maxOriginalDeviationMm() - 15.0) < 0.05);
}

void testPdsxRoundTripAndCorruptRejection() {
    QTemporaryDir tmpDir;
    CHECK(tmpDir.isValid());
    const std::string pdsxPath = tmpDir.filePath("测试项目_样板.pdsx").toStdString();

    HistoryManager hm;
    PatternDocument doc = makeSampleDoc();
    const EntityId p1Id = doc.pieces[0].id;
    hm.reset(doc);

    hm.executeMutation("m1", "改版1", {p1Id}, [&](PatternDocument& d) {
        findP(d, p1Id)->boundary[1].pos.x += 30.0;
        rebuildSeamOutline(*findP(d, p1Id));
        return true;
    });
    hm.executeMutation("m2", "改版2", {p1Id}, [&](PatternDocument& d) {
        findP(d, p1Id)->transform.translation.y += 40.0;
        return true;
    });
    hm.undo();
    hm.executeMutation("m3", "分支改版", {p1Id}, [&](PatternDocument& d) {
        findP(d, p1Id)->transform.translation.x += 20.0;
        return true;
    });

    const std::string nestingCfg = R"({"fabricWidthMm":1500,"pieceGapMm":3.0})";
    std::string err;
    CHECK(ProjectSerializer::savePdsx(pdsxPath, hm, nestingCfg, &err));
    CHECK(QFile::exists(QString::fromStdString(pdsxPath)));
    CHECK(!QFile::exists(QString::fromStdString(pdsxPath + ".tmp")));

    // Check magic header
    QFile rf(QString::fromStdString(pdsxPath));
    CHECK(rf.open(QIODevice::ReadOnly));
    QByteArray rawBytes = rf.readAll();
    rf.close();
    CHECK(rawBytes.size() > 20);
    CHECK(std::memcmp(rawBytes.constData(), "PDSX0001", 8) == 0);

    // Load back
    HistoryManager loaded;
    ProjectLoadResult lr = ProjectSerializer::loadPdsx(pdsxPath, loaded);
    CHECK(lr.ok);
    CHECK(lr.nestingConfigJson == nestingCfg);
    CHECK(loaded.entries().size() == hm.entries().size());
    CHECK(loaded.cursor() == hm.cursor());
    CHECK(loaded.archivedBranches().size() == 1);
    CHECK(loaded.document().pieces.size() == 2);
    CHECK(std::fabs(findP(loaded.document(), p1Id)->transform.translation.x - 120.0) < 1e-6);

    // Ensure undo still works cleanly after reload
    CHECK(loaded.undo());
    CHECK(std::fabs(findP(loaded.document(), p1Id)->transform.translation.x - 100.0) < 1e-6);

    // Corrupt tests (must all fail cleanly without touching existing loaded state)
    auto writeAndVerifyRejected = [&](const std::string& name, const QByteArray& content) {
        const std::string path = tmpDir.filePath(QString::fromStdString(name)).toStdString();
        QFile f(QString::fromStdString(path));
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(content);
        f.close();
        ProjectLoadResult bad = ProjectSerializer::loadPdsx(path, loaded);
        CHECK(!bad.ok);
        CHECK(!bad.error.empty());
    };

    writeAndVerifyRejected("empty.pdsx", QByteArray());
    writeAndVerifyRejected("short.pdsx", QByteArray("PDSX0001"));
    {
        QByteArray badMagic = rawBytes;
        badMagic[0] = 'X';
        writeAndVerifyRejected("bad_magic.pdsx", badMagic);
    }
    {
        QByteArray badCrc = rawBytes;
        badCrc[8] ^= 0x55;
        writeAndVerifyRejected("bad_crc.pdsx", badCrc);
    }
    {
        QByteArray badLen = rawBytes;
        badLen[12] = '\xFF';
        badLen[13] = '\xFF';
        badLen[14] = '\xFF';
        badLen[15] = '\x7F';
        writeAndVerifyRejected("bad_len.pdsx", badLen);
    }
    {
        QByteArray truncated = rawBytes.left(rawBytes.size() / 2);
        writeAndVerifyRejected("truncated.pdsx", truncated);
    }
    {
        QByteArray badPayload = rawBytes;
        badPayload[badPayload.size() - 1] ^= 0xFF;
        writeAndVerifyRejected("bad_payload.pdsx", badPayload);
    }

    // Non-existent file
    HistoryManager untouched;
    CHECK(!ProjectSerializer::loadPdsx(tmpDir.filePath("nope.pdsx").toStdString(), untouched).ok);

    // Ensure previous valid state was preserved through all failed loads
    CHECK(loaded.entries().size() == 2);
    CHECK(loaded.cursor() == 1);
}

void testFabricColorsAndInternalSeamPersistence() {
    QTemporaryDir tmpDir;
    CHECK(tmpDir.isValid());
    const std::string pdsxPath = tmpDir.filePath("r6_fabric_and_internal_seam.pdsx").toStdString();

    PatternDocument doc = makeSampleDoc();
    doc.fabricColors["主布"] = "#1E88E5";
    doc.fabricColors["里布"] = "#E53935";
    doc.fabricColors["粘合衬"] = "#8E24AA";

    const EntityId p1Id = doc.pieces[0].id;
    InternalShape pocket;
    pocket.id = doc.nextId++;
    pocket.name = "胸袋贴位";
    pocket.kind = InternalKind::Cutout;
    pocket.closed = true;
    for (const Vec2& pt : {Vec2{80, 120}, Vec2{180, 120}, Vec2{180, 240}, Vec2{80, 240}}) {
        ContourPoint cp;
        cp.id = doc.nextId++;
        cp.pos = pt;
        cp.seamAllowance = 0.0;
        pocket.points.push_back(cp);
    }
    pocket.seamAllowance = 8.0;
    pocket.seamVisible = true;
    pocket.isCutLinePrimary = false;
    rebuildInternalSeamOutline(pocket);
    CHECK(pocket.cachedSeamOutline.size() >= 4);
    findP(doc, p1Id)->internals.push_back(std::move(pocket));

    HistoryManager hm;
    hm.reset(doc);

    // Toggle isCutLinePrimary via compact delta mutation and test undo/redo
    CHECK(hm.executeMutation("toggle_int_f5", "切换内部图形内外缝边", {p1Id}, [&](PatternDocument& d) {
        Piece* p = findP(d, p1Id);
        if (!p || p->internals.empty()) return false;
        p->internals[0].isCutLinePrimary = true;
        rebuildInternalSeamOutline(p->internals[0]);
        return true;
    }));
    CHECK(findP(hm.document(), p1Id)->internals[0].isCutLinePrimary);
    CHECK(hm.undo());
    CHECK(!findP(hm.document(), p1Id)->internals[0].isCutLinePrimary);
    CHECK(hm.redo());
    CHECK(findP(hm.document(), p1Id)->internals[0].isCutLinePrimary);
    CHECK(findP(hm.document(), p1Id)->internals[0].cachedSeamOutline.size() >= 4);

    // Save .pdsx and reopen
    std::string err;
    CHECK(ProjectSerializer::savePdsx(pdsxPath, hm, "", &err));
    HistoryManager loaded;
    ProjectLoadResult lr = ProjectSerializer::loadPdsx(pdsxPath, loaded);
    CHECK(lr.ok);

    // Verify fabricColors persisted
    const auto& fc = loaded.document().fabricColors;
    CHECK(fc.size() == 3);
    CHECK(fc.count("主布") == 1 && fc.at("主布") == "#1E88E5");
    CHECK(fc.count("里布") == 1 && fc.at("里布") == "#E53935");
    CHECK(fc.count("粘合衬") == 1 && fc.at("粘合衬") == "#8E24AA");

    // Verify InternalShape seam fields & rebuilt cachedSeamOutline persisted
    const Piece* lp = findP(loaded.document(), p1Id);
    CHECK(lp != nullptr && lp->internals.size() == 1);
    const InternalShape& ls = lp->internals[0];
    CHECK(ls.closed);
    CHECK(std::fabs(ls.seamAllowance - 8.0) < 1e-6);
    CHECK(ls.seamVisible);
    CHECK(ls.isCutLinePrimary);
    CHECK(ls.cachedSeamOutline.size() >= 4);

    // Also verify undo restores isCutLinePrimary=false AND rebuilds outward seam outline
    CHECK(loaded.undo());
    const InternalShape& us = findP(loaded.document(), p1Id)->internals[0];
    CHECK(!us.isCutLinePrimary);
    CHECK(us.seamVisible);
    CHECK(std::fabs(us.seamAllowance - 8.0) < 1e-6);
    CHECK(us.cachedSeamOutline.size() >= 4);
    CHECK(polygonArea(us.cachedSeamOutline) > polygonArea({{80, 120}, {180, 120}, {180, 240}, {80, 240}}));
}

void testAutosaveRecovery() {
    QTemporaryDir tmpDir;
    CHECK(tmpDir.isValid());
    const std::string recPath = tmpDir.filePath("recovery.pdsx").toStdString();

    AutosaveGuard guard(recPath);
    CHECK(!guard.hasRecoveryFile());

    HistoryManager hm;
    PatternDocument doc = makeSampleDoc();
    const EntityId p1Id = doc.pieces[0].id;
    hm.reset(doc);

    // Notify 10 steps to trigger automatic snapshot
    for (int i = 0; i < 10; ++i) {
        hm.executeMutation("step", "操作" + std::to_string(i + 1), {p1Id}, [&](PatternDocument& d) {
            findP(d, p1Id)->transform.translation.x += 2.0;
            return true;
        });
        guard.notifyStep(hm);
    }
    CHECK(guard.hasRecoveryFile());

    HistoryManager recovered;
    ProjectLoadResult res = guard.recover(recovered);
    CHECK(res.ok);
    CHECK(recovered.entries().size() == 10);
    CHECK(std::fabs(findP(recovered.document(), p1Id)->transform.translation.x - 120.0) < 1e-6);

    guard.clearRecovery();
    CHECK(!guard.hasRecoveryFile());
}

void testPdsCompatRoundTripAndProprietaryDetection() {
    QTemporaryDir tmpDir;
    CHECK(tmpDir.isValid());

    PatternDocument doc = makeSampleDoc();
    EntityId p1Id = doc.pieces[0].id;
    doc.fabricColors["主布"] = "#4DA6FF";

    HistoryManager hm;
    hm.reset(doc, "初始");
    CHECK(hm.executeMutation("move", "平移裁片", {p1Id}, [&](PatternDocument& d) {
        findP(d, p1Id)->transform.translation.x += 25.0;
        return true;
    }));

    // 1. Save as .pds container and load via loadProjectAuto
    const std::string pdsPath = tmpDir.filePath("sample.pds").toStdString();
    std::string err;
    CHECK(ProjectSerializer::saveProject(pdsPath, hm, "{\"mode\":\"pds\"}", &err));

    HistoryManager loadedPds;
    ProjectLoadResult r1 = ProjectSerializer::loadProjectAuto(pdsPath, loadedPds);
    CHECK(r1.ok);
    CHECK(!r1.isUnsupportedBinary);
    CHECK(r1.detectedFormat == "pdsx");
    CHECK(r1.nestingConfigJson == "{\"mode\":\"pds\"}");
    CHECK(loadedPds.document().pieces.size() == doc.pieces.size());
    CHECK(loadedPds.document().fabricColors.at("主布") == "#4DA6FF");
    CHECK(loadedPds.cursor() == hm.cursor());

    // 2. Plain UTF-8 JSON inside .pds
    const std::string jsonPath = tmpDir.filePath("plain_json.pds").toStdString();
    {
        const std::string jsonStr = hm.exportStateJson("{\"mode\":\"json\"}");
        QFile f(QString::fromStdString(jsonPath));
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(jsonStr.data(), static_cast<qint64>(jsonStr.size()));
        f.close();
    }
    HistoryManager loadedJson;
    ProjectLoadResult r2 = ProjectSerializer::loadProjectAuto(jsonPath, loadedJson);
    CHECK(r2.ok);
    CHECK(!r2.isUnsupportedBinary);
    CHECK(r2.detectedFormat == "json");
    CHECK(loadedJson.document().pieces.size() == doc.pieces.size());
    CHECK(loadedJson.cursor() == hm.cursor());

    // 3. Proprietary Optitex-like binary .pds rejected cleanly without touching outHistory
    const std::string binPath = tmpDir.filePath("optitex_bin.pds").toStdString();
    {
        QByteArray bin;
        bin.append("\x01\x02\x00\x00OPTITEX_BINARY_PDS\xFF\xFE\x00\x11", 26);
        QFile f(QString::fromStdString(binPath));
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(bin);
        f.close();
    }
    HistoryManager untouched;
    untouched.reset(doc, "保留原始状态");
    ProjectLoadResult r3 = ProjectSerializer::loadProjectAuto(binPath, untouched);
    CHECK(!r3.ok);
    CHECK(r3.isUnsupportedBinary);
    CHECK(untouched.document().pieces.size() == doc.pieces.size());
    CHECK(untouched.cursor() == 0);
}

void testTier2FieldsSerializationRoundTrip() {
    QTemporaryDir tmpDir;
    CHECK(tmpDir.isValid());

    PatternDocument doc = makeSampleDoc();
    EntityId p1Id = doc.pieces[0].id;
    EntityId p2Id = doc.pieces[1].id;

    // Populate all Tier 2 Piece fields
    doc.pieces[0].notes = "前片领口注意吃势 4mm";
    doc.pieces[0].inWorkspace = true;
    EntityId dartId = createDartWithCap(doc.pieces[0], 0, 0.5, 24.0, 90.0, DartFoldDir::TowardsLeg1, doc.nextId);
    CHECK(dartId != kInvalidId && doc.pieces[0].darts.size() == 1);
    setCornerType(doc.pieces[0], 0, CornerType::FoldedHem, 12.0);
    setCornerType(doc.pieces[0], 1, CornerType::Envelope, 6.5);
    EntityId pleatId = createPleatWithCap(doc.pieces[1], 0, 0.5, PleatKind::Variable, 20.0, 10.0, true, doc.nextId);
    CHECK(pleatId != kInvalidId && doc.pieces[1].pleats.size() == 1);
    EntityId tlId = savePieceTrackLine(doc.pieces[0], "初版轮廓", doc.nextId);
    CHECK(tlId != kInvalidId && doc.pieces[0].trackLines.size() == 1);

    // Populate all Tier 2 Document fields: M24 library & bookmarks, M05 constraints, M27 compare & POM
    syncInitialLibrary(doc);
    CHECK(doc.libraryPieces.size() == 2);
    CHECK(doc.pieces[0].librarySourceId != kInvalidId);
    EntityId bmId = savePlacementBookmark(doc, "审版位置A");
    CHECK(bmId != kInvalidId && doc.savedPlacements.size() == 1);

    EntityId eqId = addEqualSegmentConstraint(doc, "侧缝等长", {{p1Id, 1, false}, {p2Id, 3, false}}, 0.25);
    EntityId ptId = addPointConnectionConstraint(doc, "肩点对接", p1Id, doc.pieces[0].boundary[0].id,
                                                 p2Id, doc.pieces[1].boundary[0].id);
    CHECK(eqId != kInvalidId && ptId != kInvalidId);

    CompareLengthGroup cg;
    cg.id = doc.allocId();
    cg.name = "前后侧缝对比";
    cg.plusSegments = {{p1Id, 1, false}};
    cg.minusSegments = {{p2Id, 3, false}};
    cg.useSewLine = true;
    doc.compareGroups.push_back(cg);

    PomMeasurementItem pom;
    pom.id = doc.allocId();
    pom.code = "POM-01";
    pom.nameZh = "后中长";
    pom.nameEn = "Center Back Length";
    pom.kind = PomKind::SegmentChain;
    pom.segments = {{p2Id, 1, false}};
    pom.targetMm = 450.0;
    pom.toleranceMm = 2.5;
    pom.notes = "洗水后量";
    doc.pomItems.push_back(pom);
    recomputeAllPomItems(doc);

    HistoryManager hm;
    hm.reset(doc, "Tier2初始");

    // Verify undo/redo preserves Tier 2 fields via delta mutation
    CHECK(hm.executeMutation("t2_note", "修改工艺备注", {p1Id}, [p1Id](PatternDocument& d) {
        Piece* p = findP(d, p1Id);
        if (!p) return false;
        p->notes = "更新后的工艺备注";
        p->inWorkspace = false;
        return true;
    }));
    CHECK(findP(hm.document(), p1Id)->notes == "更新后的工艺备注");
    CHECK(!findP(hm.document(), p1Id)->inWorkspace);
    CHECK(hm.undo());
    CHECK(findP(hm.document(), p1Id)->notes == "前片领口注意吃势 4mm");
    CHECK(findP(hm.document(), p1Id)->inWorkspace);
    CHECK(hm.redo());

    auto verifyLoaded = [&](const HistoryManager& loaded) {
        const auto& ld = loaded.document();
        CHECK(ld.pieces.size() == 2);
        const Piece* lp1 = findP(ld, p1Id);
        const Piece* lp2 = findP(ld, p2Id);
        CHECK(lp1 != nullptr && lp2 != nullptr);
        CHECK(lp1->notes == "更新后的工艺备注");
        CHECK(!lp1->inWorkspace);
        CHECK(lp1->librarySourceId == doc.pieces[0].librarySourceId);
        CHECK(std::fabs(lp1->seamCornerParamMm - 6.5) < 1e-4);
        CHECK(lp1->boundary[0].cornerType == CornerType::FoldedHem);
        CHECK(lp1->boundary[1].cornerType == CornerType::Envelope);
        CHECK(lp1->darts.size() == 1);
        CHECK(lp1->darts[0].id == dartId);
        CHECK(lp1->darts[0].foldDir == DartFoldDir::TowardsLeg1);
        CHECK(lp1->darts[0].hasCap);
        CHECK(lp1->trackLines.size() == 1);
        CHECK(lp1->trackLines[0].label == "初版轮廓");
        CHECK(!lp1->trackLines[0].localPolyline.empty());

        CHECK(lp2->pleats.size() == 1);
        CHECK(lp2->pleats[0].id == pleatId);
        CHECK(lp2->pleats[0].kind == PleatKind::Variable);
        CHECK(std::fabs(lp2->pleats[0].topDepthMm - 20.0) < 1e-4);
        CHECK(std::fabs(lp2->pleats[0].bottomDepthMm - 10.0) < 1e-4);

        CHECK(ld.libraryPieces.size() == 2);
        CHECK(ld.savedPlacements.size() == 1);
        CHECK(ld.savedPlacements[0].name == "审版位置A");
        CHECK(ld.savedPlacements[0].poses.size() == 2);
        CHECK(ld.equalConstraints.size() == 1);
        CHECK(ld.equalConstraints[0].name == "侧缝等长");
        CHECK(ld.equalConstraints[0].targets.size() == 2);
        CHECK(ld.pointConnections.size() == 1);
        CHECK(ld.pointConnections[0].name == "肩点对接");
        CHECK(ld.compareGroups.size() == 1);
        CHECK(ld.compareGroups[0].name == "前后侧缝对比");
        CHECK(ld.pomItems.size() == 1);
        CHECK(ld.pomItems[0].code == "POM-01");
        CHECK(ld.pomItems[0].nameZh == "后中长");
        CHECK(std::fabs(ld.pomItems[0].targetMm - 450.0) < 1e-4);
    };

    // Round-trip 1: .pdsx
    const std::string pdsxPath = tmpDir.filePath("tier2_full.pdsx").toStdString();
    std::string err;
    CHECK(ProjectSerializer::savePdsx(pdsxPath, hm, "", &err));
    HistoryManager loadedPdsx;
    CHECK(ProjectSerializer::loadPdsx(pdsxPath, loadedPdsx).ok);
    verifyLoaded(loadedPdsx);

    // Round-trip 2: .pds via saveProject / loadProjectAuto
    const std::string pdsPath = tmpDir.filePath("tier2_full.pds").toStdString();
    CHECK(ProjectSerializer::saveProject(pdsPath, hm, "", &err));
    HistoryManager loadedPds;
    CHECK(ProjectSerializer::loadProjectAuto(pdsPath, loadedPds).ok);
    verifyLoaded(loadedPds);
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);

    testBasicUndoRedoAndJump();
    testStress1000Steps();
    testBranchArchiving();
    testDragCoalescing();
    testOriginalDiff();
    testPdsxRoundTripAndCorruptRejection();
    testFabricColorsAndInternalSeamPersistence();
    testAutosaveRecovery();
    testPdsCompatRoundTripAndProprietaryDetection();
    testTier2FieldsSerializationRoundTrip();

    if (g_failed == 0) {
        std::cout << "[PASS] test_history: all checks passed!" << std::endl;
        return 0;
    }
    std::cerr << "[FAIL] test_history: " << g_failed << " check(s) failed." << std::endl;
    return 1;
}
