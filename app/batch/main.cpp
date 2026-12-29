#include "pds_batch/batch_engine.hpp"
#include "pds_history/history_manager.hpp"

#include <QCoreApplication>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

std::filesystem::path utf8ToPath(const std::string& utf8) {
    return std::filesystem::path(reinterpret_cast<const char8_t*>(utf8.c_str()));
}

bool writeTextFile(const std::string& path, const std::string& content, std::string& err) {
    const auto p = utf8ToPath(path);
    std::error_code ec;
    if (p.has_parent_path() && !p.parent_path().empty()) {
        std::filesystem::create_directories(p.parent_path(), ec);
    }
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        err = "Cannot open output file for writing: " + path;
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    ofs.flush();
    if (!ofs.good()) {
        err = "Failed writing output file: " + path;
        return false;
    }
    return true;
}

void printHelp() {
    std::cout
        << "PatternStudioBatch - Headless Industrial Pattern Batch CLI (.btf)\n"
        << "\n"
        << "Usage:\n"
        << "  PatternStudioBatch --script <file.btf> [options]\n"
        << "\n"
        << "Options:\n"
        << "  --script <file.btf>       Input .btf batch script file\n"
        << "  --dry-run                 Validate script syntax and arguments without executing\n"
        << "  --log <out.txt>           Write structured execution log report to text file\n"
        << "  --json-report <out.json>  Write structured JSON execution report to file\n"
        << "  --help, -h                Show this help message\n"
        << "\n"
        << "Supported .btf Commands (case-insensitive, ';' or '#' comments):\n"
        << "  OPEN <file>                                  Open .pdsx / .pds / .dxf\n"
        << "  LOAD_SAMPLE <0|1|2>                          Load built-in sample style\n"
        << "  SAVE <file>                                  Save .pdsx / .pds project\n"
        << "  IMPORT_DXF <file>                            Import DXF pattern\n"
        << "  EXPORT_DXF <file> [AAMA|AUTOCAD]             Export DXF pattern\n"
        << "  EXPORT_PLT <file>                            Export HPGL .plt plotter file\n"
        << "  EXPORT_SVG <file> [TECHPACK]                 Export vector SVG or tech pack SVG\n"
        << "  EXPORT_PDF <file> [TECHPACK|1TO1|FIT]        Export pure-vector PDF 1.4\n"
        << "  EXPORT_CSV <file> [FULL|BOM|POM]             Export UTF-8 BOM Excel CSV report\n"
        << "  SET_SEAM <widthMm> [pieceName|*]             Set seam allowance width\n"
        << "  SET_CORNER <typeName> [pieceName|*]          Set seam corner type (13 types)\n"
        << "  REMOVE_SEAM [pieceName|*]                    Remove seam allowance\n"
        << "  SWAP_SEW_CUT [pieceName|*]                   Swap sew and cut lines\n"
        << "  SCALE <scaleX%> <scaleY%> [pieceName|*]      Scale pieces / apply shrinkage\n"
        << "  CLEANUP_POINTS <tolMm>                       Clean redundant collinear points\n"
        << "  ARRANGE_WORKSPACE [gapMm]                    Auto-arrange workspace layout\n"
        << "  SOLVE_CONSTRAINTS                            Solve cross-piece constraints\n"
        << "  RECOMPUTE_POM                                Recompute single-size POM table\n"
        << "  NEST <fabricWidthMm> <sets> <outputDir>      Run skyline nesting and export\n"
        << "  VERIFY_NAMES                                 Audit piece names for empty/duplicates\n"
        << "  ECHO <msg>                                   Log message to batch output\n";
}

} // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("PatternStudioBatch");
    QCoreApplication::setOrganizationName("PatternStudio");

    std::string scriptPath;
    std::string logOutPath;
    std::string jsonOutPath;
    bool dryRun = false;
    bool showHelp = false;

    const QStringList args = QCoreApplication::arguments();
    for (int i = 1; i < args.size(); ++i) {
        const std::string a = args[i].toUtf8().toStdString();
        if (a == "--help" || a == "-h") {
            showHelp = true;
        } else if (a == "--dry-run") {
            dryRun = true;
        } else if (a == "--script") {
            if (i + 1 >= args.size()) {
                std::cerr << "[ERROR] --script requires a file path argument.\n";
                return 2;
            }
            scriptPath = args[++i].toUtf8().toStdString();
        } else if (a == "--log") {
            if (i + 1 >= args.size()) {
                std::cerr << "[ERROR] --log requires an output file path argument.\n";
                return 2;
            }
            logOutPath = args[++i].toUtf8().toStdString();
        } else if (a == "--json-report") {
            if (i + 1 >= args.size()) {
                std::cerr << "[ERROR] --json-report requires an output file path argument.\n";
                return 2;
            }
            jsonOutPath = args[++i].toUtf8().toStdString();
        } else if (!a.empty() && a[0] != '-' && scriptPath.empty()) {
            scriptPath = a;
        } else {
            std::cerr << "[ERROR] Unknown argument: " << a << "\n";
            return 2;
        }
    }

    if (showHelp || scriptPath.empty()) {
        printHelp();
        return showHelp ? 0 : 2;
    }

    pds::batch::BatchEngine engine;
    std::string loadErr;
    if (!engine.loadScriptFile(scriptPath, &loadErr)) {
        std::cerr << "[ERROR] " << loadErr << "\n";
        return 1;
    }

    pds::batch::BatchRunResult res;
    if (dryRun) {
        res = engine.dryRun();
    } else {
        pds::history::HistoryManager history;
        res = engine.runAll(history);
    }

    // Build formatted reports using the result
    std::string logReport;
    std::string jsonReport;
    if (dryRun) {
        // Mirror BatchEngine report format for dry-run
        std::ostringstream lo;
        lo << "=== PatternStudio Batch Dry-Run Report ===\n";
        lo << "Status: " << (res.ok ? "VALID" : "INVALID")
           << " | Lines: " << res.totalLines << "\n";
        lo << "------------------------------------------\n";
        for (const auto& l : res.logs) {
            lo << "[Line " << l.lineNo << "] [" << (l.ok ? "OK" : "ERR") << "] "
               << l.command << " - " << l.message << "\n";
        }
        logReport = lo.str();

        std::ostringstream jo;
        jo << "{\n"
           << "  \"dryRun\": true,\n"
           << "  \"ok\": " << (res.ok ? "true" : "false") << ",\n"
           << "  \"totalLines\": " << res.totalLines << ",\n"
           << "  \"logs\": [\n";
        for (size_t i = 0; i < res.logs.size(); ++i) {
            const auto& l = res.logs[i];
            auto esc = [](const std::string& s) {
                std::string o;
                for (char c : s) {
                    if (c == '\"') o += "\\\"";
                    else if (c == '\\') o += "\\\\";
                    else if (c == '\n') o += "\\n";
                    else if (c == '\r') o += "\\r";
                    else o.push_back(c);
                }
                return o;
            };
            jo << "    {\"lineNo\": " << l.lineNo
               << ", \"command\": \"" << esc(l.command) << "\""
               << ", \"ok\": " << (l.ok ? "true" : "false")
               << ", \"message\": \"" << esc(l.message) << "\"}"
               << (i + 1 < res.logs.size() ? "," : "") << "\n";
        }
        jo << "  ]\n}\n";
        jsonReport = jo.str();
    } else {
        logReport = engine.formatLogReport();
        jsonReport = engine.formatJsonReport();
    }

    std::cout << logReport;

    if (!logOutPath.empty()) {
        std::string writeErr;
        if (!writeTextFile(logOutPath, logReport, writeErr)) {
            std::cerr << "[ERROR] " << writeErr << "\n";
            return 1;
        }
    }

    if (!jsonOutPath.empty()) {
        std::string writeErr;
        if (!writeTextFile(jsonOutPath, jsonReport, writeErr)) {
            std::cerr << "[ERROR] " << writeErr << "\n";
            return 1;
        }
    }

    return res.ok ? 0 : 1;
}
