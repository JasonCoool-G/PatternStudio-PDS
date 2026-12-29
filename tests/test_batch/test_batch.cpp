#include "pds_batch/batch_engine.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_history/history_manager.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

#include <atomic>
#include <cmath>
#include <iostream>
#include <string>

using namespace pds::batch;
using namespace pds::geo;
using namespace pds::history;

namespace {

int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] test_batch line " << line << ": " << expr << std::endl;
        ++g_failed;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

QByteArray readAllBytes(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

void testBatchEngineApiAndRecovery() {
    QTemporaryDir tmpDir;
    CHECK(tmpDir.isValid());
    const std::string baseDir = tmpDir.path().toUtf8().toStdString();

    const std::string script =
        "; Tier 2 batch engine test script\n"
        "ECHO Starting batch pipeline\n"
        "LOAD_SAMPLE 1\n"
        "SET_SEAM 12.0 *\n"
        "SET_CORNER Envelope *\n"
        "SCALE 101 100 *\n"
        "CLEANUP_POINTS 0.25\n"
        "ARRANGE_WORKSPACE 30\n"
        "SOLVE_CONSTRAINTS\n"
        "RECOMPUTE_POM\n"
        "VERIFY_NAMES\n"
        "SAVE \"out_project.pdsx\"\n"
        "EXPORT_DXF \"out_aama.dxf\" AAMA\n"
        "EXPORT_SVG \"out_pattern.svg\"\n"
        "EXPORT_PDF \"out_techpack.pdf\" TECHPACK\n"
        "EXPORT_PDF \"out_1to1.pdf\" 1TO1\n"
        "EXPORT_PLT \"out_plot.plt\"\n"
        "EXPORT_CSV \"out_report.csv\" FULL\n";

    BatchEngine engine;
    engine.loadScriptText(script, baseDir);
    CHECK(engine.totalLines() >= 15);

    // 1. Dry-run syntax check
    BatchRunResult dr = engine.dryRun();
    CHECK(dr.ok);
    CHECK(!dr.logs.empty());

    // 2. Full execution
    HistoryManager history;
    BatchRunResult res = engine.runAll(history);
    if (!res.ok) {
        std::cerr << engine.formatLogReport() << std::endl;
    }
    CHECK(res.ok);
    CHECK(!res.stopped);
    CHECK(!history.document().pieces.empty());
    CHECK(std::fabs(history.document().pieces[0].boundary[0].seamAllowance - 12.0) < 1e-3);
    CHECK(history.document().pieces[0].boundary[0].cornerType == CornerType::Envelope);

    // Verify all exported files exist and are valid
    CHECK(QFileInfo(tmpDir.filePath("out_project.pdsx")).size() > 200);
    QByteArray dxfBytes = readAllBytes(tmpDir.filePath("out_aama.dxf"));
    CHECK(dxfBytes.size() > 500 && dxfBytes.contains("EOF"));
    QByteArray svgBytes = readAllBytes(tmpDir.filePath("out_pattern.svg"));
    CHECK(svgBytes.size() > 500 && svgBytes.contains("<svg") && svgBytes.contains("</svg>"));
    QByteArray pdfTpBytes = readAllBytes(tmpDir.filePath("out_techpack.pdf"));
    CHECK(pdfTpBytes.startsWith("%PDF-1.4") && pdfTpBytes.contains("%%EOF"));
    QByteArray pdf11Bytes = readAllBytes(tmpDir.filePath("out_1to1.pdf"));
    CHECK(pdf11Bytes.startsWith("%PDF-1.4") && pdf11Bytes.contains("%%EOF"));
    QByteArray pltBytes = readAllBytes(tmpDir.filePath("out_plot.plt"));
    CHECK(pltBytes.contains("IN;") && pltBytes.contains("SP0;"));
    QByteArray csvBytes = readAllBytes(tmpDir.filePath("out_report.csv"));
    CHECK(csvBytes.size() > 100 && csvBytes.startsWith("\xEF\xBB\xBF"));

    std::string logReport = engine.formatLogReport();
    std::string jsonReport = engine.formatJsonReport();
    CHECK(logReport.find("SUCCESS") != std::string::npos || logReport.find("OK") != std::string::npos);
    CHECK(jsonReport.find("\"ok\": true") != std::string::npos);

    // 3. Error + continueRun(skipFailedLine=true)
    BatchEngine errEngine;
    errEngine.loadScriptText(
        "LOAD_SAMPLE 0\n"
        "UNKNOWN_INVALID_CMD foo\n"
        "ECHO Resumed after error\n",
        baseDir);
    HistoryManager h2;
    BatchRunResult rFail = errEngine.runAll(h2);
    CHECK(!rFail.ok);
    BatchRunResult rCont = errEngine.continueRun(h2, true);
    CHECK(rCont.ok);

    // 4. Stop flag cooperative cancellation
    BatchEngine stopEngine;
    stopEngine.loadScriptText("LOAD_SAMPLE 0\nECHO line2\n", baseDir);
    std::atomic<bool> stopFlag{true};
    HistoryManager h3;
    BatchRunResult rStop = stopEngine.runAll(h3, &stopFlag);
    CHECK(rStop.stopped);
}

void testPatternStudioBatchCliExecutable() {
    QTemporaryDir tmpDir;
    CHECK(tmpDir.isValid());

    const QString binDir = QCoreApplication::applicationDirPath();
#ifdef _WIN32
    const QString exePath = QDir(binDir).filePath("PatternStudioBatch.exe");
#else
    const QString exePath = QDir(binDir).filePath("PatternStudioBatch");
#endif
    CHECK(QFileInfo::exists(exePath));
    if (!QFileInfo::exists(exePath)) {
        std::cerr << "[FAIL] PatternStudioBatch executable not found at: "
                  << exePath.toStdString() << std::endl;
        return;
    }

    // 1. --help returns 0
    {
        QProcess proc;
        proc.start(exePath, {"--help"});
        CHECK(proc.waitForFinished(10000));
        CHECK(proc.exitStatus() == QProcess::NormalExit);
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().contains("PatternStudioBatch"));
    }

    // 2. Write .btf file and execute via CLI (--dry-run then full run with --log & --json-report)
    const QString btfPath = tmpDir.filePath("pipeline.btf");
    {
        QFile f(btfPath);
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray btfContent =
            "# CLI QA Verification Script\n"
            "LOAD_SAMPLE 2\n"
            "SET_SEAM 10 *\n"
            "ARRANGE_WORKSPACE 25\n"
            "EXPORT_DXF cli_out.dxf AAMA\n"
            "EXPORT_SVG cli_out.svg\n"
            "EXPORT_PDF cli_out.pdf TECHPACK\n"
            "EXPORT_PLT cli_out.plt\n"
            "EXPORT_CSV cli_out.csv FULL\n";
        f.write(btfContent);
        f.close();
    }

    // --dry-run
    {
        QProcess proc;
        proc.start(exePath, {"--script", btfPath, "--dry-run"});
        CHECK(proc.waitForFinished(15000));
        CHECK(proc.exitCode() == 0);
        CHECK(proc.readAllStandardOutput().contains("VALID"));
    }

    // Full execution
    const QString logPath = tmpDir.filePath("cli_log.txt");
    const QString jsonPath = tmpDir.filePath("cli_report.json");
    {
        QProcess proc;
        proc.start(exePath, {"--script", btfPath, "--log", logPath, "--json-report", jsonPath});
        CHECK(proc.waitForFinished(30000));
        if (proc.exitCode() != 0) {
            std::cerr << "[FAIL] PatternStudioBatch CLI stdout:\n"
                      << proc.readAllStandardOutput().toStdString()
                      << "\nstderr:\n"
                      << proc.readAllStandardError().toStdString() << std::endl;
        }
        CHECK(proc.exitStatus() == QProcess::NormalExit);
        CHECK(proc.exitCode() == 0);
    }

    CHECK(QFileInfo(tmpDir.filePath("cli_out.dxf")).size() > 500);
    CHECK(readAllBytes(tmpDir.filePath("cli_out.svg")).contains("<svg"));
    CHECK(readAllBytes(tmpDir.filePath("cli_out.pdf")).startsWith("%PDF-1.4"));
    CHECK(readAllBytes(tmpDir.filePath("cli_out.plt")).contains("IN;"));
    CHECK(readAllBytes(tmpDir.filePath("cli_out.csv")).startsWith("\xEF\xBB\xBF"));
    CHECK(QFileInfo(logPath).size() > 50);
    CHECK(readAllBytes(jsonPath).contains("\"ok\": true"));
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);

    testBatchEngineApiAndRecovery();
    testPatternStudioBatchCliExecutable();

    if (g_failed == 0) {
        std::cout << "[PASS] test_batch: all checks passed!" << std::endl;
        return 0;
    }
    std::cerr << "[FAIL] test_batch: " << g_failed << " check(s) failed." << std::endl;
    return 1;
}
