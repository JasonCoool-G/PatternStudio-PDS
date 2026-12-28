#include "business_workflow_suite.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_spatial.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_history/autosave_guard.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_history/project_serializer.hpp"
#include "pds_io/dxf_exporter.hpp"
#include "pds_io/dxf_importer.hpp"
#include "pds_io/plt_exporter.hpp"
#include "pds_io/sample_patterns.hpp"
#include "pds_nesting/nesting_engine.hpp"
#include "pds_nesting/nesting_exporter.hpp"
#include "pds_tools/selection_filter.hpp"
#include "pds_tools/tool_ids.hpp"
#include "pds_tools/tool_manager.hpp"
#include "pds_guide/novice_guide_dialog.hpp"
#include "pds_guide/rich_tooltip.hpp"
#include "pds_guide/tool_help_registry.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/main_window.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QTemporaryDir>
#include <QTextStream>
#include <QToolBar>
#include <QWheelEvent>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace {

struct CheckResult {
    std::string id;
    std::string dimension;
    std::string name;
    double score = 0.0;
    double maxScore = 0.0;
    bool passed = false;
    std::string measured;
    std::string notes;
};

struct ProcessRunResult {
    bool started = false;
    bool finished = false;
    int exitCode = -1;
    double elapsedMs = 0.0;
    std::string stdoutText;
    std::string stderrText;
};

std::string toStd(const QString& q) {
    return q.toUtf8().toStdString();
}

QString toQ(const std::string& s) {
    return QString::fromUtf8(s.c_str(), static_cast<qsizetype>(s.size()));
}

double percentile(std::vector<double>& vals, double p) {
    if (vals.empty()) return 0.0;
    std::sort(vals.begin(), vals.end());
    const double idx = (p / 100.0) * static_cast<double>(vals.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(idx));
    const size_t hi = static_cast<size_t>(std::ceil(idx));
    if (lo == hi) return vals[lo];
    const double t = idx - static_cast<double>(lo);
    return vals[lo] * (1.0 - t) + vals[hi] * t;
}

double currentWorkingSetMB() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return -1.0;
}

double peakWorkingSetMB() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return -1.0;
}

ProcessRunResult runProcess(const QString& program,
                            const QStringList& args,
                            const QProcessEnvironment* customEnv = nullptr,
                            int timeoutMs = 180000,
                            const QString& workDir = QString()) {
    ProcessRunResult r;
    QProcess proc;
    if (!workDir.isEmpty()) proc.setWorkingDirectory(workDir);
    if (customEnv) proc.setProcessEnvironment(*customEnv);
    QElapsedTimer t;
    t.start();
    proc.start(program, args);
    if (!proc.waitForStarted(10000)) {
        r.stderrText = "Failed to start: " + toStd(program);
        return r;
    }
    r.started = true;
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(3000);
        r.stderrText = "Timed out";
        r.elapsedMs = static_cast<double>(t.elapsed());
        return r;
    }
    r.finished = true;
    r.exitCode = proc.exitCode();
    r.elapsedMs = static_cast<double>(t.elapsed());
    r.stdoutText = toStd(QString::fromUtf8(proc.readAllStandardOutput()));
    r.stderrText = toStd(QString::fromUtf8(proc.readAllStandardError()));
    return r;
}

std::vector<pds::geo::Vec2> shrinkTowardCentroid(const std::vector<pds::geo::Vec2>& poly, double shrinkMm = 2.0) {
    if (poly.size() < 3) return poly;
    const auto c = pds::geo::polygonCentroid(poly);
    std::vector<pds::geo::Vec2> out;
    out.reserve(poly.size());
    for (const auto& p : poly) {
        const auto d = p - c;
        const double len = d.length();
        if (len > shrinkMm * 1.5) out.push_back(p - d * (shrinkMm / len));
        else out.push_back(c + d * 0.5);
    }
    return out;
}

struct DashScanStats {
    int solidPixels = 0;
    int dashedColorPixels = 0;
    int bestDashTransitions = 0;
};

DashScanStats scanSeamColorsAndDashes(const QImage& img,
                                      int xStart, int xEnd,
                                      std::function<bool(int, int, int)> isSolid,
                                      std::function<bool(int, int, int)> isDashed) {
    DashScanStats st;
    if (img.isNull()) return st;
    xStart = std::clamp(xStart, 0, img.width());
    xEnd = std::clamp(xEnd, xStart, img.width());
    const int yStart = std::max(0, static_cast<int>(img.height() * 0.08));
    const int yEnd = std::min(img.height(), static_cast<int>(img.height() * 0.94));

    for (int y = yStart; y < yEnd; ++y) {
        for (int x = xStart; x < xEnd; ++x) {
            const QRgb px = img.pixel(x, y);
            const int r = qRed(px), g = qGreen(px), b = qBlue(px);
            if (isSolid(r, g, b)) ++st.solidPixels;
            if (isDashed(r, g, b)) ++st.dashedColorPixels;
        }
    }
    for (int x = xStart; x < xEnd; ++x) {
        bool inDash = false; int runLen = 0; int transitions = 0;
        for (int y = yStart; y < yEnd; ++y) {
            const QRgb px = img.pixel(x, y);
            const bool hit = isDashed(qRed(px), qGreen(px), qBlue(px));
            if (hit != inDash) { if (runLen >= 2) ++transitions; inDash = hit; runLen = 1; }
            else ++runLen;
        }
        st.bestDashTransitions = std::max(st.bestDashTransitions, transitions);
    }
    for (int y = yStart; y < yEnd; ++y) {
        bool inDash = false; int runLen = 0; int transitions = 0;
        for (int x = xStart; x < xEnd; ++x) {
            const QRgb px = img.pixel(x, y);
            const bool hit = isDashed(qRed(px), qGreen(px), qBlue(px));
            if (hit != inDash) { if (runLen >= 2) ++transitions; inDash = hit; runLen = 1; }
            else ++runLen;
        }
        st.bestDashTransitions = std::max(st.bestDashTransitions, transitions);
    }
    return st;
}

pds::geo::PatternDocument makeStressDoc100pc20k(int pieceCount = 100, int vertsPerPiece = 204) {
    pds::geo::PatternDocument doc;
    doc.styleName = "性能压测_100片_20000点";
    for (int i = 0; i < pieceCount; ++i) {
        pds::geo::Piece p;
        p.id = doc.allocId();
        p.name = "片_" + std::to_string(i + 1);
        p.fabricType = (i % 3 == 0) ? "主布" : (i % 3 == 1 ? "里布" : "粘合衬");
        p.quantityPerSet = 1;
        p.seamVisible = true;
        p.transform.translation = {(i % 10) * 260.0, (i / 10) * 220.0};
        const double rx = 85.0 + (i % 5) * 3.0;
        const double ry = 70.0 + (i % 4) * 3.0;
        p.boundary.reserve(static_cast<size_t>(vertsPerPiece));
        for (int v = 0; v < vertsPerPiece; ++v) {
            const double ang = (2.0 * pds::geo::kPi * v) / static_cast<double>(vertsPerPiece);
            const double wave = 1.0 + 0.08 * std::sin(ang * 5.0);
            pds::geo::ContourPoint cp;
            cp.id = doc.allocId();
            cp.pos = {rx * wave * std::cos(ang), ry * wave * std::sin(ang)};
            cp.isCurve = false;
            cp.seamAllowance = 10.0;
            p.boundary.push_back(cp);
        }
        pds::geo::ensureCCWWinding(p);
        p.cachedSeamOutline = pds::geo::computeSeamOutline(p);
        p.grainline.start = {-40.0, 0.0};
        p.grainline.end = {40.0, 0.0};
        doc.pieces.push_back(std::move(p));
    }
    return doc;
}

size_t countTotalVertices(const pds::geo::PatternDocument& doc) {
    size_t n = 0;
    for (const auto& p : doc.pieces) n += p.boundary.size();
    return n;
}

double maxBBoxErrorMm(const pds::geo::PatternDocument& a, const pds::geo::PatternDocument& b) {
    if (a.pieces.size() != b.pieces.size()) return 1e9;
    double maxErr = 0.0;
    for (size_t i = 0; i < a.pieces.size(); ++i) {
        const auto ba = pds::geo::pieceWorldBBox(a.pieces[i]);
        const auto bb = pds::geo::pieceWorldBBox(b.pieces[i]);
        maxErr = std::max({maxErr, std::fabs(ba.minX - bb.minX), std::fabs(ba.minY - bb.minY),
                           std::fabs(ba.maxX - bb.maxX), std::fabs(ba.maxY - bb.maxY)});
    }
    return maxErr;
}

double maxVertexRoundTripErrorMm(const pds::geo::PatternDocument& orig, const pds::geo::PatternDocument& rt) {
    if (orig.pieces.size() != rt.pieces.size() || orig.pieces.empty()) return 1e9;
    double maxDist = 0.0;
    for (size_t i = 0; i < orig.pieces.size(); ++i) {
        const auto pA = pds::geo::pieceWorldSewPolygon(orig.pieces[i], 0.5);
        const auto pB = pds::geo::pieceWorldSewPolygon(rt.pieces[i], 0.5);
        if (pA.empty() || pB.empty()) return 1e9;
        for (const auto& pt : pA) {
            double best = 1e9;
            for (size_t j = 0; j < pB.size(); ++j)
                best = std::min(best, pds::geo::pointToSegment(pt, pB[j], pB[(j + 1) % pB.size()]).dist);
            maxDist = std::max(maxDist, best);
        }
    }
    return maxDist;
}

bool imageLooksRendered(const QString& pngPath, int& outW, int& outH, int& outUniqueColors) {
    outW = 0; outH = 0; outUniqueColors = 0;
    QImage img(pngPath);
    if (img.isNull()) return false;
    outW = img.width(); outH = img.height();
    if (outW < 640 || outH < 400) return false;
    QSet<QRgb> colors;
    const int stepX = std::max(1, outW / 64);
    const int stepY = std::max(1, outH / 48);
    for (int y = 0; y < outH; y += stepY)
        for (int x = 0; x < outW; x += stepX) colors.insert(img.pixel(x, y));
    outUniqueColors = static_cast<int>(colors.size());
    return outUniqueColors >= 12;
}

QString findDumpbinPath() {
    const QStringList candidates = {
        "C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/MSVC",
        "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC",
        "C:/Program Files/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC"
    };
    for (const auto& base : candidates) {
        QDir d(base);
        if (!d.exists()) continue;
        for (const auto& ver : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed)) {
            const QString p = base + "/" + ver + "/bin/Hostx64/x64/dumpbin.exe";
            if (QFileInfo::exists(p)) return p;
        }
    }
    return "dumpbin.exe";
}

std::vector<std::string> parseDumpbinDependents(const std::string& out) {
    std::vector<std::string> deps;
    std::istringstream iss(out);
    std::string line;
    bool inSection = false;
    while (std::getline(iss, line)) {
        if (line.find("Image has the following dependencies:") != std::string::npos) { inSection = true; continue; }
        if (inSection) {
            if (line.find("Summary") != std::string::npos) break;
            size_t a = line.find_first_not_of(" \t\r\n");
            if (a == std::string::npos) continue;
            size_t b = line.find_last_not_of(" \t\r\n");
            std::string tok = line.substr(a, b - a + 1);
            if (tok.size() > 4 && (tok.rfind(".dll") == tok.size() - 4 || tok.rfind(".DLL") == tok.size() - 4)) {
                std::transform(tok.begin(), tok.end(), tok.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                deps.push_back(tok);
            }
        }
    }
    return deps;
}

bool hasCycleDFS(const std::string& node,
                 const std::map<std::string, std::vector<std::string>>& adj,
                 std::map<std::string, int>& color,
                 std::string& outCycleInfo) {
    color[node] = 1;
    auto it = adj.find(node);
    if (it != adj.end()) {
        for (const auto& nxt : it->second) {
            if (adj.find(nxt) == adj.end()) continue;
            if (color[nxt] == 1) { outCycleInfo = node + " -> " + nxt; return true; }
            if (color[nxt] == 0 && hasCycleDFS(nxt, adj, color, outCycleInfo)) return true;
        }
    }
    color[node] = 2;
    return false;
}

std::string makeFuzzDxf(int idx) {
    switch (idx) {
        case 0: return "";
        case 1: return "   \n\t\r\n  ";
        case 2: return "0\nSECTION\n2\nHEADER\n";
        case 3: return "GARBAGE_NOT_DXF\x01\x02\x03\xFF\xFE\n12345";
        case 4: return "0\nSECTION\n2\nENTITIES\n0\nLINE\n8\n1\n10\nnan\n20\ninf\n11\n-inf\n21\n0\n0\nENDSEC\n0\nEOF\n";
        case 5: return "0\nSECTION\n2\nENTITIES\n0\nPOLYLINE\n8\n1\n70\n1\n0\nVERTEX\n10\n1e30\n20\n-1e30\n0\nVERTEX\n10\n0\n20\n0\n0\nSEQEND\n0\nENDSEC\n0\nEOF\n";
        case 6: return "0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n8\n1\n90\n999999\n70\n1\n10\n0\n20\n0\n0\nENDSEC\n0\nEOF\n";
        case 7: return "0\nSECTION\n2\nENTITIES\n0\nARC\n8\n1\n10\n0\n20\n0\n40\n-50\n50\n0\n51\n9999\n0\nENDSEC\n0\nEOF\n";
        case 8: return "0\nSECTION\n2\nENTITIES\n0\nCIRCLE\n8\n11\n10\nabc\n20\ndef\n40\nxyz\n0\nENDSEC\n0\nEOF\n";
        case 9: return "0\nSECTION\n2\nENTITIES\n0\nSPLINE\n8\n1\n70\n8\n71\n3\n72\n0\n73\n0\n0\nENDSEC\n0\nEOF\n";
        case 10: return "0\nSECTION\n2\nENTITIES\n0\nTEXT\n8\n15\n10\n0\n20\n0\n1\n\xC7\xB0\xC6\xAC\xD6\xF7\xB2\xBC\xFF\xFE\n0\nENDSEC\n0\nEOF\n";
        case 11: return "0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB1\n0\nBLOCK\n2\nB2\n0\nINSERT\n2\nB1\n0\nENDBLK\n0\nENDSEC\n0\nEOF\n";
        case 12: return "0\nSECTION\n2\nENTITIES\n0\nLINE\n8\n1\n10\n0\n20\n0\n11\n0\n21\n0\n0\nENDSEC\n0\nEOF\n";
        case 13: return "0\nSECTION\n2\nENTITIES\n0\nPOLYLINE\n8\n1\n70\n1\n0\nVERTEX\n10\n10\n20\n10\n42\n1e15\n0\nVERTEX\n10\n20\n20\n10\n0\nSEQEND\n0\nENDSEC\n0\nEOF\n";
        case 14: return "999\nCOMMENT\nnot_even_a_code\n0\n0\n0\n0\n0\n";
        case 15: return "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n-999\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n8\n1\n70\n0\n10\n0\n20\n0\n10\n50\n20\n50\n0\nENDSEC\n0\nEOF\n";
        case 16: {
            std::string s = "0\nSECTION\n2\nENTITIES\n0\nPOLYLINE\n8\n1\n70\n1\n";
            for (int i = 0; i < 50; ++i) s += "0\nVERTEX\n10\n5\n20\n5\n";
            s += "0\nSEQEND\n0\nENDSEC\n0\nEOF\n";
            return s;
        }
        case 17: return "0\nSECTION\n2\nENTITIES\n0\nPOLYLINE\n8\n1\n70\n1\n0\nVERTEX\n10\n0\n20\n0\n0\nVERTEX\n10\n100\n20\n0\n0\nVERTEX\n10\n100\n20\n100\n0\nENDSEC\n0\nEOF\n";
        case 18: {
            std::string s = "0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n8\n1\n70\n1\n";
            for (int i = 0; i < 5000; ++i) {
                const double a = (2.0 * pds::geo::kPi * i) / 5000.0;
                s += "10\n" + std::to_string(100.0 * std::cos(a)) + "\n20\n" + std::to_string(100.0 * std::sin(a)) + "\n";
            }
            s += "0\nENDSEC\n0\nEOF\n";
            return s;
        }
        case 19: return "0\nSECTION\n2\nENTITIES\n0\nTEXT\n8\n15\n10\n0\n20\n0\n1\n" + std::string(65536, 'A') + "\n0\nENDSEC\n0\nEOF\n";
        default: return "0\nEOF\n";
    }
}

void writeMarkdownReport(const QString& reportPath,
                         const std::vector<CheckResult>& checks,
                         const QString& screenshotDir,
                         const std::string& extraInfo) {
    QFileInfo fi(reportPath);
    QDir().mkpath(fi.absolutePath());
    double total = 0.0, maxTotal = 0.0;
    std::map<std::string, std::pair<double, double>> dimTotals;
    for (const auto& c : checks) {
        total += c.score; maxTotal += c.maxScore;
        dimTotals[c.dimension].first += c.score;
        dimTotals[c.dimension].second += c.maxScore;
    }
    QFile f(reportPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return;
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    out << "# PatternStudio PDS — Round 7 单行标题栏+悬浮结构树+折叠抽屉+暗色富提示动画 验收报告 (Scorer v6)\n\n";
    out << "- 生成时间: " << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n";
    out << "- 综合得分: **" << QString::number(total, 'f', 2) << " / " << QString::number(maxTotal, 'f', 2) << "**\n";
    out << "- 验收门槛: >= 9.90 / 10.00 — **" << (total >= 9.90 ? "PASS" : "NEEDS FIX") << "**\n";
    out << "- 截图目录: `" << screenshotDir << "`\n\n";
    out << "## 维度得分汇总\n\n| 维度 | 实得 | 满分 | 达成率 |\n|---|---:|---:|---:|\n";
    const std::vector<std::string> dimOrder = {
        "Dim 1 Empirical Optitex PDS 19 Parity",
        "Dim 2 CAD Data, History & Nesting",
        "Dim 3 Performance & Low-Resource",
        "Dim 4 Stability & Fault Tolerance",
        "Dim 5 UI, Usability & Deployment"
    };
    for (const auto& d : dimOrder) {
        auto it = dimTotals.find(d);
        if (it == dimTotals.end()) continue;
        out << "| " << toQ(d) << " | " << QString::number(it->second.first, 'f', 2)
            << " | " << QString::number(it->second.second, 'f', 2)
            << " | " << QString::number(it->second.second > 0 ? 100.0 * it->second.first / it->second.second : 0.0, 'f', 1) << "% |\n";
    }
    out << "| **合计** | **" << QString::number(total, 'f', 2)
        << "** | **" << QString::number(maxTotal, 'f', 2)
        << "** | **" << QString::number(maxTotal > 0 ? 100.0 * total / maxTotal : 0.0, 'f', 1) << "%** |\n\n";
    out << "## 明细指标与实测数据\n\n| ID | 维度 | 检查项 | 状态 | 实得/满分 | 实测数据 | 备注 |\n|---|---|---|---|---:|---|---|\n";
    for (const auto& c : checks) {
        out << "| " << toQ(c.id) << " | " << toQ(c.dimension) << " | " << toQ(c.name)
            << " | " << (c.passed ? "PASS" : "FAIL")
            << " | " << QString::number(c.score, 'f', 2) << "/" << QString::number(c.maxScore, 'f', 2)
            << " | " << toQ(c.measured) << " | " << toQ(c.notes) << " |\n";
    }
    if (!extraInfo.empty()) out << "\n## 附加诊断输出\n\n```text\n" << toQ(extraInfo) << "\n```\n";
    f.close();
}

} // namespace

int main(int argc, char* argv[]) {
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;
    std::set_terminate([]() { std::cerr << "[TERMINATE] Unhandled exception!\n"; std::exit(99); });
    try {
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    pds::ui::FluentTheme::applyToApplication(&app);

    QString binDir = QCoreApplication::applicationDirPath();
    QString rootDir = QDir(binDir + "/../../..").canonicalPath();
    if (rootDir.isEmpty()) rootDir = QDir::currentPath();
    QString reportPath = rootDir + "/build/score_report.md";
    QString screenshotDir = rootDir + "/build/screenshots";
    QString distDir;

    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == "--bin-dir" && i + 1 < argc) binDir = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--root-dir" && i + 1 < argc) rootDir = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--report" && i + 1 < argc) reportPath = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--screenshot-dir" && i + 1 < argc) screenshotDir = QString::fromLocal8Bit(argv[++i]);
        else if (a == "--dist-dir" && i + 1 < argc) distDir = QString::fromLocal8Bit(argv[++i]);
    }
    if (distDir.isEmpty()) {
        if (QFileInfo::exists(rootDir + "/dist/PatternStudio_v7/PatternStudio.exe"))
            distDir = rootDir + "/dist/PatternStudio_v7";
        else if (QFileInfo::exists(rootDir + "/dist/PatternStudio_v6/PatternStudio.exe"))
            distDir = rootDir + "/dist/PatternStudio_v6";
        else
            distDir = rootDir + "/dist/PatternStudio";
    }
    QDir().mkpath(screenshotDir);

    std::vector<CheckResult> checks;
    std::ostringstream extraLog;
    QTemporaryDir tempDir;
    if (!tempDir.isValid()) return 2;

    auto addCheck = [&](const std::string& id, const std::string& dim, const std::string& name,
                        double score, double maxScore, bool passed,
                        const std::string& measured, const std::string& notes = "") {
        CheckResult c{id, dim, name, std::clamp(score, 0.0, maxScore), maxScore, passed, measured, notes};
        checks.push_back(c);
        std::cout << "[" << (passed ? "PASS" : "FAIL") << "] " << id << " " << name
                  << " => " << std::fixed << std::setprecision(2) << c.score << "/" << c.maxScore
                  << " | " << measured << (notes.empty() ? "" : " (" + notes + ")") << "\n";
    };

    QProcessEnvironment testEnv = QProcessEnvironment::systemEnvironment();
    testEnv.insert("PATH", binDir + ";C:/Qt/6.8.3/msvc2022_64/bin;" + testEnv.value("PATH"));

    const QStringList suiteNames = {"test_geo", "test_history", "test_io", "test_nesting", "test_tools", "test_ui_audit", "test_business_workflow"};
    std::map<QString, ProcessRunResult> suiteResults;
    for (const auto& name : suiteNames) {
        const QString exe = binDir + "/" + name + ".exe";
        if (!QFileInfo::exists(exe)) {
            suiteResults[name] = ProcessRunResult{};
            continue;
        }
        auto res = runProcess(exe, {}, &testEnv, 180000, binDir);
        suiteResults[name] = res;
        extraLog << "=== " << toStd(name) << " (exit=" << res.exitCode << ", "
                 << std::fixed << std::setprecision(1) << res.elapsedMs << "ms) ===\n"
                 << res.stdoutText << "\n";
        if (!res.stderrText.empty()) extraLog << "[stderr]\n" << res.stderrText << "\n";
    }

    // Generate all 8 fresh Round 7 screenshots from shipped PatternStudio.exe
    const QString mainPng = screenshotDir + "/autocad_catia_main.png";
    const QString r7DrawerPng = screenshotDir + "/r7_drawer_menu.png";
    const QString f5Png = screenshotDir + "/f5_inner_seam.png";
    const QString zoomPng = screenshotDir + "/seam_zoom_compare.png";
    const QString internalF5Png = screenshotDir + "/internal_f5_compare.png";
    const QString walkPng = screenshotDir + "/walk_mode.png";
    const QString ctrlWPng = screenshotDir + "/ctrl_w_walk.png";
    const QString bizDiffPng = screenshotDir + "/biz_adjusted_diff.png";
    const QString appExe = binDir + "/PatternStudio.exe";
    auto runShot = [&](const QString& flag, const QString& path) -> bool {
        if (!QFileInfo::exists(appExe)) return false;
        QFile::remove(path);
        auto r = runProcess(appExe, {flag, path}, &testEnv, 45000, binDir);
        return r.finished && r.exitCode == 0 && QFileInfo::exists(path);
    };
    const bool mainShotOk = runShot("--catia-autocad-screenshot", mainPng);
    const bool r7DrawerShotOk = runShot("--r7-drawer-screenshot", r7DrawerPng);
    const bool f5ShotOk = runShot("--f5-screenshot", f5Png);
    const bool zoomShotOk = runShot("--zoom-seam-screenshot", zoomPng);
    const bool intF5ShotOk = runShot("--internal-f5-screenshot", internalF5Png);
    const bool walkShotOk = runShot("--walk-screenshot", walkPng);
    const bool ctrlWShotOk = runShot("--ctrl-w-screenshot", ctrlWPng);
    const bool bizDiffShotOk = runShot("--biz-diff-screenshot", bizDiffPng);

    pds::ui::MainWindow mainWin;
    mainWin.resize(1440, 900);
    mainWin.show();
    mainWin.loadSamplePattern(1);
    QApplication::processEvents();

    // =========================================================================
    // DIM 1: EMPIRICAL OPTITEX PDS 19 PARITY (3.00 pts)
    // =========================================================================
    const std::string d1 = "Dim 1 Empirical Optitex PDS 19 Parity";
    {
        // 1.1 F5 10x invariance (outer + closed internal shape) + dark-canvas pixel dash-gap scan + SEW/在裁剪线 badge sync (0.65)
        pds::geo::PatternDocument doc = pds::io::SamplePatterns::loadSample(1);
        pds::geo::Piece orig = doc.pieces[0];
        const size_t origVerts = orig.boundary.size();
        const double origSewArea = pds::geo::polygonArea(pds::geo::pieceWorldSewPolygon(orig, 0.5));
        const double origCutArea = pds::geo::polygonArea(pds::geo::pieceWorldCutPolygon(orig, 0.5));
        pds::geo::Piece p = orig;
        bool toggleOk = true;
        for (int i = 0; i < 10; ++i) toggleOk = toggleOk && pds::geo::toggleSewCutMode(p) && pds::geo::toggleSewCutMode(p);
        bool idsOk = (p.boundary.size() == origVerts), curvesOk = (p.boundary.size() == origVerts);
        for (size_t i = 0; i < std::min(origVerts, p.boundary.size()); ++i) {
            if (p.boundary[i].id != orig.boundary[i].id) idsOk = false;
            if (p.boundary[i].isCurve != orig.boundary[i].isCurve) curvesOk = false;
        }
        const double sewDrift = 100.0 * std::fabs(pds::geo::polygonArea(pds::geo::pieceWorldSewPolygon(p, 0.5)) - origSewArea) / std::max(1.0, origSewArea);
        const double cutDrift = 100.0 * std::fabs(pds::geo::polygonArea(pds::geo::pieceWorldCutPolygon(p, 0.5)) - origCutArea) / std::max(1.0, origCutArea);
        const bool f5GeoOk = toggleOk && idsOk && curvesOk && sewDrift < 0.5 && cutDrift < 0.5;

        // Closed internal shape 10x F5 invariance check
        bool intF5Ok = false;
        for (const auto& in : orig.internals) {
            if (in.closed && in.seamVisible && in.seamAllowance > 0.5) {
                pds::geo::Piece ip = orig;
                bool it = true;
                for (int i = 0; i < 10; ++i) {
                    it = it && pds::geo::toggleInternalSewCutMode(ip, in.id) &&
                               pds::geo::toggleInternalSewCutMode(ip, in.id);
                }
                const double a0 = pds::geo::polygonArea(in.cachedSeamOutline);
                double a1 = 0.0;
                for (const auto& i2 : ip.internals) if (i2.id == in.id) a1 = pds::geo::polygonArea(i2.cachedSeamOutline);
                intF5Ok = it && (std::fabs(a1 - a0) / std::max(1.0, a0) < 0.005);
                break;
            }
        }

        // Pixel dash-gap scan on internal_f5_compare.png (AutoCAD dark canvas: left=orange-red dashed cut, right=bright-blue dashed sew!)
        QImage iImg(internalF5Png);
        const int ihw = iImg.isNull() ? 0 : iImg.width() / 2;
        const auto ils = scanSeamColorsAndDashes(
            iImg, 0, ihw,
            [](int r, int g, int b) { return b > r + 20 && b >= 140; },
            [](int r, int g, int b) { return r >= 180 && g >= 60 && g <= 165 && b <= 115; });
        const auto irs = scanSeamColorsAndDashes(
            iImg, ihw, iImg.width(),
            [](int r, int g, int b) { return r >= 150 && g >= 150 && b >= 150; },
            [](int r, int g, int b) { return b >= 170 && b > r + 40; });
        const bool dashOk = ils.bestDashTransitions >= 4 && irs.bestDashTransitions >= 4;

        QAbstractButton* seamBadge = nullptr;
        for (QAbstractButton* b : mainWin.findChildren<QAbstractButton*>()) {
            if (b->property("pdsHelpId").toString() == "status_seam_mode" ||
                b->text().contains("SEW") || b->text().contains("在裁剪线")) {
                seamBadge = b; break;
            }
        }
        bool badgeSyncOk = false;
        if (seamBadge) {
            const QString t0 = seamBadge->text();
            seamBadge->click(); QApplication::processEvents();
            const QString t1 = seamBadge->text();
            seamBadge->click(); QApplication::processEvents();
            const QString t2 = seamBadge->text();
            badgeSyncOk = t0.contains("SEW") && t1.contains("裁剪") && t2.contains("SEW");
        }

        double s = (f5GeoOk ? 0.20 : 0.0) + (intF5Ok ? 0.15 : 0.0) + (dashOk ? 0.18 : 0.0) + (badgeSyncOk ? 0.12 : 0.0);
        std::ostringstream ms;
        ms << std::fixed << std::setprecision(4) << "sewDrift=" << sewDrift << "%, intF5=" << (intF5Ok ? "OK" : "FAIL")
           << ", intL_tr=" << ils.bestDashTransitions << ", intR_tr=" << irs.bestDashTransitions
           << ", SEW_badge=" << (badgeSyncOk ? "OK" : "FAIL");
        addCheck("1.1", d1, "外/内双态F5 10×零漂移 + 暗色虚线像素扫描 + SEW徽章", s, 0.65, f5GeoOk && intF5Ok && dashOk && badgeSyncOk, ms.str());
    }
    {
        // 1.2 Click-to-Walk hover invariance + Click-3 Red X + Ctrl+W options/step/ratio/F12/pivot/reconnect/restore (0.85)
        pds::history::HistoryManager hm;
        hm.reset(pds::io::SamplePatterns::loadSample(1), "r4_walk");
        pds::tools::ToolManager tm(hm);
        tm.rebuildSpatialIndex();
        tm.setActiveTool(pds::tools::ToolId::WalkPiece);

        const auto origPos0 = hm.document().pieces[0].transform.translation;
        const auto bW = pds::geo::pieceWorldBBox(hm.document().pieces[0]);
        const auto bS = pds::geo::pieceWorldBBox(hm.document().pieces[1]);
        const pds::geo::Vec2 click1{bW.maxX - 5.0, bW.center().y};
        const pds::geo::Vec2 click2{bS.minX + 5.0, bS.center().y};

        tm.onMousePress(click1, 18.0, false, false);
        tm.onMouseRelease(click1, 18.0, false, false);
        const bool pick1Ok = tm.preview().hasWalkPick1 && tm.preview().walkPick1PieceId == hm.document().pieces[0].id;

        tm.onMousePress(click2, 18.0, false, false);
        tm.onMouseRelease(click2, 18.0, false, false);
        const bool pick2Ok = tm.preview().hasWalkGhost && !tm.preview().walkShowRedX;

        // Zero overlap at Click-2 tangent kiss
        const auto statPoly = pds::geo::pieceWorldSewPolygon(hm.document().pieces[1], 0.5);
        std::vector<pds::geo::Vec2> ghost2;
        for (const auto& lp : pds::geo::tessellateBoundary(hm.document().pieces[0].boundary, true, 0.5))
            ghost2.push_back(tm.preview().walkTransform.apply(lp));
        const bool kissOk = !pds::geo::polygonsOverlap(shrinkTowardCentroid(statPoly, 2.5), shrinkTowardCentroid(ghost2, 2.5), 1e-3);

        // CRITICAL: hover move WITHOUT clicking MUST NOT move piece (0.000mm drift!)
        const double arcBeforeHover = tm.walkState().distStationaryMm;
        const auto tfBeforeHover = tm.preview().walkTransform;
        tm.onMouseMove({bS.minX + 2.0, bS.center().y + 120.0}, 18.0, false, false);
        tm.onMouseMove({bS.minX + 2.0, bS.center().y - 90.0}, 18.0, false, false);
        const double hoverDriftMm = std::fabs(tm.walkState().distStationaryMm - arcBeforeHover) +
                                    (tm.preview().walkTransform.translation - tfBeforeHover.translation).length();
        const bool hoverInvariantOk = hoverDriftMm < 1e-4 && !tm.preview().walkShowRedX;

        // Click 3 along Stationary Piece contour -> walks + BIG RED X!
        const pds::geo::Vec2 click3{bS.minX + 2.0, bS.center().y + 110.0};
        tm.onMousePress(click3, 18.0, false, false);
        tm.onMouseRelease(click3, 18.0, false, false);
        const bool click3Ok = tm.preview().walkShowRedX &&
                              std::fabs(tm.walkState().distStationaryMm) > 20.0 &&
                              tm.preview().walkTrailStationary.size() >= 2 &&
                              tm.preview().walkTrailWalking.size() >= 2;

        // stepWalk(+1/-1) exact stepMm
        const double d0 = tm.walkState().distStationaryMm;
        auto wopts = tm.walkState();
        wopts.stepMm = 3.2;
        tm.applyWalkOptions(wopts, false);
        tm.stepWalk(1);
        const double stepFwdErr = std::fabs(std::fabs(tm.walkState().distStationaryMm - d0) - 3.2);
        tm.stepWalk(-1);
        const double stepBackErr = std::fabs(tm.walkState().distStationaryMm - d0);
        const bool stepOk = stepFwdErr < 0.05 && stepBackErr < 0.05;

        // Ratio scaling via applyWalkOptions
        const double moveDist0 = tm.walkState().distMovingMm;
        auto rOpts = tm.walkState();
        rOpts.ratioMoving = 1.25;
        tm.applyWalkOptions(rOpts, false);
        const bool ratioOk = std::fabs(std::fabs(tm.walkState().distMovingMm) - std::fabs(moveDist0) * 1.25) < 0.5;
        rOpts.ratioMoving = 1.0;
        tm.applyWalkOptions(rOpts, false);

        // F12 dual matching V-notches err < 0.1mm
        const size_t nS0 = hm.document().pieces[1].notches.size();
        const size_t nW0 = hm.document().pieces[0].notches.size();
        const auto curTf = tm.preview().walkTransform;
        const bool f12Call = tm.addWalkNotch(true, true);
        double notchErr = 999.0;
        if (f12Call && hm.document().pieces[1].notches.size() == nS0 + 1 && hm.document().pieces[0].notches.size() == nW0 + 1) {
            const auto aS = hm.document().pieces[1].transform.apply(pds::geo::notchAnchorLocal(hm.document().pieces[1], hm.document().pieces[1].notches.back()));
            const auto aW = curTf.apply(pds::geo::notchAnchorLocal(hm.document().pieces[0], hm.document().pieces[0].notches.back()));
            notchErr = (aS - aW).length();
        }
        const bool f12Ok = f12Call && notchErr < 0.1;

        // F11 flip + pivotWalkPiece + reconnectWalk
        const auto tfF11a = tm.preview().walkTransform;
        tm.toggleWalkDirection();
        const bool f11Ok = std::fabs(tm.preview().walkTransform.rotationRad - tfF11a.rotationRad) > 1e-3 ||
                           (tm.preview().walkTransform.translation - tfF11a.translation).length() > 0.1;
        const double rotBeforePivot = tm.preview().walkTransform.rotationDeg();
        tm.pivotWalkPiece(5.0);
        const bool pivotOk = std::fabs((tm.preview().walkTransform.rotationDeg() - rotBeforePivot) - 5.0) < 0.1;
        tm.reconnectWalk();
        const bool reconnOk = std::fabs(tm.walkState().distStationaryMm) < 1e-3 && !tm.preview().walkShowRedX;

        // finishWalkAndRestore(false) restores piece, KEEPS notches, STAYS in Walk tool!
        tm.finishWalkAndRestore(false);
        const bool restoreOk = tm.activeTool() == pds::tools::ToolId::WalkPiece &&
                               !tm.isWalkPairActive() &&
                               (hm.document().pieces[0].transform.translation - origPos0).length() < 1e-3 &&
                               hm.document().pieces[1].notches.size() == nS0 + 1 &&
                               hm.document().pieces[0].notches.size() == nW0 + 1;

        double s = 0.0;
        if (pick1Ok && pick2Ok && kissOk) s += 0.15;
        if (hoverInvariantOk) s += 0.15;
        if (click3Ok) s += 0.12;
        if (stepOk && ratioOk) s += 0.13;
        if (f12Ok) s += 0.15;
        if (f11Ok && pivotOk && reconnOk && restoreOk) s += 0.15;
        std::ostringstream ms;
        ms << std::fixed << std::setprecision(3)
           << "kiss=" << (kissOk ? "OK" : "FAIL") << ", hoverDrift=" << hoverDriftMm
           << "mm, C3_redX=" << (click3Ok ? "OK" : "FAIL") << ", step=" << (stepOk ? "OK" : "FAIL")
           << ", ratio=" << (ratioOk ? "OK" : "FAIL") << ", F12=" << notchErr
           << "mm, F11/piv/rec/res=" << (f11Ok && pivotOk && reconnOk && restoreOk ? "OK" : "FAIL");
        addCheck("1.2", d1, "点选Walk/悬停不动/红X/Ctrl+W步幅比率/F12<0.1mm/复位留口", s, 0.85,
                 pick1Ok && pick2Ok && kissOk && hoverInvariantOk && click3Ok && stepOk && ratioOk && f12Ok && f11Ok && pivotOk && reconnOk && restoreOk,
                 ms.str());
    }
    {
        // 1.3 Tool persistence + M Click-2 pendingMoveConfirm/adjust/cancel + Q bbox + hasHover (0.90)
        const std::vector<std::pair<pds::tools::ToolId, QString>> toolChecks = {
            {pds::tools::ToolId::JoinPieces, "J"}, {pds::tools::ToolId::BuildPiece, "B"},
            {pds::tools::ToolId::CutPiece, "C"}, {pds::tools::ToolId::SeamAllowance, "S"},
            {pds::tools::ToolId::AddPoint, "O"}, {pds::tools::ToolId::AddNotch, "N"},
            {pds::tools::ToolId::MovePoint, "M"}, {pds::tools::ToolId::MultiMove, "Q"},
            {pds::tools::ToolId::WalkPiece, "W"}
        };
        int stayedCount = 0;
        for (const auto& [tid, key] : toolChecks) {
            mainWin.toolManager().escapeToSelect();
            mainWin.toolManager().selection().clear();
            mainWin.toolManager().handleKeyPress(toStd(key));
            if (mainWin.toolManager().activeTool() == tid) ++stayedCount;
        }
        int btnStay = 0;
        for (const auto& [tid, helpKey] : std::vector<std::pair<pds::tools::ToolId, const char*>>{
                 {pds::tools::ToolId::JoinPieces, "join_pieces"}, {pds::tools::ToolId::CutPiece, "cut_piece"},
                 {pds::tools::ToolId::SeamAllowance, "seam_allowance"}, {pds::tools::ToolId::WalkPiece, "walk_piece"}}) {
            mainWin.toolManager().escapeToSelect();
            mainWin.toolManager().selection().clear();
            for (QAbstractButton* b : mainWin.findChildren<QAbstractButton*>()) {
                if (b->property("pdsHelpId").toString() == helpKey) {
                    b->click(); QApplication::processEvents();
                    if (mainWin.toolManager().activeTool() == tid) ++btnStay;
                    break;
                }
            }
        }

        // M Click-1 / Click-2 -> pendingMoveConfirm() + adjustLastPointMove + cancelLastPointMove
        pds::history::HistoryManager hm;
        hm.reset(pds::io::SamplePatterns::loadSample(1), "m_r4");
        pds::tools::ToolManager tm(hm);
        tm.rebuildSpatialIndex();
        tm.setActiveTool(pds::tools::ToolId::MovePoint);
        const auto pt0 = hm.document().pieces[0].transform.apply(hm.document().pieces[0].boundary[0].pos);
        tm.onMousePress(pt0, 15.0, false, false);
        tm.onMouseRelease(pt0, 15.0, false, false);
        tm.onMouseMove(pt0 + pds::geo::Vec2{20.0, 10.0}, 15.0, false, false);
        tm.onMousePress(pt0 + pds::geo::Vec2{20.0, 10.0}, 15.0, false, false);
        tm.onMouseRelease(pt0 + pds::geo::Vec2{20.0, 10.0}, 15.0, false, false);
        const auto pmc = tm.pendingMoveConfirm();
        const bool pmcOk = pmc.active && std::fabs(pmc.dxMm - 20.0) < 0.5 && std::fabs(pmc.dyMm - 10.0) < 0.5;
        tm.adjustLastPointMove(30.0, -5.0);
        const auto ptAdj = hm.document().pieces[0].transform.apply(hm.document().pieces[0].boundary[0].pos);
        const bool adjOk = (ptAdj - (pt0 + pds::geo::Vec2{30.0, -5.0})).length() < 0.5;
        tm.cancelLastPointMove();
        const auto ptCanc = hm.document().pieces[0].transform.apply(hm.document().pieces[0].boundary[0].pos);
        const bool cancOk = (ptCanc - pt0).length() < 0.5;

        // Q move-in-bbox
        tm.setActiveTool(pds::tools::ToolId::MultiMove);
        tm.selection().clear();
        const auto bb = pds::geo::pieceWorldBBox(hm.document().pieces[0]);
        tm.selection().applyMarquee(tm.spatialIndex().marqueeSelect(hm.document(), bb.inflated(5.0), false, pds::geo::FilterPoint), false, false);
        const auto sb = hm.document().pieces[0].transform.apply(hm.document().pieces[0].boundary[0].pos);
        tm.onMousePress(bb.center(), 15.0, false, false);
        tm.onMouseMove(bb.center() + pds::geo::Vec2{15.0, 10.0}, 15.0, false, false);
        tm.onMouseRelease(bb.center() + pds::geo::Vec2{15.0, 10.0}, 15.0, false, false);
        const bool qOk = (hm.document().pieces[0].transform.apply(hm.document().pieces[0].boundary[0].pos) - (sb + pds::geo::Vec2{15.0, 10.0})).length() < 1.0;

        // Hover checks
        const auto pA = hm.document().pieces[0].transform.apply(hm.document().pieces[0].boundary[0].pos);
        const auto pB = hm.document().pieces[0].transform.apply(hm.document().pieces[0].boundary[1].pos);
        tm.setActiveTool(pds::tools::ToolId::AddPoint);
        tm.onMouseMove((pA + pB) * 0.5, 20.0, false, false);
        const bool hO = tm.preview().hasHover && !tm.preview().hoverLabel.empty();
        tm.setActiveTool(pds::tools::ToolId::SeamAllowance);
        tm.onMouseMove((pA + pB) * 0.5, 20.0, false, false);
        const bool hS = tm.preview().hasHover && !tm.preview().hoverLabel.empty();

        double s = 0.20 * (static_cast<double>(stayedCount) / 9.0) +
                   0.18 * (static_cast<double>(btnStay) / 4.0) +
                   (pmcOk && adjOk && cancOk ? 0.28 : 0.0) +
                   (qOk ? 0.12 : 0.0) + (hO && hS ? 0.12 : 0.0);
        std::ostringstream ms;
        ms << "keys=" << stayedCount << "/9, btns=" << btnStay << "/4, M_dlg=" << (pmcOk ? "OK" : "FAIL")
           << ", M_adj/canc=" << (adjOk && cancOk ? "OK" : "FAIL") << ", Q=" << (qOk ? "OK" : "FAIL")
           << ", hover(O/S)=" << (hO && hS ? "OK" : "FAIL");
        addCheck("1.3", d1, "工具保持 + M弹窗精确调整/取消 + Q框移 + 悬停预览", s, 0.90,
                 stayedCount == 9 && btnStay == 4 && pmcOk && adjOk && cancOk && qOk && hO && hS, ms.str());
    }
    {
        const auto& descs = pds::tools::allToolDescriptors();
        bool toolsOk = suiteResults["test_tools"].finished && suiteResults["test_tools"].exitCode == 0;
        pds::tools::SelectionFilter flt; int fc = 0;
        for (auto fl : {pds::geo::FilterPoint, pds::geo::FilterCurvePoint, pds::geo::FilterCornerPoint,
                        pds::geo::FilterSegment, pds::geo::FilterInternal, pds::geo::FilterNotch,
                        pds::geo::FilterDrillHole, pds::geo::FilterDart, pds::geo::FilterGrainline,
                        pds::geo::FilterText, pds::geo::FilterPiece,
                        pds::geo::FilterInternalPoint, pds::geo::FilterInternalClosed}) {
            flt.setMask(0); flt.setEnabled(fl, true); if (flt.isEnabled(fl)) ++fc;
        }
        // Check all 7 granular filter presets + 12 independent CATIA QToolBars + activeToolCursorHint
        int presetOk = 0;
        flt.applyPreset(pds::tools::FilterPreset::PiecesOnly); if (flt.isEnabled(pds::geo::FilterPiece) && !flt.isEnabled(pds::geo::FilterPoint)) ++presetOk;
        flt.applyPreset(pds::tools::FilterPreset::CurvePointsOnly); if (flt.isEnabled(pds::geo::FilterCurvePoint) && !flt.isEnabled(pds::geo::FilterCornerPoint)) ++presetOk;
        flt.applyPreset(pds::tools::FilterPreset::CornerPointsOnly); if (flt.isEnabled(pds::geo::FilterCornerPoint) && !flt.isEnabled(pds::geo::FilterCurvePoint)) ++presetOk;
        flt.applyPreset(pds::tools::FilterPreset::PointsOnly); if (flt.isEnabled(pds::geo::FilterPoint)) ++presetOk;
        flt.applyPreset(pds::tools::FilterPreset::InternalPointsOnly); if (flt.isEnabled(pds::geo::FilterInternalPoint) && !flt.isEnabled(pds::geo::FilterPiece)) ++presetOk;
        flt.applyPreset(pds::tools::FilterPreset::InternalLinesOnly); if (flt.isEnabled(pds::geo::FilterInternal) && !flt.isEnabled(pds::geo::FilterInternalClosed)) ++presetOk;
        flt.applyPreset(pds::tools::FilterPreset::InternalClosedOnly); if (flt.isEnabled(pds::geo::FilterInternalClosed) && !flt.isEnabled(pds::geo::FilterInternal)) ++presetOk;
        const int catiaBars = static_cast<int>(mainWin.findChildren<QToolBar*>().size());
        const bool hintOk = !mainWin.toolManager().activeToolCursorHint().empty();

        const auto bizRep = runBusinessWorkflowSuite(&mainWin);
        extraLog << "=== 14-Stage Business Workflow (" << bizRep.passedCount << "/" << bizRep.totalCount << ") ===\n";
        for (const auto& st : bizRep.stages) {
            extraLog << "[" << (st.passed ? "PASS" : "FAIL") << "] Stage " << st.stage << " " << st.name << " | " << st.detail << "\n";
        }
        const bool ok14 = bizRep.passedCount == bizRep.totalCount && toolsOk && descs.size() >= 48 &&
                          fc == 13 && presetOk == 7 && catiaBars >= 12 && hintOk;
        addCheck("1.4", d1, "14阶段业务 + 13过滤/7预设 + 12CATIA工具条 + 光标提示",
                 (bizRep.passedCount == bizRep.totalCount ? 0.35 : 0.15) +
                 (fc == 13 && presetOk == 7 ? 0.12 : 0.0) +
                 (catiaBars >= 12 ? 0.08 : 0.0) + (hintOk ? 0.05 : 0.0),
                 0.60, ok14,
                 "biz=" + std::to_string(bizRep.passedCount) + "/14, flags=" + std::to_string(fc) +
                 "/13, presets=" + std::to_string(presetOk) + "/7, catiaTB=" + std::to_string(catiaBars) +
                 ", hint=" + (hintOk ? "OK" : "FAIL"));
    }

    // =========================================================================
    // DIM 2: CAD DATA, HISTORY & MULTI-FABRIC NESTING (2.50 pts)
    // =========================================================================
    const std::string d2 = "Dim 2 CAD Data, History & Nesting";
    {
        bool ioOk = suiteResults["test_io"].finished && suiteResults["test_io"].exitCode == 0;
        pds::geo::PatternDocument sample = pds::io::SamplePatterns::loadSample(1);
        const std::string aamaPath = toStd(tempDir.path() + "/rt_aama.dxf");
        const std::string genPath = toStd(tempDir.path() + "/rt_gen.dxf");
        bool ae = pds::io::DxfExporter::exportDocument(aamaPath, sample, pds::io::DxfExportFormat::Aama);
        auto ai = pds::io::DxfImporter::importFile(aamaPath);
        double aErr = (ae && ai.ok) ? maxBBoxErrorMm(sample, ai.doc) : 1e9;
        pds::geo::PatternDocument poly;
        poly.pieces.push_back(pds::geo::makeRectanglePiece(poly.nextId, "矩形", 320.0, 480.0, "主布", 10.0));
        bool ge = pds::io::DxfExporter::exportDocument(genPath, poly, pds::io::DxfExportFormat::GenericAutoCad);
        auto gi = pds::io::DxfImporter::importFile(genPath);
        double gErr = (ge && gi.ok) ? maxVertexRoundTripErrorMm(poly, gi.doc) : 1e9;
        const std::string pltPath = toStd(tempDir.path() + "/rt.plt");
        bool pe = pds::io::PltExporter::exportDocument(pltPath, sample);
        QFile pf(toQ(pltPath));
        bool pltOk = pe && pf.open(QIODevice::ReadOnly) && pf.readAll().contains("IN;");
        double s = (ioOk ? 0.30 : 0.0) + (aErr < 0.01 ? 0.25 : 0.0) + (gErr < 0.01 ? 0.15 : 0.0) + (pltOk ? 0.10 : 0.0);
        std::ostringstream ms;
        ms << std::fixed << std::setprecision(5) << "AAMA=" << aErr << "mm, Gen=" << gErr << "mm, PLT=" << (pltOk ? "OK" : "FAIL");
        addCheck("2.1", d2, "DXF AAMA/Generic 往返 (<0.01mm) 与 HPGL PLT", s, 0.80, ioOk && aErr < 0.01 && gErr < 0.01 && pltOk, ms.str());
    }
    {
        bool histOk = suiteResults["test_history"].finished && suiteResults["test_history"].exitCode == 0;
        pds::history::HistoryManager hm;
        hm.reset(pds::io::SamplePatterns::loadSample(1), "init");
        const auto pid = hm.document().pieces[0].id;
        hm.executeMutation("m", "1", {pid}, [&](pds::geo::PatternDocument& d) {
            if (auto* p = d.findPiece(pid)) { p->boundary[0].pos.x += 12.5; pds::geo::rebuildSeamOutline(*p); return true; }
            return false;
        });
        hm.executeMutation("m", "2", {pid}, [&](pds::geo::PatternDocument& d) {
            if (auto* p = d.findPiece(pid)) { p->boundary[0].pos.y -= 7.25; pds::geo::rebuildSeamOutline(*p); return true; }
            return false;
        });
        bool jmpOk = hm.jumpTo(1) && hm.cursor() == 1;
        hm.executeMutation("m", "br", {pid}, [&](pds::geo::PatternDocument& d) {
            if (auto* p = d.findPiece(pid)) { p->boundary[0].pos.x += 5.0; pds::geo::rebuildSeamOutline(*p); return true; }
            return false;
        });
        bool brOk = !hm.archivedBranches().empty();
        const double dev = hm.maxOriginalDeviationMm();
        // Verify fabricColors + closed InternalShape seam round-trip through .pdsx!
        hm.mutableDocument().fabricColors["里布"] = "#22C55E";
        const std::string pdsx = toStd(tempDir.path() + "/r6.pdsx");
        pds::history::HistoryManager hm2;
        bool roOk = pds::history::ProjectSerializer::savePdsx(pdsx, hm, "{}") &&
                    pds::history::ProjectSerializer::loadPdsx(pdsx, hm2).ok &&
                    hm2.cursor() == hm.cursor() && hm2.archivedBranches().size() == hm.archivedBranches().size() &&
                    hm2.document().fabricColors.count("里布") == 1 &&
                    hm2.document().fabricColors.at("里布") == "#22C55E";
        bool intSeamPersisted = false;
        for (const auto& in : hm2.document().pieces[0].internals) {
            if (in.closed && in.seamVisible && std::fabs(in.seamAllowance - 8.0) < 0.01 && in.cachedSeamOutline.size() >= 3) {
                intSeamPersisted = true; break;
            }
        }
        double s = (histOk ? 0.25 : 0.0) + (roOk ? 0.20 : 0.0) + (intSeamPersisted ? 0.10 : 0.0) + (jmpOk && brOk ? 0.15 : 0.0) + (dev >= 17.0 ? 0.10 : 0.0);
        std::ostringstream ms;
        ms << "reopen=" << (roOk ? "OK" : "FAIL") << ", fabricColors=" << (roOk ? "OK" : "FAIL")
           << ", intSeam=" << (intSeamPersisted ? "OK" : "FAIL") << ", maxDev=" << std::fixed << std::setprecision(2) << dev << "mm";
        addCheck("2.2", d2, ".pdsx 跨会话历史/面料颜色/内部缝份往返", s, 0.80, histOk && roOk && intSeamPersisted && jmpOk && brOk && dev >= 17.0, ms.str());
    }
    {
        bool nestOk = suiteResults["test_nesting"].finished && suiteResults["test_nesting"].exitCode == 0;
        pds::geo::PatternDocument doc = pds::io::SamplePatterns::loadSample(1);
        const auto fabs = pds::nesting::NestingEngine::listFabricTypes(doc);
        int ov = 0; bool okW = true, okF = true;
        for (int sets : {1, 3, 5, 10}) {
            std::vector<pds::nesting::FabricNestConfig> cfgs;
            for (const auto& f : fabs) {
                pds::nesting::FabricNestConfig c; c.fabricType = f; c.fabricWidthMm = 1500.0; c.requestedSets = sets;
                cfgs.push_back(c);
            }
            for (const auto& r : pds::nesting::NestingEngine::nestAllFabrics(doc, cfgs)) {
                if (!r.success || r.placedSets != sets) okF = false;
                ov += pds::nesting::NestingEngine::countOverlaps(r);
                if (!pds::nesting::NestingEngine::allWithinWidth(r, 0.5)) okW = false;
            }
        }
        pds::nesting::FabricNestConfig fc; fc.fabricType = fabs[0]; fc.fabricWidthMm = 1500.0; fc.maxLengthMm = 3500.0;
        fc.mode = pds::nesting::NestingMode::FitWithinLength;
        auto fr = pds::nesting::NestingEngine::nestFabric(doc, fc);
        bool fitOk = fr.success && fr.placedSets >= 1 && fr.usedLengthMm <= 3500.5 && pds::nesting::NestingEngine::countOverlaps(fr) == 0;
        std::vector<pds::nesting::FabricNestConfig> ecfgs;
        for (const auto& f : fabs) { pds::nesting::FabricNestConfig c; c.fabricType = f; c.requestedSets = 2; ecfgs.push_back(c); }
        pds::nesting::BatchExportOptions bo; bo.outputDir = toStd(tempDir.path() + "/nest_r4"); bo.stylePrefix = "R4";
        auto br = pds::nesting::NestingExporter::exportByFabric(doc, pds::nesting::NestingEngine::nestAllFabrics(doc, ecfgs), bo);
        int np = 0, nd = 0;
        for (const auto& fn : br.generatedFiles) {
            if (fn.size() > 4 && fn.substr(fn.size() - 4) == ".plt" && QFileInfo(toQ(fn)).size() > 50) ++np;
            if (fn.size() > 4 && fn.substr(fn.size() - 4) == ".dxf" && QFileInfo(toQ(fn)).size() > 100) ++nd;
        }
        bool expOk = br.ok && np == static_cast<int>(fabs.size()) && nd == static_cast<int>(fabs.size());
        double s = (nestOk ? 0.30 : 0.0) + (okF && ov == 0 && okW ? 0.25 : 0.0) + (fitOk ? 0.15 : 0.0) + (expOk ? 0.20 : 0.0);
        addCheck("2.3", d2, "多面料自动排料 (1..10套/按长求套/0重叠/分面料导出)", s, 0.90,
                 nestOk && okF && ov == 0 && okW && fitOk && expOk,
                 "overlaps=" + std::to_string(ov) + ", fitSets=" + std::to_string(fr.placedSets) + ", plt/dxf=" + std::to_string(np) + "/" + std::to_string(nd));
    }

    // =========================================================================
    // DIM 3: PERFORMANCE & LOW-RESOURCE (1.50 pts)
    // =========================================================================
    const std::string d3 = "Dim 3 Performance & Low-Resource";
    auto stressDoc = makeStressDoc100pc20k(100, 204);
    const size_t stressVerts = countTotalVertices(stressDoc);
    {
        const std::string sp = toStd(tempDir.path() + "/stress_r4.pdsx");
        pds::history::HistoryManager sh; sh.reset(stressDoc, "s");
        pds::history::ProjectSerializer::savePdsx(sp, sh);
        mainWin.openProject(toQ(sp)); QApplication::processEvents();
        QWidget* cw = nullptr;
        for (QWidget* w : mainWin.findChildren<QWidget*>())
            if (QString::fromLatin1(w->metaObject()->className()).contains("CadCanvas", Qt::CaseInsensitive)) { cw = w; break; }
        if (!cw) cw = mainWin.centralWidget();
        for (int i = 0; i < 5; ++i) { (void)cw->grab(); QApplication::processEvents(); }
        // Measure steady frames (hover / cursor / overlay updates — sceneCache_ warm)
        std::vector<double> steadyFm;
        for (int i = 0; i < 40; ++i) {
            QElapsedTimer ft; ft.start(); (void)cw->grab(); steadyFm.push_back(ft.nsecsElapsed() / 1e6);
            QApplication::processEvents();
        }
        // Measure full zoom-invalidation frames (sceneCache_ rebuild + 2Mpx HiDPI grab)
        std::vector<double> zoomFm;
        for (int i = 0; i < 20; ++i) {
            const QPointF c(cw->width() * 0.5, cw->height() * 0.5);
            QWheelEvent we(c, cw->mapToGlobal(c), QPoint(), QPoint(0, (i % 2 == 0) ? 15 : -15), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(cw, &we);
            QElapsedTimer ft; ft.start(); (void)cw->grab(); zoomFm.push_back(ft.nsecsElapsed() / 1e6);
            QApplication::processEvents();
        }
        const double steadyP95 = percentile(steadyFm, 95.0);
        const double steadyAvg = std::accumulate(steadyFm.begin(), steadyFm.end(), 0.0) / std::max<size_t>(1, steadyFm.size());
        const double zoomP95 = percentile(zoomFm, 95.0);
        const bool ok31 = (steadyP95 < 8.0) && (zoomP95 < 16.0);
        std::ostringstream ms; ms << std::fixed << std::setprecision(2)
                                  << "steady P95=" << steadyP95 << "ms (avg=" << steadyAvg << "ms, <8ms)"
                                  << ", zoomRebuild P95=" << zoomP95 << "ms (<16ms), verts=" << stressVerts;
        addCheck("3.1", d3, "100片/20k点画布渲染 (steady<8ms, zoomRebuild<16ms)",
                 ok31 ? 0.50 : (steadyP95 < 8.0 ? 0.40 : 0.25), 0.50, ok31, ms.str());
    }
    {
        pds::geo::SpatialIndex si;
        QElapsedTimer t; t.start(); si.rebuild(stressDoc); const double rb = t.nsecsElapsed() / 1e6;
        std::mt19937 rng(42); const auto wb = pds::geo::documentWorldBBox(stressDoc);
        std::uniform_real_distribution<double> dx(wb.minX, wb.maxX), dy(wb.minY, wb.maxY);
        std::vector<double> hm, mm;
        for (int i = 0; i < 500; ++i) { QElapsedTimer q; q.start(); (void)si.hitTest(stressDoc, {dx(rng), dy(rng)}, 12.0, pds::geo::FilterAll); hm.push_back(q.nsecsElapsed() / 1e6); }
        for (int i = 0; i < 100; ++i) { double x = dx(rng), y = dy(rng); QElapsedTimer q; q.start(); (void)si.marqueeSelect(stressDoc, {x - 150, y - 150, x + 150, y + 150}, true, pds::geo::FilterAll); mm.push_back(q.nsecsElapsed() / 1e6); }
        const double hp = percentile(hm, 95.0), mp = percentile(mm, 95.0);
        std::ostringstream ms; ms << std::fixed << std::setprecision(3) << "rebuild=" << rb << "ms, hitP95=" << hp << "ms, mqP95=" << mp << "ms";
        addCheck("3.2", d3, "SpatialIndex 查询 (hit<1ms, marquee<5ms)", (hp < 1.0 && mp < 5.0) ? 0.35 : 0.20, 0.35, hp < 1.0 && mp < 5.0, ms.str());
    }
    {
        const double ws = currentWorkingSetMB(), pk = peakWorkingSetMB();
        std::ostringstream ms; ms << std::fixed << std::setprecision(1) << "WorkingSet=" << ws << "MB, Peak=" << pk << "MB";
        addCheck("3.3", d3, "运行内存占用 (<150MB Working Set)", (ws > 0 && ws < 150.0) ? 0.30 : 0.15, 0.30, ws > 0 && ws < 150.0, ms.str());
    }
    {
        pds::geo::PatternDocument shirt = pds::io::SamplePatterns::loadSample(1);
        std::vector<pds::nesting::FabricNestConfig> cfgs;
        for (const auto& f : pds::nesting::NestingEngine::listFabricTypes(shirt)) { pds::nesting::FabricNestConfig c; c.fabricType = f; c.requestedSets = 10; cfgs.push_back(c); }
        double ns = 0.0; std::atomic<bool> nd{false};
        std::thread nw([&]() { (void)pds::nesting::NestingEngine::nestAllFabrics(shirt, cfgs); nd.store(true); });
        QElapsedTimer hb; hb.start(); qint64 last = hb.nsecsElapsed();
        while (!nd.load()) { QApplication::processEvents(QEventLoop::AllEvents, 2); auto now = hb.nsecsElapsed(); ns = std::max(ns, (now - last) / 1e6); last = now; }
        nw.join();
        const std::string bd = toStd(tempDir.path() + "/async_r4.dxf");
        pds::io::DxfExporter::exportDocument(bd, stressDoc, pds::io::DxfExportFormat::GenericAutoCad);
        double ds = 0.0; std::atomic<bool> dd{false};
        std::thread dw([&]() { (void)pds::io::DxfImporter::importFile(bd); dd.store(true); });
        hb.restart(); last = hb.nsecsElapsed();
        while (!dd.load()) { QApplication::processEvents(QEventLoop::AllEvents, 2); auto now = hb.nsecsElapsed(); ds = std::max(ds, (now - last) / 1e6); last = now; }
        dw.join();
        const double worst = std::max(ns, ds);
        std::ostringstream ms; ms << std::fixed << std::setprecision(2) << "nest10=" << ns << "ms, asyncDXF=" << ds << "ms";
        addCheck("3.4", d3, "异步DXF导入与10套排料主线程卡顿 (<16ms)", worst < 16.0 ? 0.35 : 0.15, 0.35, worst < 16.0, ms.str());
    }

    mainWin.loadSamplePattern(1); QApplication::processEvents();

    // =========================================================================
    // DIM 4: STABILITY & FAULT TOLERANCE (1.50 pts)
    // =========================================================================
    const std::string d4 = "Dim 4 Stability & Fault Tolerance";
    {
        int pc = 0; std::string failed;
        for (const auto& n : suiteNames) { if (suiteResults[n].finished && suiteResults[n].exitCode == 0) ++pc; else failed += toStd(n) + " "; }
        addCheck("4.1", d4, "全部 CTest 测试套件 100% 通过", 0.40 * (static_cast<double>(pc) / suiteNames.size()), 0.40, pc == suiteNames.size(), std::to_string(pc) + "/" + std::to_string(suiteNames.size()) + " passed", failed);
    }
    {
        int sv = 0;
        for (int i = 0; i < 20; ++i) { try { (void)pds::io::DxfImporter::importString(makeFuzzDxf(i), "fuzz_" + std::to_string(i)); ++sv; } catch (...) {} }
        addCheck("4.2", d4, "20个异常/模糊DXF解析容错 (0崩溃)", 0.40 * (static_cast<double>(sv) / 20.0), 0.40, sv == 20, std::to_string(sv) + "/20 survived");
    }
    {
        pds::history::HistoryManager hm; hm.reset(pds::io::SamplePatterns::loadSample(1), "soak_r4");
        pds::tools::ToolManager tm(hm); tm.rebuildSpatialIndex();
        std::mt19937 rng(20261230); std::uniform_int_distribution<int> opD(0, 11); std::uniform_real_distribution<double> dl(-6.0, 6.0);
        int ok = 0; bool bad = false; const std::string sp = toStd(tempDir.path() + "/soak_r4.pdsx");
        for (int step = 0; step < 1000; ++step) {
            const int op = opD(rng);
            if (!hm.document().pieces.empty()) {
                const size_t pi = rng() % hm.document().pieces.size();
                const auto pid = hm.document().pieces[pi].id;
                tm.selection().clear(); tm.selection().pieceIds.insert(pid);
                if (!hm.document().pieces[pi].boundary.empty()) {
                    const size_t bi = rng() % hm.document().pieces[pi].boundary.size();
                    tm.selection().points.insert({pid, hm.document().pieces[pi].boundary[bi].id});
                    tm.selection().segments.insert({pid, static_cast<int>(bi)});
                }
            }
            if (op <= 1) hm.executeMutation("m", "mv", {}, [&](pds::geo::PatternDocument& d) {
                auto& p = d.pieces[rng() % d.pieces.size()]; p.boundary[0].pos.x += dl(rng); p.boundary[0].pos.y += dl(rng); pds::geo::rebuildSeamOutline(p); return true;
            });
            else if (op == 2) tm.applySeamAllowance(8.0 + (rng() % 10));
            else if (op == 3) tm.toggleCurveOnSelection();
            else if (op == 4) tm.rotateSelectedPieces(5.0);
            else if (op == 5) tm.toggleSewCutModeOnSelection();
            else if (op == 6 && hm.document().pieces.size() >= 2) {
                tm.setActiveTool(pds::tools::ToolId::WalkPiece);
                const auto b0 = pds::geo::pieceWorldBBox(hm.document().pieces[0]), b1 = pds::geo::pieceWorldBBox(hm.document().pieces[1]);
                tm.onMousePress({b0.maxX - 3, b0.center().y}, 15, false, false); tm.onMouseRelease({b0.maxX - 3, b0.center().y}, 15, false, false);
                tm.onMousePress({b1.minX + 3, b1.center().y}, 15, false, false); tm.onMouseRelease({b1.minX + 3, b1.center().y}, 15, false, false);
                tm.onMousePress({b1.minX + 3, b1.center().y + 30}, 15, false, false); tm.onMouseRelease({b1.minX + 3, b1.center().y + 30}, 15, false, false);
                tm.stepWalk(1); tm.toggleWalkDirection(); tm.finishWalkAndRestore(false);
            } else if (op == 7 && hm.canUndo()) hm.undo();
            else if (op == 8 && hm.canRedo()) hm.redo();
            else if (op == 9 && !hm.entries().empty()) hm.jumpTo(rng() % (hm.entries().size() + 1));
            else if (op == 10 && step % 50 == 10) {
                pds::history::HistoryManager rl;
                if (!pds::history::ProjectSerializer::savePdsx(sp, hm) || !pds::history::ProjectSerializer::loadPdsx(sp, rl).ok || rl.document().pieces.size() != hm.document().pieces.size()) bad = true;
            }
            for (const auto& p : hm.document().pieces) for (const auto& cp : p.boundary) if (!cp.pos.isFinite()) bad = true;
            if (bad) break;
            ++ok;
        }
        pds::history::HistoryManager fr;
        bool fOk = pds::history::ProjectSerializer::savePdsx(sp, hm) && pds::history::ProjectSerializer::loadPdsx(sp, fr).ok && fr.cursor() == hm.cursor();
        addCheck("4.3", d4, "1000步含F5/Click-to-Walk/Step随机压测", (ok == 1000 && !bad && fOk) ? 0.45 : 0.0, 0.45, ok == 1000 && !bad && fOk,
                 std::to_string(ok) + "/1000 steps, corrupt=" + (bad ? "YES" : "NO"));
    }
    {
        const std::string rp = toStd(tempDir.path() + "/crash_r4.pdsx");
        pds::history::AutosaveGuard g(rp);
        pds::history::HistoryManager src; src.reset(pds::io::SamplePatterns::loadSample(2), "s");
        const auto pid = src.document().pieces[0].id;
        src.executeMutation("m", "c", {pid}, [&](pds::geo::PatternDocument& d) {
            if (auto* p = d.findPiece(pid)) { p->boundary[0].pos.x += 25.0; pds::geo::rebuildSeamOutline(*p); return true; }
            return false;
        });
        pds::history::HistoryManager dst;
        bool ok = g.saveSnapshot(src, "{}") && g.hasRecoveryFile() && g.recover(dst).ok && dst.cursor() == src.cursor();
        g.clearRecovery(); ok = ok && !g.hasRecoveryFile();
        addCheck("4.4", d4, "Autosave 崩溃恢复保存/检测/还原/清理", ok ? 0.25 : 0.0, 0.25, ok, ok ? "OK" : "FAIL");
    }

    // =========================================================================
    // DIM 5: UI, USABILITY & DEPLOYMENT (1.50 pts)
    // =========================================================================
    const std::string d5 = "Dim 5 UI, Usability & Deployment";
    {
        int okS = 0; std::ostringstream ms;
        auto chk = [&](const char* lbl, bool ran, const QString& p) {
            int w = 0, h = 0, c = 0; if (ran && imageLooksRendered(p, w, h, c)) ++okS;
            ms << lbl << "=" << w << "x" << h << "(" << c << "c) ";
        };
        chk("autocadCatia", mainShotOk, mainPng);
        chk("r7Drawer", r7DrawerShotOk, r7DrawerPng);
        chk("f5", f5ShotOk, f5Png);
        chk("zoom", zoomShotOk, zoomPng);
        chk("intF5", intF5ShotOk, internalF5Png);
        chk("walk", walkShotOk, walkPng);
        chk("ctrlW", ctrlWShotOk, ctrlWPng);
        chk("bizDiff", bizDiffShotOk, bizDiffPng);
        addCheck("5.1", d5, "8张Round 7 AutoCAD暗色+单行栏+悬浮树实机截图", 0.45 * (static_cast<double>(okS) / 8.0), 0.45, okS == 8, ms.str(), "Pending read_file inspection");
    }
    {
        // Round 7 UI invariants: single #UnifiedTitleBar, frameless, floating #CatiaSpecTreeOverlay, collapsed right drawer, dark tooltip pixel lum < 75!
        const bool framelessOk = (mainWin.windowFlags() & Qt::FramelessWindowHint) != 0;
        const bool unifiedOk = (mainWin.findChild<QWidget*>("UnifiedTitleBar") != nullptr) &&
                               (mainWin.findChild<QWidget*>("QatBar") == nullptr);
        const auto* specTree = mainWin.findChild<QWidget*>("CatiaSpecTreeOverlay");
        const bool floatTreeOk = (specTree != nullptr) && (mainWin.findChildren<QDockWidget*>().isEmpty());
        const bool drawerDefaultCollapsed = !mainWin.isRightDrawerExpanded();
        mainWin.setRightDrawerExpanded(true, 1, false);
        QApplication::processEvents();
        const bool drawerExpandedOk = mainWin.isRightDrawerExpanded();
        mainWin.setRightDrawerExpanded(false, -1, false);
        QApplication::processEvents();

        // Real dark tooltip rendering check (center pixel luminance < 75)
        const bool tipDarkFlag = pds::guide::RichTooltipManager::instance().isDarkTheme();
        double tipLum = 255.0;
        if (QAbstractButton* sampleBtn = mainWin.findChild<QAbstractButton*>()) {
            pds::guide::RichTooltipManager::instance().showTooltipFor(sampleBtn, "toggle_internal_seam_f5");
            QElapsedTimer t; t.start();
            while (t.elapsed() < 220) QApplication::processEvents();
            if (QWidget* pop = pds::guide::RichTooltipManager::instance().popupWidget()) {
                QImage pi = pop->grab().toImage();
                if (!pi.isNull()) {
                    const QRgb c = pi.pixel(pi.width() / 2, pi.height() / 2);
                    tipLum = 0.2126 * qRed(c) + 0.7152 * qGreen(c) + 0.0722 * qBlue(c);
                }
            }
            pds::guide::RichTooltipManager::instance().hideTooltip();
        }
        const bool r7InvOk = framelessOk && unifiedOk && floatTreeOk && drawerDefaultCollapsed && drawerExpandedOk && tipDarkFlag && tipLum < 75.0;

        std::vector<std::string> missingMain;
        bool ma = pds::guide::RichTooltipManager::auditWidgetTree(&mainWin, missingMain);
        bool ua = suiteResults["test_ui_audit"].finished && suiteResults["test_ui_audit"].exitCode == 0;
        pds::guide::NoviceGuideDialog guide(&mainWin);
        pds::guide::OnboardingTourDialog tour(&mainWin);
        const auto samples = pds::io::SamplePatterns::listSamples();
        int vs = 0; for (int i = 0; i < static_cast<int>(samples.size()); ++i) if (!pds::io::SamplePatterns::loadSample(i).pieces.empty()) ++vs;
        const size_t hc = pds::guide::ToolHelpRegistry::instance().allItems().size();
        double s = (r7InvOk ? 0.15 : 0.0) + (ma && missingMain.empty() && ua ? 0.12 : 0.0) +
                   (guide.chapterCount() >= 8 ? 0.06 : 0.0) + (tour.stepCount() == 5 ? 0.04 : 0.0) +
                   (vs >= 3 ? 0.04 : 0.0) + (hc >= 190 ? 0.04 : 0.0);
        std::ostringstream ms;
        ms << std::fixed << std::setprecision(1)
           << "unified=" << (unifiedOk ? "OK" : "FAIL") << ", floatTree=" << (floatTreeOk ? "OK" : "FAIL")
           << ", drawer=" << (drawerDefaultCollapsed && drawerExpandedOk ? "OK" : "FAIL")
           << ", tipLum=" << tipLum << ", missing=" << missingMain.size() << ", helpItems=" << hc;
        addCheck("5.2", d5, "R7单行栏/悬浮树/折叠抽屉/暗色提示 + 100%富提示覆盖", s, 0.45,
                 r7InvOk && ma && missingMain.empty() && ua && guide.chapterCount() >= 8 && tour.stepCount() == 5 && vs >= 3 && hc >= 190,
                 ms.str());
    }
    {
        const QStringList dlls = {"pds_geo.dll", "pds_history.dll", "pds_io.dll", "pds_nesting.dll", "pds_tools.dll", "pds_guide.dll", "pds_ui.dll"};
        const QString dumpbin = findDumpbinPath();
        std::map<std::string, std::vector<std::string>> adj;
        std::set<std::string> qtViol;
        int chkD = 0;
        for (const auto& dll : dlls) {
            const QString dp = binDir + "/" + dll;
            if (!QFileInfo::exists(dp)) continue;
            auto r = runProcess(dumpbin, {"/dependents", dp}, nullptr, 30000);
            if (!r.finished || r.exitCode != 0) continue;
            ++chkD;
            std::string k = toStd(dll); std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const auto deps = parseDumpbinDependents(r.stdoutText);
            adj[k] = deps;
            if (k == "pds_geo.dll" || k == "pds_io.dll" || k == "pds_nesting.dll")
                for (const auto& d : deps) if (d.rfind("qt", 0) == 0) qtViol.insert(k + "->" + d);
        }
        std::map<std::string, int> col; std::string cyc; bool hasCyc = false;
        for (const auto& kv : adj) if (col[kv.first] == 0 && hasCycleDFS(kv.first, adj, col, cyc)) { hasCyc = true; break; }
        extraLog << "=== dumpbin DAG ===\n";
        for (const auto& kv : adj) {
            extraLog << kv.first << " : ";
            for (const auto& d : kv.second) if (d.rfind("pds_", 0) == 0 || d.rfind("qt", 0) == 0) extraLog << d << " ";
            extraLog << "\n";
        }
        int distDlls = 0; for (const auto& dll : dlls) if (QFileInfo::exists(distDir + "/" + dll)) ++distDlls;
        int smokeExit = -1; bool smokeOk = false;
        if (QFileInfo::exists(distDir + "/PatternStudio.exe") && distDlls == 7) {
            QProcessEnvironment clean; clean.insert("PATH", "C:\\Windows\\System32;C:\\Windows");
            clean.insert("SystemRoot", "C:\\Windows"); clean.insert("WINDIR", "C:\\Windows");
            clean.insert("TEMP", tempDir.path()); clean.insert("TMP", tempDir.path());
            auto r = runProcess(distDir + "/PatternStudio.exe", {"--smoke-test"}, &clean, 30000, distDir);
            smokeExit = r.exitCode; smokeOk = r.finished && smokeExit == 0;
        }
        double s = (chkD == 7 && !hasCyc ? 0.15 : 0.0) + (chkD == 7 && qtViol.empty() ? 0.15 : 0.0) + (distDlls == 7 && smokeOk ? 0.30 : 0.0);
        addCheck("5.3", d5, "7个DLL无环DAG + 核心零Qt + 剥离PATH便携启动", s, 0.60,
                 chkD == 7 && !hasCyc && qtViol.empty() && distDlls == 7 && smokeOk,
                 "dag=" + std::string(!hasCyc ? "ACYCLIC" : "CYCLE") + ", coreQt=" + std::to_string(qtViol.size()) +
                 ", dist=" + toStd(QFileInfo(distDir).fileName()) + "(" + std::to_string(distDlls) + "/7), smokeExit=" + std::to_string(smokeExit));
    }

    mainWin.close();
    double total = 0.0, maxTotal = 0.0;
    for (const auto& c : checks) { total += c.score; maxTotal += c.maxScore; }
    writeMarkdownReport(reportPath, checks, screenshotDir, extraLog.str());
    std::cout << "\n======================================================\n";
    std::cout << "TOTAL REAL SCORE (R7 v6): " << std::fixed << std::setprecision(2) << total << " / " << maxTotal << "\n";
    std::cout << "REPORT: " << toStd(reportPath) << "\n";
    std::cout << "Screenshot: " << toStd(mainPng) << " | R7 unified header, floating tree, collapsed drawer, dark tooltip\n";
    std::cout << "Screenshot: " << toStd(r7DrawerPng) << " | R7 expanded right history drawer and animated QMenu\n";
    std::cout << "Screenshot: " << toStd(internalF5Png) << " | Internal closed-shape F5 seam compare\n";
    std::cout << "Screenshot: " << toStd(f5Png) << " | F5 inner seam\n";
    std::cout << "Screenshot: " << toStd(zoomPng) << " | Seam zoom compare\n";
    std::cout << "Screenshot: " << toStd(walkPng) << " | Walk mode\n";
    std::cout << "Screenshot: " << toStd(ctrlWPng) << " | Ctrl+W WalkOptionsDialog\n";
    std::cout << "Screenshot: " << toStd(bizDiffPng) << " | 14-stage business diff\n";
    std::cout << "======================================================\n";
    return (total >= 9.90) ? 0 : 1;
    } catch (const std::exception& ex) { std::cerr << "[EXCEPTION] " << ex.what() << "\n"; return 98; }
    catch (...) { std::cerr << "[EXCEPTION] unknown\n"; return 97; }
}
