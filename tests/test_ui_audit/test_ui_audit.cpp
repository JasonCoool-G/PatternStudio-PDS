#include <QtTest>
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QtConcurrent/QtConcurrent>

#include "pds_ui/main_window.hpp"
#include "pds_ui/cad_canvas_widget.hpp"
#include "pds_ui/catia_toolbars.hpp"
#include "pds_ui/classic_chrome.hpp"
#include "pds_ui/classic_docks.hpp"
#include "pds_ui/fluent_ribbon.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/left_toolbox.hpp"
#include "pds_ui/move_point_dialog.hpp"
#include "pds_ui/nesting_dialog.hpp"
#include "pds_ui/panels.hpp"
#include "pds_ui/pds_icons.hpp"
#include "pds_ui/piece_bar_widget.hpp"
#include "pds_ui/preferences_dialog.hpp"
#include "pds_ui/walk_options_dialog.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_guide/rich_tooltip.hpp"
#include "pds_io/dxf_exporter.hpp"
#include "pds_io/dxf_importer.hpp"
#include "pds_io/sample_patterns.hpp"

#include <QMenu>
#include <QMenuBar>
#include <QSettings>

#include <cmath>
#include <vector>

class TestUiAudit : public QObject {
    Q_OBJECT

private slots:
    void testTooltipAudit100Percent();
    void testSampleLoadingAndHistoryJump();
    void testCanvasRender100Pieces20kVertsP95();
    void testAsyncDxfAndNestingHeartbeatStall();
    void testScreenshotsGeneration();
    void testF5ToggleAndWalkPreview();
    void testR3ToolPersistenceAndDashPixels();
    void testR4ClickToWalkAndDialogsAudit();
    void testR5Toolbox12CategoriesAndDialogs();
    void testR6CatiaAutoCadAndInternalSeam();
    void testR7UnifiedHeaderFloatingTreeAndDarkTooltip();
    void testTier2DualUiHotSwitchIconsAndTooltipAudit();
};

void TestUiAudit::testTooltipAudit100Percent() {
    pds::ui::MainWindow win;
    win.loadSamplePattern(1);
    win.show();
    QApplication::processEvents();

    std::vector<std::string> missingMain;
    const bool okMain = pds::guide::RichTooltipManager::auditWidgetTree(&win, missingMain);
    if (!okMain) {
        QString msg = "Missing tooltips in MainWindow:\n";
        for (const auto& s : missingMain) msg += "  - " + QString::fromStdString(s) + "\n";
        qWarning().noquote() << msg;
    }
    QVERIFY2(okMain, qPrintable(QString("MainWindow tooltip audit failed, missing %1").arg(missingMain.size())));

    pds::ui::NestingDialog nestDlg(win.history().document(), &win);
    nestDlg.show();
    QApplication::processEvents();

    std::vector<std::string> missingNest;
    const bool okNest = pds::guide::RichTooltipManager::auditWidgetTree(&nestDlg, missingNest);
    if (!okNest) {
        QString msg = "Missing tooltips in NestingDialog:\n";
        for (const auto& s : missingNest) msg += "  - " + QString::fromStdString(s) + "\n";
        qWarning().noquote() << msg;
    }
    QVERIFY2(okNest, qPrintable(QString("NestingDialog tooltip audit failed, missing %1").arg(missingNest.size())));
}

void TestUiAudit::testSampleLoadingAndHistoryJump() {
    pds::ui::MainWindow win;
    for (int i = 0; i < 3; ++i) {
        win.loadSamplePattern(i);
        QVERIFY2(!win.history().document().pieces.empty(), "Sample pattern must have pieces");
    }

    auto pid = win.history().document().pieces.front().id;
    const double origX = win.history().document().pieces.front().transform.translation.x;

    QVERIFY(win.history().executeMutation(
        "test_move", "测试平移裁片", {pid},
        [pid](pds::geo::PatternDocument& doc) {
            auto* p = doc.findPiece(pid);
            if (!p) return false;
            p->transform.translation.x += 50.0;
            return true;
        }));
    QVERIFY(std::fabs(win.history().document().findPiece(pid)->transform.translation.x - (origX + 50.0)) < 1e-4);
    QVERIFY(win.history().maxOriginalDeviationMm() > 49.0);

    // Jump back to #0
    QVERIFY(win.history().jumpTo(0));
    QVERIFY(std::fabs(win.history().document().findPiece(pid)->transform.translation.x - origX) < 1e-4);
    QVERIFY(win.history().maxOriginalDeviationMm() < 0.01);

    // Jump forward to #1
    QVERIFY(win.history().jumpTo(1));
    QVERIFY(std::fabs(win.history().document().findPiece(pid)->transform.translation.x - (origX + 50.0)) < 1e-4);
}

void TestUiAudit::testCanvasRender100Pieces20kVertsP95() {
    // Build synthetic stress pattern: 100 pieces x 200 vertices = 20,000 vertices
    pds::geo::PatternDocument doc;
    doc.styleName = "Stress100x200";
    for (int i = 0; i < 100; ++i) {
        pds::geo::Piece pc;
        pc.id = doc.allocId();
        pc.name = "Piece_" + std::to_string(i + 1);
        pc.fabricType = (i % 3 == 0) ? "主布" : (i % 3 == 1 ? "里布" : "粘合衬");
        pc.seamVisible = true;
        pc.boundary.reserve(200);
        for (int k = 0; k < 200; ++k) {
            const double ang = 2.0 * pds::geo::kPi * k / 200.0;
            const double r = 80.0 + 12.0 * std::sin(ang * 5.0);
            pds::geo::ContourPoint cp;
            cp.id = doc.allocId();
            cp.pos = {r * std::cos(ang), r * std::sin(ang)};
            cp.isCurve = false;
            cp.seamAllowance = 8.0;
            pc.boundary.push_back(cp);
        }
        const int col = i % 10;
        const int row = i / 10;
        pc.transform.translation = {col * 240.0, row * 240.0};
        doc.pieces.push_back(std::move(pc));
    }

    pds::ui::MainWindow win;
    win.history().reset(doc, "压力测试100片20000顶点");
    win.show();
    win.resize(1380, 860);
    win.canvas()->invalidateCache();
    win.canvas()->fitAll();
    QApplication::processEvents();
    win.canvas()->resetFrameStats();

    // Force 40 real repaint frames
    for (int f = 0; f < 40; ++f) {
        win.canvas()->repaint();
    }
    const double p95 = win.canvas()->p95FrameMs();
    const double last = win.canvas()->lastFrameMs();
    qInfo().noquote() << QString("BENCHMARK 100pc/20k-verts canvas: last=%1 ms, P95=%2 ms, visible=%3")
                             .arg(last, 0, 'f', 2)
                             .arg(p95, 0, 'f', 2)
                             .arg(win.canvas()->lastVisiblePieceCount());
    QVERIFY2(p95 < 8.0, qPrintable(QString("Canvas P95 frame time %1 ms exceeded 8.0 ms target").arg(p95)));
}

void TestUiAudit::testAsyncDxfAndNestingHeartbeatStall() {
    auto doc = pds::io::SamplePatterns::loadSample(1);
    const QString tmpDxf = QDir::temp().filePath("pds_ui_audit_async.dxf");
    std::string err;
    QVERIFY2(pds::io::DxfExporter::exportDocument(tmpDxf.toStdString(), doc, pds::io::DxfExportFormat::Aama, &err),
             err.c_str());

    // Measure heartbeat max stall during async DXF import
    QElapsedTimer hb;
    hb.start();
    qint64 lastTick = hb.nsecsElapsed();
    double maxStallMs = 0.0;
    QTimer ticker;
    ticker.setInterval(2);
    connect(&ticker, &QTimer::timeout, [&]() {
        const qint64 now = hb.nsecsElapsed();
        const double gapMs = (now - lastTick) / 1e6;
        if (gapMs > maxStallMs) maxStallMs = gapMs;
        lastTick = now;
    });
    ticker.start();

    bool dxfDone = false;
    QFutureWatcher<pds::io::DxfImportResult> watcher;
    connect(&watcher, &QFutureWatcher<pds::io::DxfImportResult>::finished, [&]() { dxfDone = true; });
    watcher.setFuture(QtConcurrent::run([tmpDxf]() { return pds::io::DxfImporter::importFile(tmpDxf.toStdString()); }));

    QElapsedTimer waitT; waitT.start();
    while (!dxfDone && waitT.elapsed() < 5000) {
        QApplication::processEvents();
    }
    ticker.stop();
    QVERIFY(dxfDone);
    qInfo().noquote() << QString("BENCHMARK async DXF import max heartbeat stall: %1 ms").arg(maxStallMs, 0, 'f', 2);
    QFile::remove(tmpDxf);

    // Background Nesting heartbeat check
    pds::ui::NestingDialog nestDlg(doc);
    nestDlg.show();
    QApplication::processEvents();
    lastTick = hb.nsecsElapsed();
    maxStallMs = 0.0;
    ticker.start();

    bool nestDone = false;
    connect(&nestDlg, &pds::ui::NestingDialog::nestingFinished, [&](bool) { nestDone = true; });
    nestDlg.startNesting();
    waitT.restart();
    while (!nestDone && waitT.elapsed() < 15000) {
        QApplication::processEvents();
    }
    ticker.stop();
    QVERIFY(nestDone);
    qInfo().noquote() << QString("BENCHMARK background nesting max heartbeat stall: %1 ms").arg(maxStallMs, 0, 'f', 2);
    QVERIFY2(maxStallMs < 16.0, qPrintable(QString("Main-thread stall %1 ms >= 16 ms during nesting").arg(maxStallMs)));
}

void TestUiAudit::testScreenshotsGeneration() {
    pds::ui::MainWindow win;
    win.loadSamplePattern(1);
    const QString mainPng = QDir::temp().filePath("pds_test_main.png");
    const QString nestPng = QDir::temp().filePath("pds_test_nesting.png");
    QVERIFY(win.saveWindowScreenshot(mainPng));
    QVERIFY(QFileInfo(mainPng).size() > 5000);
    QVERIFY(win.saveNestingScreenshot(nestPng));
    QVERIFY(QFileInfo(nestPng).size() > 5000);
    QFile::remove(mainPng);
    QFile::remove(nestPng);
}

void TestUiAudit::testF5ToggleAndWalkPreview() {
    pds::ui::MainWindow win;
    win.loadSamplePattern(1);
    QVERIFY(!win.history().document().pieces.empty());
    const bool beforePrimary = win.history().document().pieces.front().isCutLinePrimary;

    // F5 toggles inner/outer seam mode on ALL visible pieces when selection is empty
    QVERIFY(win.toolManager().toggleSewCutModeOnSelection());
    QCOMPARE(win.history().document().pieces.front().isCutLinePrimary, !beforePrimary);
    QVERIFY(win.toolManager().toggleSewCutModeOnSelection());
    QCOMPARE(win.history().document().pieces.front().isCutLinePrimary, beforePrimary);

    // Screenshots for F5 & Walk mode
    const QString f5Png = QDir::temp().filePath("pds_test_f5.png");
    const QString walkPng = QDir::temp().filePath("pds_test_walk.png");
    QVERIFY(win.saveF5Screenshot(f5Png));
    QVERIFY(QFileInfo(f5Png).size() > 5000);
    QVERIFY(win.saveWalkScreenshot(walkPng));
    QVERIFY(QFileInfo(walkPng).size() > 5000);
    QVERIFY(win.toolManager().preview().hasWalkGhost);
    QFile::remove(f5Png);
    QFile::remove(walkPng);
}

static int countColorTransitionsOnRect(const QImage& img, const std::function<bool(const QColor&)>& match) {
    int maxTransitions = 0;
    for (int y = 0; y < img.height(); y += 2) {
        bool prev = false;
        int runs = 0;
        for (int x = 0; x < img.width(); ++x) {
            const bool cur = match(img.pixelColor(x, y));
            if (cur != prev) { ++runs; prev = cur; }
        }
        if (runs > maxTransitions) maxTransitions = runs;
    }
    return maxTransitions;
}

void TestUiAudit::testR3ToolPersistenceAndDashPixels() {
    pds::ui::MainWindow win;
    win.loadSamplePattern(1);
    win.show();
    win.resize(1380, 860);
    QApplication::processEvents();

    // 1. Clicking CATIA toolbar buttons for Join/Cut/Seam/Walk MUST keep tool active (never bounce to Select!)
    auto* cb = win.catiaToolbars();
    QVERIFY(cb != nullptr);
    QCOMPARE(cb->count(), 12);
    for (auto tid : {pds::tools::ToolId::JoinPieces,
                     pds::tools::ToolId::CutPiece,
                     pds::tools::ToolId::SeamAllowance,
                     pds::tools::ToolId::WalkPiece}) {
        emit cb->toolSelected(tid);
        QCOMPARE(win.toolManager().activeTool(), tid);
    }
    win.toolManager().escapeToSelect();

    // 2. Pressing F5 preserves exact vertex count & physical area AND renders distinct dashed runs on QImage
    const auto& front0 = win.history().document().pieces.front();
    const size_t vertCount0 = front0.boundary.size();
    const double sewArea0 = pds::geo::polygonArea(pds::geo::pieceWorldSewPolygon(front0));
    const double cutArea0 = pds::geo::polygonArea(pds::geo::pieceWorldCutPolygon(front0));

    // Zoom tight onto front piece shoulder/armhole
    auto bb0 = pds::geo::pieceWorldBBox(front0);
    pds::geo::BBox zb;
    zb.expand(pds::geo::Vec2{bb0.minX - 15.0, bb0.minY + bb0.height() * 0.5});
    zb.expand(pds::geo::Vec2{bb0.maxX + 15.0, bb0.maxY + 15.0});
    win.canvas()->zoomToWorldRect(zb, 20.0);
    QApplication::processEvents();
    const QImage imgOuter = win.canvas()->grab().toImage();

    // Check orange-red long-dashed cut line (#D83B01 light / #FF8C5A dark) has multiple dash-gap transitions
    const int redRuns = countColorTransitionsOnRect(imgOuter, [](const QColor& c) {
        return c.red() > 170 && c.green() < 165 && c.blue() < 120;
    });
    qInfo().noquote() << QString("R3 outer-seam red-orange dash transitions: %1").arg(redRuns);
    QVERIFY2(redRuns >= 4, qPrintable(QString("Expected visible red-orange dashed outer seam (>=4 transitions), got %1").arg(redRuns)));

    // Toggle F5 to inner seam
    QVERIFY(win.toolManager().toggleSewCutModeOnSelection());
    const auto& front1 = win.history().document().pieces.front();
    QVERIFY(front1.isCutLinePrimary);
    QCOMPARE(front1.boundary.size(), vertCount0);
    const double sewArea1 = pds::geo::polygonArea(pds::geo::pieceWorldSewPolygon(front1));
    const double cutArea1 = pds::geo::polygonArea(pds::geo::pieceWorldCutPolygon(front1));
    QVERIFY2(std::fabs(sewArea1 - sewArea0) / std::max(1.0, sewArea0) < 0.005, "Sew area drifted on F5");
    QVERIFY2(std::fabs(cutArea1 - cutArea0) / std::max(1.0, cutArea0) < 0.005, "Cut area drifted on F5");

    win.canvas()->invalidateCache();
    win.canvas()->zoomToWorldRect(zb, 20.0);
    QApplication::processEvents();
    const QImage imgInner = win.canvas()->grab().toImage();

    // Check bright blue long-dashed inner sew line (#0F6CBD) has multiple dash-gap transitions
    const int blueRuns = countColorTransitionsOnRect(imgInner, [](const QColor& c) {
        return c.blue() > 150 && c.red() < 60 && c.green() > 75 && c.green() < 165;
    });
    qInfo().noquote() << QString("R3 inner-seam blue dash transitions: %1").arg(blueRuns);
    QVERIFY2(blueRuns >= 4, qPrintable(QString("Expected visible blue dashed inner seam (>=4 transitions), got %1").arg(blueRuns)));

    // 3. Verify zoom seam compare screenshot generation
    const QString zoomPng = QDir::temp().filePath("pds_test_zoom_seam.png");
    QVERIFY(win.saveZoomSeamScreenshot(zoomPng));
    QVERIFY(QFileInfo(zoomPng).size() > 10000);
    QFile::remove(zoomPng);
}

void TestUiAudit::testR6CatiaAutoCadAndInternalSeam() {
    pds::ui::MainWindow win;
    win.setUiMode(pds::ui::UiMode::Modern, false);
    win.loadSamplePattern(1);
    win.show();
    win.resize(1440, 900);
    QApplication::processEvents();

    // 1. 12 independent CATIA perimeter QToolBars (all 4 dock areas + toggleable!)
    auto* cb = win.catiaToolbars();
    QVERIFY(cb != nullptr);
    QCOMPARE(cb->count(), 12);
    for (auto* bar : cb->toolbars()) {
        QVERIFY(bar->allowedAreas() == Qt::AllToolBarAreas);
        QVERIFY(bar->isMovable() && bar->isFloatable());
    }

    // 2. Word/Excel/PowerPoint collapsible horizontal Ribbon
    auto* rib = win.ribbon();
    QVERIFY(rib != nullptr);
    QVERIFY(!rib->isRibbonCollapsed());
    rib->setRibbonCollapsed(true, false);
    QVERIFY(rib->isRibbonCollapsed());
    rib->setRibbonCollapsed(false, false);
    QVERIFY(!rib->isRibbonCollapsed());

    // 3. Unassigned fabric color = grey-white #C8CDD4 + custom fabric color resolve
    QCOMPARE(pds::ui::FabricColorPalette::resolve(win.history().document(), "未分配").name().toUpper(), QString("#C8CDD4"));
    QCOMPARE(pds::ui::FabricColorPalette::resolve(win.history().document(), "").name().toUpper(), QString("#C8CDD4"));
    QVERIFY(win.toolManager().setFabricColor("里布", "#22C55E"));
    QCOMPARE(pds::ui::FabricColorPalette::resolve(win.history().document(), "里布").name().toUpper(), QString("#22C55E"));

    // 4. CATIA left Fabric-Piece Specification Tree exists with root + fabric groups
    QVERIFY(win.pieceTree() && win.pieceTree()->treeWidget());
    QVERIFY(win.pieceTree()->treeWidget()->topLevelItemCount() == 1);
    QVERIFY(win.pieceTree()->treeWidget()->topLevelItem(0)->childCount() >= 3);

    // 5. Cursor companion icon + hint default ON & toggleable OFF
    QVERIFY(win.canvas()->showCursorToolHint());
    win.canvas()->setShowCursorToolHint(false);
    QVERIFY(!win.canvas()->showCursorToolHint());
    win.canvas()->setShowCursorToolHint(true);

    // 6. All 13 filter flags & 8 granular presets
    win.toolManager().filter().applyPreset(pds::tools::FilterPreset::CurvePointsOnly);
    QCOMPARE(win.toolManager().filter().mask(), static_cast<uint32_t>(pds::geo::FilterCurvePoint));
    win.toolManager().filter().applyPreset(pds::tools::FilterPreset::CornerPointsOnly);
    QCOMPARE(win.toolManager().filter().mask(), static_cast<uint32_t>(pds::geo::FilterCornerPoint));
    win.toolManager().filter().applyPreset(pds::tools::FilterPreset::InternalPointsOnly);
    QCOMPARE(win.toolManager().filter().mask(), static_cast<uint32_t>(pds::geo::FilterInternalPoint));
    win.toolManager().filter().applyPreset(pds::tools::FilterPreset::InternalLinesOnly);
    QCOMPARE(win.toolManager().filter().mask(), static_cast<uint32_t>(pds::geo::FilterInternal));
    win.toolManager().filter().applyPreset(pds::tools::FilterPreset::InternalClosedOnly);
    QCOMPARE(win.toolManager().filter().mask(), static_cast<uint32_t>(pds::geo::FilterInternalClosed));
    win.toolManager().filter().applyPreset(pds::tools::FilterPreset::All);

    // 7. Screenshots for AutoCAD+CATIA and Internal F5 compare
    const QString catiaPng = QDir::temp().filePath("pds_test_catia.png");
    const QString intF5Png = QDir::temp().filePath("pds_test_int_f5.png");
    QVERIFY(win.saveCatiaAutoCadScreenshot(catiaPng));
    QVERIFY(QFileInfo(catiaPng).size() > 15000);
    QVERIFY(win.saveInternalF5Screenshot(intF5Png));
    QVERIFY(QFileInfo(intF5Png).size() > 15000);
    QFile::remove(catiaPng);
    QFile::remove(intF5Png);
}

void TestUiAudit::testR4ClickToWalkAndDialogsAudit() {
    pds::ui::MainWindow win;
    win.loadSamplePattern(1);
    win.show();
    win.resize(1380, 860);
    QApplication::processEvents();

    // 1. 100% tooltip audit on WalkOptionsDialog & MovePointDialog
    pds::ui::WalkOptionsDialog walkDlg(win.toolManager(), &win);
    walkDlg.show();
    pds::ui::MovePointDialog moveDlg(38.4, 39.19, &win);
    moveDlg.show();
    QApplication::processEvents();

    std::vector<std::string> missingWalk, missingMove;
    QVERIFY2(pds::guide::RichTooltipManager::auditWidgetTree(&walkDlg, missingWalk),
             qPrintable(QString("WalkOptionsDialog missing %1 tooltips").arg(missingWalk.size())));
    QVERIFY2(pds::guide::RichTooltipManager::auditWidgetTree(&moveDlg, missingMove),
             qPrintable(QString("MovePointDialog missing %1 tooltips").arg(missingMove.size())));
    moveDlg.close();

    // 2. Click-to-Walk hover invariance: Click 1 -> Click 2 -> hover MUST NOT move piece -> Click 3 sets Red X!
    win.toolManager().setActiveTool(pds::tools::ToolId::WalkPiece);
    const auto& pieces = win.history().document().pieces;
    QVERIFY(pieces.size() >= 2);
    const auto bbW = pds::geo::pieceWorldBBox(pieces[0]);
    const auto bbS = pds::geo::pieceWorldBBox(pieces[1]);
    win.toolManager().onMousePress(pds::geo::Vec2{bbW.maxX - 10.0, bbW.minY + bbW.height() * 0.72}, 45.0, false, false);
    QVERIFY(win.toolManager().preview().hasWalkPick1);
    win.toolManager().onMousePress(pds::geo::Vec2{bbS.minX + 10.0, bbS.minY + bbS.height() * 0.72}, 45.0, false, false);
    QVERIFY(win.toolManager().preview().hasWalkGhost);
    QVERIFY(!win.toolManager().preview().walkShowRedX);

    const double arcBeforeHover = win.toolManager().walkState().distStationaryMm;
    win.toolManager().onMouseMove(pds::geo::Vec2{bbS.minX + 10.0, bbS.minY + bbS.height() * 0.25}, 45.0, false, false);
    const double arcAfterHover = win.toolManager().walkState().distStationaryMm;
    QVERIFY2(std::fabs(arcAfterHover - arcBeforeHover) < 1e-4, "Hover move without clicking MUST NOT move Walk piece!");

    // Click 3 along stationary edge -> piece walks AND walkShowRedX becomes true!
    win.toolManager().onMousePress(pds::geo::Vec2{bbS.minX + 10.0, bbS.minY + bbS.height() * 0.45}, 45.0, false, false);
    QVERIFY(win.toolManager().preview().walkShowRedX);
    walkDlg.refreshFromTools();
    const size_t nStatBefore = win.history().document().pieces[1].notches.size();
    const size_t nMoveBefore = win.history().document().pieces[0].notches.size();
    walkDlg.triggerDualNotch();
    QCOMPARE(win.history().document().pieces[1].notches.size(), nStatBefore + 1);
    QCOMPARE(win.history().document().pieces[0].notches.size(), nMoveBefore + 1);
    walkDlg.close();

    // 3. Ctrl+W screenshot generation
    const QString ctrlWPng = QDir::temp().filePath("pds_test_ctrl_w.png");
    QVERIFY(win.saveCtrlWScreenshot(ctrlWPng));
    QVERIFY(QFileInfo(ctrlWPng).size() > 10000);
    QFile::remove(ctrlWPng);

    // 4. SEW / 在裁剪线 badge toggle check
    auto* sb = win.findChild<pds::ui::FilterStatusBar*>();
    QVERIFY(sb != nullptr);
    emit sb->seamModeToggleRequested();
    QVERIFY(win.history().document().pieces.front().isCutLinePrimary);
}

void TestUiAudit::testR5Toolbox12CategoriesAndDialogs() {
    pds::ui::MainWindow win;
    win.loadSamplePattern(1);
    win.show();
    win.resize(1380, 860);
    QApplication::processEvents();

    auto* acc = win.toolboxAccordion();
    QVERIFY(acc != nullptr);
    const QStringList expected = {
        QStringLiteral("我的喜爱工具"), QStringLiteral("一般工具"), QStringLiteral("输入"),
        QStringLiteral("点-剪口-钮位"), QStringLiteral("移动"), QStringLiteral("旋转"),
        QStringLiteral("建立及裁剪"), QStringLiteral("图形"), QStringLiteral("缝份"),
        QStringLiteral("死褶及生褶"), QStringLiteral("对称半片"), QStringLiteral("基线")
    };
    QCOMPARE(acc->categoryCount(), 12);
    QCOMPARE(acc->categoryTitles(), expected);

    // 100% tooltip audit including all 12 categories & buttons
    std::vector<std::string> missing;
    QVERIFY2(pds::guide::RichTooltipManager::auditWidgetTree(&win, missing),
             qPrintable(QString("MainWindow R5 missing %1 tooltips").arg(missing.size())));

    // Screenshot generation checks
    const QString tbPng = QDir::temp().filePath("pds_test_toolbox12.png");
    const QString bizPng = QDir::temp().filePath("pds_test_biz_diff.png");
    QVERIFY(win.saveToolboxScreenshot(tbPng));
    QVERIFY(QFileInfo(tbPng).size() > 10000);
    QVERIFY(win.saveBizDiffScreenshot(bizPng));
    QVERIFY(QFileInfo(bizPng).size() > 10000);
    QFile::remove(tbPng);
    QFile::remove(bizPng);
}

void TestUiAudit::testR7UnifiedHeaderFloatingTreeAndDarkTooltip() {
    pds::ui::MainWindow win;
    win.setUiMode(pds::ui::UiMode::Modern, false);
    win.loadSamplePattern(1);
    win.show();
    win.resize(1440, 900);
    QApplication::processEvents();

    // 1. Frameless window + ONE single merged #UnifiedTitleBar, NO legacy #QatBar
    QVERIFY(win.windowFlags() & Qt::FramelessWindowHint);
    auto* unified = win.findChild<QWidget*>("UnifiedTitleBar");
    QVERIFY2(unified != nullptr, "Expected merged #UnifiedTitleBar");
    QVERIFY2(win.findChild<QWidget*>("QatBar") == nullptr, "Legacy #QatBar must be removed");

    // 2. Transparent floating CATIA spec tree overlaid directly on canvas_, NO visible QDockWidget in Modern mode
    QVERIFY(win.pieceTree() != nullptr);
    QCOMPARE(win.pieceTree()->parentWidget(), static_cast<QWidget*>(win.canvas()));
    int visibleDocks = 0;
    for (auto* d : win.findChildren<QDockWidget*>()) {
        if (d->isVisible()) ++visibleDocks;
    }
    QCOMPARE(visibleDocks, 0);
    QVERIFY(!win.isSpecTreeCollapsed());
    win.pieceTree()->setCollapsed(true, false);
    QVERIFY(win.isSpecTreeCollapsed());
    win.pieceTree()->setCollapsed(false, false);
    QVERIFY(!win.isSpecTreeCollapsed());

    // 3. Right Inspector & History drawer collapsed by default, expands >= 260px, collapses to 0
    QVERIFY(!win.isRightDrawerExpanded());
    QCOMPARE(win.rightDrawerPanel()->maximumWidth(), 0);
    win.setRightDrawerExpanded(true, 1, false);
    QApplication::processEvents();
    QVERIFY(win.isRightDrawerExpanded());
    QVERIFY2(win.rightDrawerPanel()->width() >= 260,
             qPrintable(QString("Expanded drawer width %1 < 260").arg(win.rightDrawerPanel()->width())));
    win.setRightDrawerExpanded(false, -1, false);
    QApplication::processEvents();
    QVERIFY(!win.isRightDrawerExpanded());
    QCOMPARE(win.rightDrawerPanel()->maximumWidth(), 0);

    // 4. RichTooltipManager dark theme + rendered popup center pixel luminance < 75
    QVERIFY(pds::guide::RichTooltipManager::instance().isDarkTheme());
    win.ribbon()->setTabIndex(7);
    QApplication::processEvents();
    QWidget* targetBtn = win.ribbon()->actionButton("cursor_hint_toggle");
    QVERIFY(targetBtn != nullptr);
    pds::guide::RichTooltipManager::instance().showTooltipFor(targetBtn, "cursor_hint_toggle");
    QElapsedTimer wt;
    wt.start();
    while (wt.elapsed() < 260) QApplication::processEvents();
    QWidget* pop = pds::guide::RichTooltipManager::instance().popupWidget();
    QVERIFY(pop != nullptr && pop->isVisible());
    const QImage popImg = pop->grab().toImage();
    const QColor center = popImg.pixelColor(popImg.width() / 2, popImg.height() / 2);
    const double lum = 0.2126 * center.red() + 0.7152 * center.green() + 0.0722 * center.blue();
    qInfo().noquote() << QString("R7 dark RichTooltipPopup center RGB=(%1,%2,%3) lum=%4")
                             .arg(center.red()).arg(center.green()).arg(center.blue()).arg(lum, 0, 'f', 1);
    QVERIFY2(lum < 75.0, qPrintable(QString("Dark tooltip luminance %1 >= 75").arg(lum)));
    pds::guide::RichTooltipManager::instance().hideTooltip();

    // 5. 100% tooltip audit including all new Round 7 header/tree/drawer controls
    std::vector<std::string> missing;
    const bool okAudit = pds::guide::RichTooltipManager::auditWidgetTree(&win, missing);
    if (!okAudit) {
        QString msg = "R7 missing tooltips:\n";
        for (const auto& s : missing) msg += "  - " + QString::fromStdString(s) + "\n";
        qWarning().noquote() << msg;
    }
    QVERIFY2(okAudit, qPrintable(QString("R7 tooltip audit failed, missing %1").arg(missing.size())));

    // 6. R7 Drawer + QMenu screenshot hook
    const QString dmPng = QDir::temp().filePath("pds_test_r7_drawer_menu.png");
    QVERIFY(win.saveDrawerMenuScreenshot(dmPng));
    QVERIFY(QFileInfo(dmPng).size() > 15000);
    QFile::remove(dmPng);

    // 7. Measure steady-state canvas_->grab() P95 at 1440x900
    win.setRightDrawerExpanded(false, -1, false);
    win.pieceTree()->setCollapsed(false, false);
    win.canvas()->fitAll();
    QApplication::processEvents();
    (void)win.canvas()->grab(); // warm bgCache_
    std::vector<double> grabMs;
    grabMs.reserve(25);
    QElapsedTimer gt;
    for (int i = 0; i < 25; ++i) {
        gt.restart();
        (void)win.canvas()->grab();
        grabMs.push_back(gt.nsecsElapsed() / 1e6);
    }
    std::sort(grabMs.begin(), grabMs.end());
    double avgGrab = 0.0;
    for (double v : grabMs) avgGrab += v;
    avgGrab /= grabMs.size();
    const double p95Grab = grabMs[static_cast<size_t>(std::floor(0.95 * (grabMs.size() - 1)))];
    qInfo().noquote() << QString("R7 steady canvas->grab() 1440x900: avg=%1 ms, P95=%2 ms, lastFrame=%3 ms")
                             .arg(avgGrab, 0, 'f', 2).arg(p95Grab, 0, 'f', 2).arg(win.canvas()->lastFrameMs(), 0, 'f', 2);
}

struct QActionSignalProbe : public QObject {
    static int countReceivers(const QObject* obj, const char* signal) {
        return static_cast<const QActionSignalProbe*>(obj)->receivers(signal);
    }
};

static void collectLeafMenuActions(QMenu* menu, QList<QAction*>& out) {
    if (!menu) return;
    for (QAction* act : menu->actions()) {
        if (!act || act->isSeparator()) continue;
        if (act->menu()) {
            collectLeafMenuActions(act->menu(), out);
        } else {
            out.append(act);
        }
    }
}

void TestUiAudit::testTier2DualUiHotSwitchIconsAndTooltipAudit() {
    // 1. Verify default startup UI mode is ClassicPds when QSettings UI/Mode is unset
    {
        QSettings st("PatternStudio", "PatternStudio");
        const QVariant prevMode = st.value("UI/Mode");
        st.remove("UI/Mode");
        st.sync();

        pds::ui::MainWindow freshWin;
        QCOMPARE(freshWin.uiMode(), pds::ui::UiMode::ClassicPds);

        if (prevMode.isValid()) st.setValue("UI/Mode", prevMode);
        else st.remove("UI/Mode");
        st.sync();
    }

    pds::ui::MainWindow win;
    win.setUiMode(pds::ui::UiMode::ClassicPds, false);
    win.loadSamplePattern(1);
    win.show();
    win.resize(1440, 900);
    QApplication::processEvents();

    // 2. Classic top-level menu bar strictly 7 items, 0 Grading / 0 3D / 0 dead menus
    QMenuBar* mb = win.classicMenuBar();
    QVERIFY(mb != nullptr);
    QVERIFY(win.classicMenuBuilder() != nullptr);
    QCOMPARE(win.classicMenuBuilder()->topLevelMenuCount(), 7);
    QList<QAction*> topActs = mb->actions();
    QCOMPARE(topActs.size(), 7);
    const QStringList expectedMenus = {
        QStringLiteral("文件"), QStringLiteral("编辑"), QStringLiteral("纸样"),
        QStringLiteral("设计"), QStringLiteral("工具"), QStringLiteral("视图"), QStringLiteral("说明")
    };
    const QStringList forbiddenKeywords = {
        QStringLiteral("放码"), QStringLiteral("Grading"),
        QStringLiteral("3D"), QStringLiteral("读图板"),
        QStringLiteral("PLM"), QStringLiteral("O-Cloud")
    };
    int totalLeafActions = 0;
    for (int i = 0; i < topActs.size(); ++i) {
        QString cleanTitle = topActs[i]->text();
        cleanTitle.remove('&');
        QVERIFY2(cleanTitle.contains(expectedMenus[i]),
                 qPrintable(QString("Top menu %1 expected '%2', got '%3'").arg(i).arg(expectedMenus[i], cleanTitle)));
        QMenu* sub = topActs[i]->menu();
        QVERIFY(sub != nullptr);
        QList<QAction*> leaves;
        collectLeafMenuActions(sub, leaves);
        QVERIFY2(!leaves.isEmpty(), qPrintable(QString("Top menu '%1' has 0 leaf actions").arg(cleanTitle)));
        for (QAction* leaf : leaves) {
            ++totalLeafActions;
            for (const QString& bad : forbiddenKeywords) {
                QVERIFY2(!leaf->text().contains(bad, Qt::CaseInsensitive),
                         qPrintable(QString("Forbidden menu item '%1' matches '%2'").arg(leaf->text(), bad)));
            }
            // Verify every leaf action is NOT a dead stub (must be connected to a signal/slot or toolbar toggleViewAction)
            QVERIFY2(!leaf->text().trimmed().isEmpty(), "Empty menu action label");
            const int rxCount = QActionSignalProbe::countReceivers(leaf, SIGNAL(triggered(bool)))
                              + QActionSignalProbe::countReceivers(leaf, SIGNAL(toggled(bool)));
            QVERIFY2(rxCount > 0 || leaf->isCheckable(),
                     qPrintable(QString("Dead menu action with 0 receivers: '%1'").arg(leaf->text())));
        }
    }
    qInfo().noquote() << QString("Tier 2 Classic MenuBar audit: 7 top menus, %1 live leaf actions, 0 forbidden/dead").arg(totalLeafActions);

    // 3. 9 Classic toolbars exist and are independently toggleable
    auto* ctb = win.classicToolbars();
    QVERIFY(ctb != nullptr);
    QCOMPARE(ctb->toolbarCount(), 9);
    for (int i = 0; i < 9; ++i) {
        QToolBar* tb = ctb->toolbar(i);
        QVERIFY(tb != nullptr);
        const bool wasVis = tb->isVisible();
        tb->setVisible(!wasVis);
        QCOMPARE(tb->isVisible(), !wasVis);
        tb->setVisible(wasVis);
    }

    // Verify PieceBarWidget and 6 classic professional panels exist
    QVERIFY(win.pieceBar() != nullptr);
    QVERIFY(win.pieceBar()->visibleCardCount() >= 5);
    QVERIFY(win.classicToolbox() != nullptr);
    QCOMPARE(win.classicToolbox()->categoryCount(), 12);
    QVERIFY(win.viewSelectionPanel() != nullptr);
    QVERIFY(win.compareLengthPanel() != nullptr);
    QVERIFY(win.pomTablePanel() != nullptr);
    QVERIFY(win.pieceSummaryPanel() != nullptr);
    QVERIFY(win.constraintManagerPanel() != nullptr);

    // 4. Zero-restart hot-switch ClassicPds <-> Modern preserves doc/history and takes < 150ms
    const size_t pieceCountBefore = win.history().document().pieces.size();
    const pds::geo::EntityId pid0 = win.history().document().pieces[0].id;
    QVERIFY(win.history().executeMutation("qa_hot_switch_edit", "热切换前编辑", {pid0},
        [pid0](pds::geo::PatternDocument& d) {
            auto* p = d.findPiece(pid0);
            if (!p) return false;
            p->notes = "hot_switch_preserved";
            return true;
        }));
    const size_t cursorBefore = win.history().cursor();

    QElapsedTimer swTimer;
    swTimer.start();
    win.setUiMode(pds::ui::UiMode::Modern, false);
    QApplication::processEvents();
    const double toModernMs = swTimer.nsecsElapsed() / 1e6;
    QCOMPARE(win.uiMode(), pds::ui::UiMode::Modern);
    QCOMPARE(win.history().document().pieces.size(), pieceCountBefore);
    QCOMPARE(win.history().cursor(), cursorBefore);
    QCOMPARE(QString::fromStdString(win.history().document().findPiece(pid0)->notes), QStringLiteral("hot_switch_preserved"));

    swTimer.restart();
    win.setUiMode(pds::ui::UiMode::ClassicPds, false);
    QApplication::processEvents();
    const double toClassicMs = swTimer.nsecsElapsed() / 1e6;
    QCOMPARE(win.uiMode(), pds::ui::UiMode::ClassicPds);
    QCOMPARE(win.history().document().pieces.size(), pieceCountBefore);
    QCOMPARE(win.history().cursor(), cursorBefore);
    QVERIFY(win.history().canUndo());
    qInfo().noquote() << QString("Tier 2 Hot-Switch latency: Classic->Modern=%1 ms, Modern->Classic=%2 ms")
                             .arg(toModernMs, 0, 'f', 2).arg(toClassicMs, 0, 'f', 2);
    QVERIFY2(toModernMs < 150.0, qPrintable(QString("Classic->Modern took %1 ms >= 150 ms").arg(toModernMs)));
    QVERIFY2(toClassicMs < 150.0, qPrintable(QString("Modern->Classic took %1 ms >= 150 ms").arg(toClassicMs)));

    // 5. PdsIconRegistry >= 110 original duotone vector icons render 100% valid in dark & light themes
    const QStringList allIcons = pds::ui::PdsIconRegistry::allIconIds();
    qInfo().noquote() << QString("Tier 2 PdsIconRegistry registered icons: %1").arg(allIcons.size());
    QVERIFY2(allIcons.size() >= 110, qPrintable(QString("Expected >= 110 icons, got %1").arg(allIcons.size())));
    for (const QString& iconId : allIcons) {
        QVERIFY(pds::ui::PdsIconRegistry::hasIcon(iconId));
        const QString svgDark = pds::ui::PdsIconRegistry::svgDocumentForTheme(iconId, true, 24);
        const QString svgLight = pds::ui::PdsIconRegistry::svgDocumentForTheme(iconId, false, 24);
        QVERIFY2(svgDark.contains("<svg") && svgDark.contains("</svg>"), qPrintable("Invalid dark SVG: " + iconId));
        QVERIFY2(svgLight.contains("<svg") && svgLight.contains("</svg>"), qPrintable("Invalid light SVG: " + iconId));
        QIcon icDark = pds::ui::PdsIconRegistry::icon(iconId, true, 24);
        QIcon icLight = pds::ui::PdsIconRegistry::icon(iconId, false, 24);
        QVERIFY2(!icDark.isNull() && !icDark.pixmap(24, 24).isNull(), qPrintable("Null dark icon pixmap: " + iconId));
        QVERIFY2(!icLight.isNull() && !icLight.pixmap(24, 24).isNull(), qPrintable("Null light icon pixmap: " + iconId));
    }

    // 6. RichTooltipManager::auditWidgetTree 100% 0-missing in BOTH ClassicPds & Modern modes + new dialogs!
    {
        win.setUiMode(pds::ui::UiMode::ClassicPds, false);
        QApplication::processEvents();
        std::vector<std::string> missingClassic;
        const bool okClassic = pds::guide::RichTooltipManager::auditWidgetTree(&win, missingClassic);
        if (!okClassic) {
            for (const auto& s : missingClassic) qWarning() << "Classic missing tooltip:" << QString::fromStdString(s);
        }
        QVERIFY2(okClassic, qPrintable(QString("Classic mode tooltip audit failed, missing %1").arg(missingClassic.size())));

        win.setUiMode(pds::ui::UiMode::Modern, false);
        QApplication::processEvents();
        std::vector<std::string> missingModern;
        const bool okModern = pds::guide::RichTooltipManager::auditWidgetTree(&win, missingModern);
        if (!okModern) {
            for (const auto& s : missingModern) qWarning() << "Modern missing tooltip:" << QString::fromStdString(s);
        }
        QVERIFY2(okModern, qPrintable(QString("Modern mode tooltip audit failed, missing %1").arg(missingModern.size())));

        // Audit PreferencesDialog, BatchRunnerDialog, and CraftParamDialogs
        pds::ui::PreferencesState ps;
        pds::ui::PreferencesDialog prefDlg(ps, win.toolManager().shortcuts(), 0, &win);
        prefDlg.show();
        QApplication::processEvents();
        std::vector<std::string> missingPref;
        const bool okPref = pds::guide::RichTooltipManager::auditWidgetTree(&prefDlg, missingPref);
        if (!okPref) {
            for (const auto& s : missingPref) qWarning() << "PreferencesDialog missing tooltip:" << QString::fromStdString(s);
        }
        QVERIFY2(okPref, qPrintable(QString("PreferencesDialog missing %1 tooltips").arg(missingPref.size())));
        prefDlg.close();

        pds::ui::BatchRunnerDialog batchDlg(win.history(), true, &win);
        batchDlg.show();
        QApplication::processEvents();
        std::vector<std::string> missingBatch;
        const bool okBatch = pds::guide::RichTooltipManager::auditWidgetTree(&batchDlg, missingBatch);
        if (!okBatch) {
            for (const auto& s : missingBatch) qWarning() << "BatchRunnerDialog missing tooltip:" << QString::fromStdString(s);
        }
        QVERIFY2(okBatch, qPrintable(QString("BatchRunnerDialog missing %1 tooltips").arg(missingBatch.size())));
        batchDlg.close();

        pds::ui::SeamCornerDialog cornerDlg(pds::geo::CornerType::FoldedHem, 8.0, true, &win);
        std::vector<std::string> missingCorner;
        QVERIFY2(pds::guide::RichTooltipManager::auditWidgetTree(&cornerDlg, missingCorner),
                 qPrintable(QString("SeamCornerDialog missing %1 tooltips").arg(missingCorner.size())));
    }

    // 7. Dual-UI screenshot hooks produce valid PNGs
    const QString cPng = QDir::temp().filePath("pds_t2_classic.png");
    const QString mPng = QDir::temp().filePath("pds_t2_modern.png");
    const QString pPng = QDir::temp().filePath("pds_t2_prefs.png");
    QVERIFY(win.saveClassicUiScreenshot(cPng));
    QVERIFY(QFileInfo(cPng).size() > 15000);
    QVERIFY(win.saveModernUiScreenshot(mPng));
    QVERIFY(QFileInfo(mPng).size() > 15000);
    QVERIFY(win.savePreferencesScreenshot(pPng));
    QVERIFY(QFileInfo(pPng).size() > 10000);
    QFile::remove(cPng);
    QFile::remove(mPng);
    QFile::remove(pPng);
}

QTEST_MAIN(TestUiAudit)
#include "test_ui_audit.moc"
