#include "pds_batch/batch_engine.hpp"

#include "pds_geo/geo_constraints.hpp"
#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_workspace.hpp"
#include "pds_history/project_serializer.hpp"
#include "pds_io/csv_report_exporter.hpp"
#include "pds_io/dxf_exporter.hpp"
#include "pds_io/dxf_importer.hpp"
#include "pds_io/pdf_exporter.hpp"
#include "pds_io/plt_exporter.hpp"
#include "pds_io/sample_patterns.hpp"
#include "pds_io/svg_exporter.hpp"
#include "pds_nesting/nesting_engine.hpp"
#include "pds_nesting/nesting_exporter.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace pds::batch {

namespace {

using namespace pds::geo;
using namespace pds::io;
using namespace pds::history;
using namespace pds::nesting;

std::filesystem::path utf8ToFsPath(const std::string& utf8) {
    return std::filesystem::path(reinterpret_cast<const char8_t*>(utf8.c_str()));
}

std::string fsPathToUtf8(const std::filesystem::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string toUpperAscii(std::string s) {
    for (char& c : s) {
        if (static_cast<unsigned char>(c) < 128) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
    }
    return s;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (static_cast<unsigned char>(c) < 128) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return s;
}

bool parseDoubleArg(const std::string& s, double& out) {
    const std::string t = trim(s);
    if (t.empty()) return false;
    char* end = nullptr;
    double v = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || *end != '\0' || !std::isfinite(v)) return false;
    out = v;
    return true;
}

bool parseIntArg(const std::string& s, int& out) {
    const std::string t = trim(s);
    if (t.empty()) return false;
    char* end = nullptr;
    long v = std::strtol(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0') return false;
    out = static_cast<int>(v);
    return true;
}

// Tokenize a .btf line supporting "quoted paths", 'single quotes', and inline ; / # comments
bool tokenizeLine(const std::string& raw, std::vector<std::string>& outTokens, std::string& outErr) {
    outTokens.clear();
    const size_t n = raw.size();
    size_t i = 0;
    while (i < n) {
        while (i < n && std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
        if (i >= n) break;
        if (raw[i] == ';' || raw[i] == '#') break;
        if (raw[i] == '/' && i + 1 < n && raw[i + 1] == '/') break;

        if (raw[i] == '\"' || raw[i] == '\'') {
            char q = raw[i++];
            std::string tok;
            bool closed = false;
            while (i < n) {
                if (raw[i] == '\\' && i + 1 < n && (raw[i + 1] == q || raw[i + 1] == '\\')) {
                    tok.push_back(raw[i + 1]);
                    i += 2;
                } else if (raw[i] == q) {
                    ++i;
                    closed = true;
                    break;
                } else {
                    tok.push_back(raw[i++]);
                }
            }
            if (!closed) {
                outErr = "Unterminated quoted argument";
                return false;
            }
            outTokens.push_back(std::move(tok));
        } else {
            size_t start = i;
            while (i < n && !std::isspace(static_cast<unsigned char>(raw[i])) &&
                   raw[i] != ';' && raw[i] != '#') {
                ++i;
            }
            outTokens.push_back(raw.substr(start, i - start));
        }
    }
    return true;
}

bool parseCornerTypeArg(const std::string& raw, CornerType& outType) {
    int num = -1;
    if (parseIntArg(raw, num) && num >= 0 && num <= 12) {
        outType = static_cast<CornerType>(num);
        return true;
    }
    std::string key;
    for (char c : raw) {
        if (c == '_' || c == '-' || c == ' ') continue;
        key.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    if (key == "MITER")         { outType = CornerType::Miter; return true; }
    if (key == "STEP")          { outType = CornerType::Step; return true; }
    if (key == "SQUARE" || key == "BEVEL") { outType = CornerType::Square; return true; }
    if (key == "NOTCHEXTEND")   { outType = CornerType::NotchExtend; return true; }
    if (key == "DOUBLEMITER")   { outType = CornerType::DoubleMiter; return true; }
    if (key == "FOLDEDHEM")     { outType = CornerType::FoldedHem; return true; }
    if (key == "MIRRORCORNER" || key == "MIRROR") { outType = CornerType::MirrorCorner; return true; }
    if (key == "CUTSEAMANGLE")  { outType = CornerType::CutSeamAngle; return true; }
    if (key == "SLANTED")       { outType = CornerType::Slanted; return true; }
    if (key == "TURNEDBACK")    { outType = CornerType::TurnedBack; return true; }
    if (key == "ENVELOPE")      { outType = CornerType::Envelope; return true; }
    if (key == "MITREDNOTCH")   { outType = CornerType::MitredNotch; return true; }
    if (key == "CHAMFERBEVEL" || key == "CHAMFER") { outType = CornerType::ChamferBevel; return true; }
    return false;
}

bool matchesPieceFilter(const Piece& p, const std::string& filter) {
    if (filter.empty() || filter == "*" || toUpperAscii(filter) == "ALL") return true;
    return p.name == filter || (!p.code.empty() && p.code == filter);
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

} // namespace

bool BatchEngine::loadScriptFile(const std::string& path, std::string* err) {
    if (path.empty()) {
        if (err) *err = "Empty script path";
        return false;
    }
    const auto fsPath = utf8ToFsPath(path);
    std::error_code ec;
    if (!std::filesystem::exists(fsPath, ec) || ec) {
        if (err) *err = "Batch script file does not exist: " + path;
        return false;
    }
    std::ifstream ifs(fsPath, std::ios::binary);
    if (!ifs) {
        if (err) *err = "Failed to open batch script file: " + path;
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    std::string text = oss.str();
    // Strip UTF-8 BOM if present
    if (text.size() >= 3 && static_cast<uint8_t>(text[0]) == 0xEF &&
        static_cast<uint8_t>(text[1]) == 0xBB && static_cast<uint8_t>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    const std::string parentDir = fsPath.has_parent_path() ? fsPathToUtf8(fsPath.parent_path()) : "";
    loadScriptText(text, parentDir);
    return true;
}

void BatchEngine::loadScriptText(const std::string& text, const std::string& baseDir) {
    lines_.clear();
    baseDir_ = baseDir;
    reset();

    std::istringstream iss(text);
    std::string raw;
    int lineNo = 0;
    while (std::getline(iss, raw)) {
        ++lineNo;
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        const std::string t = trim(raw);
        if (t.empty()) continue;
        if (t[0] == ';' || t[0] == '#') continue;
        if (t.size() >= 2 && t[0] == '/' && t[1] == '/') continue;
        lines_.push_back({lineNo, t});
    }
    result_.totalLines = static_cast<int>(lines_.size());
}

void BatchEngine::reset() {
    result_ = {};
    result_.totalLines = static_cast<int>(lines_.size());
}

std::string BatchEngine::resolvePath(const std::string& rawPath) const {
    if (rawPath.empty()) return {};
    auto p = utf8ToFsPath(rawPath);
    if (p.is_absolute() || baseDir_.empty()) {
        return fsPathToUtf8(p.lexically_normal());
    }
    auto combined = utf8ToFsPath(baseDir_) / p;
    return fsPathToUtf8(combined.lexically_normal());
}

BatchRunResult BatchEngine::runAll(HistoryManager& history, std::atomic<bool>* stopFlag) {
    reset();
    return executeFrom(0, history, stopFlag);
}

BatchRunResult BatchEngine::continueRun(HistoryManager& history,
                                        bool skipFailedLine,
                                        std::atomic<bool>* stopFlag) {
    size_t startIdx = static_cast<size_t>(std::max(0, result_.currentLine));
    if (skipFailedLine && startIdx < lines_.size()) {
        ++startIdx;
    }
    result_.stopped = false;
    return executeFrom(startIdx, history, stopFlag);
}

BatchRunResult BatchEngine::executeFrom(size_t startIdx,
                                        HistoryManager& history,
                                        std::atomic<bool>* stopFlag) {
    result_.totalLines = static_cast<int>(lines_.size());
    result_.stopped = false;

    if (lines_.empty()) {
        result_.ok = true;
        result_.currentLine = 0;
        return result_;
    }

    for (size_t i = startIdx; i < lines_.size(); ++i) {
        result_.currentLine = static_cast<int>(i);
        if (stopFlag && stopFlag->load()) {
            result_.stopped = true;
            result_.ok = false;
            result_.logs.push_back({lines_[i].lineNo, "STOP", false, "Execution paused by stopFlag before line"});
            return result_;
        }

        std::string cmdName;
        std::string msg;
        const bool ok = executeLine(lines_[i], history, stopFlag, cmdName, msg);
        result_.logs.push_back({lines_[i].lineNo, cmdName, ok, msg});
        if (!ok) {
            result_.ok = false;
            if (stopFlag && stopFlag->load()) {
                result_.stopped = true;
            }
            return result_;
        }
    }

    result_.currentLine = static_cast<int>(lines_.size());
    result_.ok = true;
    return result_;
}

BatchRunResult BatchEngine::dryRun() const {
    BatchRunResult res;
    res.totalLines = static_cast<int>(lines_.size());
    res.ok = true;
    for (size_t i = 0; i < lines_.size(); ++i) {
        res.currentLine = static_cast<int>(i);
        std::string cmdName;
        std::string msg;
        const bool ok = validateLine(lines_[i], cmdName, msg);
        res.logs.push_back({lines_[i].lineNo, cmdName, ok, msg});
        if (!ok) {
            res.ok = false;
        }
    }
    if (res.ok) res.currentLine = static_cast<int>(lines_.size());
    return res;
}

bool BatchEngine::validateLine(const ScriptLine& line, std::string& outCmd, std::string& outMsg) const {
    // Handle ECHO before tokenization so arbitrary punctuation/text is preserved
    const std::string trimmed = trim(line.rawText);
    if (trimmed.size() >= 4 && toUpperAscii(trimmed.substr(0, 4)) == "ECHO" &&
        (trimmed.size() == 4 || std::isspace(static_cast<unsigned char>(trimmed[4])))) {
        outCmd = "ECHO";
        outMsg = "[dry-run] OK: " + trim(trimmed.substr(4));
        return true;
    }

    std::vector<std::string> tok;
    std::string tokErr;
    if (!tokenizeLine(trimmed, tok, tokErr)) {
        outCmd = "SYNTAX";
        outMsg = tokErr;
        return false;
    }
    if (tok.empty()) {
        outCmd = "NOP";
        outMsg = "Empty";
        return true;
    }

    outCmd = toUpperAscii(tok[0]);
    const size_t argc = tok.size();

    auto needMin = [&](size_t m, const char* usage) -> bool {
        if (argc < m) {
            outMsg = std::string("Missing argument(s). Usage: ") + usage;
            return false;
        }
        return true;
    };

    if (outCmd == "OPEN" || outCmd == "SAVE" || outCmd == "IMPORT_DXF" || outCmd == "EXPORT_PLT") {
        if (!needMin(2, (outCmd + " <file>").c_str())) return false;
        outMsg = "[dry-run] OK -> " + resolvePath(tok[1]);
        return true;
    }
    if (outCmd == "LOAD_SAMPLE") {
        if (!needMin(2, "LOAD_SAMPLE <0|1|2>")) return false;
        int idx = -1;
        if (!parseIntArg(tok[1], idx) || idx < 0 || idx > 2) {
            outMsg = "Sample index must be 0, 1, or 2";
            return false;
        }
        outMsg = "[dry-run] OK (sample #" + std::to_string(idx) + ")";
        return true;
    }
    if (outCmd == "EXPORT_DXF") {
        if (!needMin(2, "EXPORT_DXF <file> [AAMA|AUTOCAD]")) return false;
        if (argc >= 3) {
            std::string fmt = toUpperAscii(tok[2]);
            if (fmt != "AAMA" && fmt != "AUTOCAD") {
                outMsg = "Unknown DXF format: " + tok[2] + " (expected AAMA or AUTOCAD)";
                return false;
            }
        }
        outMsg = "[dry-run] OK -> " + resolvePath(tok[1]);
        return true;
    }
    if (outCmd == "EXPORT_SVG") {
        if (!needMin(2, "EXPORT_SVG <file> [TECHPACK]")) return false;
        outMsg = "[dry-run] OK -> " + resolvePath(tok[1]);
        return true;
    }
    if (outCmd == "EXPORT_PDF") {
        if (!needMin(2, "EXPORT_PDF <file> [TECHPACK|1TO1|FIT]")) return false;
        if (argc >= 3) {
            std::string mode = toUpperAscii(tok[2]);
            if (mode != "TECHPACK" && mode != "1TO1" && mode != "FIT") {
                outMsg = "Unknown PDF mode: " + tok[2] + " (expected TECHPACK, 1TO1, or FIT)";
                return false;
            }
        }
        outMsg = "[dry-run] OK -> " + resolvePath(tok[1]);
        return true;
    }
    if (outCmd == "EXPORT_CSV") {
        if (!needMin(2, "EXPORT_CSV <file> [FULL|BOM|POM]")) return false;
        if (argc >= 3) {
            std::string mode = toUpperAscii(tok[2]);
            if (mode != "FULL" && mode != "BOM" && mode != "POM") {
                outMsg = "Unknown CSV mode: " + tok[2] + " (expected FULL, BOM, or POM)";
                return false;
            }
        }
        outMsg = "[dry-run] OK -> " + resolvePath(tok[1]);
        return true;
    }
    if (outCmd == "SET_SEAM") {
        if (!needMin(2, "SET_SEAM <widthMm> [pieceName|*]")) return false;
        double w = 0.0;
        if (!parseDoubleArg(tok[1], w) || w < 0.0 || w > 200.0) {
            outMsg = "Invalid seam width (expected 0..200 mm)";
            return false;
        }
        outMsg = "[dry-run] OK (seam=" + tok[1] + "mm)";
        return true;
    }
    if (outCmd == "SET_CORNER") {
        if (!needMin(2, "SET_CORNER <typeName> [pieceName|*]")) return false;
        CornerType ct = CornerType::Miter;
        if (!parseCornerTypeArg(tok[1], ct)) {
            outMsg = "Unknown corner type: " + tok[1];
            return false;
        }
        outMsg = "[dry-run] OK (corner=" + tok[1] + ")";
        return true;
    }
    if (outCmd == "REMOVE_SEAM" || outCmd == "SWAP_SEW_CUT" ||
        outCmd == "SOLVE_CONSTRAINTS" || outCmd == "RECOMPUTE_POM" || outCmd == "VERIFY_NAMES") {
        outMsg = "[dry-run] OK";
        return true;
    }
    if (outCmd == "SCALE") {
        if (!needMin(3, "SCALE <scaleX%> <scaleY%> [pieceName|*]")) return false;
        double sx = 0.0, sy = 0.0;
        if (!parseDoubleArg(tok[1], sx) || !parseDoubleArg(tok[2], sy) || sx <= 1.0 || sy <= 1.0 || sx > 500.0 || sy > 500.0) {
            outMsg = "Invalid scale percentages (expected 1..500%)";
            return false;
        }
        outMsg = "[dry-run] OK (" + tok[1] + "% x " + tok[2] + "%)";
        return true;
    }
    if (outCmd == "CLEANUP_POINTS") {
        if (!needMin(2, "CLEANUP_POINTS <tolMm>")) return false;
        double tol = 0.0;
        if (!parseDoubleArg(tok[1], tol) || tol <= 0.0) {
            outMsg = "Invalid tolerance (expected > 0 mm)";
            return false;
        }
        outMsg = "[dry-run] OK (tol=" + tok[1] + "mm)";
        return true;
    }
    if (outCmd == "ARRANGE_WORKSPACE") {
        if (argc >= 2) {
            double gap = 0.0;
            if (!parseDoubleArg(tok[1], gap) || gap < 0.0) {
                outMsg = "Invalid gap (expected >= 0 mm)";
                return false;
            }
        }
        outMsg = "[dry-run] OK";
        return true;
    }
    if (outCmd == "NEST") {
        if (!needMin(4, "NEST <fabricWidthMm> <sets> <outputDir>")) return false;
        double fw = 0.0;
        int sets = 0;
        if (!parseDoubleArg(tok[1], fw) || fw < 50.0) {
            outMsg = "Invalid fabric width (expected >= 50 mm)";
            return false;
        }
        if (!parseIntArg(tok[2], sets) || sets < 1) {
            outMsg = "Invalid sets count (expected >= 1)";
            return false;
        }
        outMsg = "[dry-run] OK -> " + resolvePath(tok[3]);
        return true;
    }

    outMsg = "Unknown batch command: " + outCmd;
    return false;
}

bool BatchEngine::executeLine(const ScriptLine& line,
                              HistoryManager& history,
                              std::atomic<bool>* stopFlag,
                              std::string& outCmd,
                              std::string& outMsg) const {
    const std::string trimmed = trim(line.rawText);

    // ECHO: preserve full message text verbatim
    if (trimmed.size() >= 4 && toUpperAscii(trimmed.substr(0, 4)) == "ECHO" &&
        (trimmed.size() == 4 || std::isspace(static_cast<unsigned char>(trimmed[4])))) {
        outCmd = "ECHO";
        outMsg = trim(trimmed.substr(4));
        return true;
    }

    std::vector<std::string> tok;
    std::string tokErr;
    if (!tokenizeLine(trimmed, tok, tokErr)) {
        outCmd = "SYNTAX";
        outMsg = tokErr;
        return false;
    }
    if (tok.empty()) {
        outCmd = "NOP";
        outMsg = "Skipped empty line";
        return true;
    }

    outCmd = toUpperAscii(tok[0]);
    const size_t argc = tok.size();

    // 1. OPEN <file>
    if (outCmd == "OPEN") {
        if (argc < 2) { outMsg = "Usage: OPEN <file>"; return false; }
        const std::string path = resolvePath(tok[1]);
        const std::string ext = toLowerAscii(utf8ToFsPath(path).extension().string());
        if (ext == ".dxf") {
            DxfImportResult imp = DxfImporter::importFile(path);
            if (!imp.ok) { outMsg = "OPEN DXF failed: " + imp.error; return false; }
            history.reset(imp.doc, "批处理打开 DXF");
            outMsg = "Opened DXF (" + std::to_string(imp.doc.pieces.size()) + " pieces): " + path;
            return true;
        }
        ProjectLoadResult res = ProjectSerializer::loadProjectAuto(path, history);
        if (!res.ok) {
            outMsg = "OPEN failed: " + res.error;
            return false;
        }
        outMsg = "Opened project (" + res.detectedFormat + ", "
               + std::to_string(history.document().pieces.size()) + " pieces): " + path;
        return true;
    }

    // 2. LOAD_SAMPLE <0|1|2>
    if (outCmd == "LOAD_SAMPLE") {
        if (argc < 2) { outMsg = "Usage: LOAD_SAMPLE <0|1|2>"; return false; }
        int idx = -1;
        if (!parseIntArg(tok[1], idx) || idx < 0 || idx > 2) {
            outMsg = "Invalid sample index (expected 0, 1, or 2): " + tok[1];
            return false;
        }
        PatternDocument doc = SamplePatterns::loadSample(idx);
        history.reset(doc, "批处理加载样例 #" + std::to_string(idx));
        outMsg = "Loaded sample #" + std::to_string(idx) + " (" + doc.styleName + ", "
               + std::to_string(doc.pieces.size()) + " pieces)";
        return true;
    }

    // 3. SAVE <file>
    if (outCmd == "SAVE") {
        if (argc < 2) { outMsg = "Usage: SAVE <file>"; return false; }
        const std::string path = resolvePath(tok[1]);
        std::string err;
        if (!ProjectSerializer::saveProject(path, history, "", &err)) {
            outMsg = "SAVE failed: " + err;
            return false;
        }
        outMsg = "Saved project: " + path;
        return true;
    }

    // 4. IMPORT_DXF <file>
    if (outCmd == "IMPORT_DXF") {
        if (argc < 2) { outMsg = "Usage: IMPORT_DXF <file>"; return false; }
        const std::string path = resolvePath(tok[1]);
        DxfImportResult imp = DxfImporter::importFile(path);
        if (!imp.ok) {
            outMsg = "IMPORT_DXF failed: " + imp.error;
            return false;
        }
        history.reset(imp.doc, "批处理导入 DXF");
        outMsg = "Imported DXF (" + std::to_string(imp.doc.pieces.size()) + " pieces, unit=" + imp.detectedUnit + "): " + path;
        return true;
    }

    // 5. EXPORT_DXF <file> [AAMA|AUTOCAD]
    if (outCmd == "EXPORT_DXF") {
        if (argc < 2) { outMsg = "Usage: EXPORT_DXF <file> [AAMA|AUTOCAD]"; return false; }
        const std::string path = resolvePath(tok[1]);
        DxfExportFormat fmt = DxfExportFormat::Aama;
        if (argc >= 3) {
            std::string f = toUpperAscii(tok[2]);
            if (f == "AUTOCAD") fmt = DxfExportFormat::GenericAutoCad;
            else if (f != "AAMA") {
                outMsg = "Unknown DXF format: " + tok[2];
                return false;
            }
        }
        std::string err;
        if (!DxfExporter::exportDocument(path, history.document(), fmt, &err)) {
            outMsg = "EXPORT_DXF failed: " + err;
            return false;
        }
        outMsg = "Exported DXF (" + std::string(fmt == DxfExportFormat::Aama ? "AAMA" : "AUTOCAD") + "): " + path;
        return true;
    }

    // 6. EXPORT_PLT <file>
    if (outCmd == "EXPORT_PLT") {
        if (argc < 2) { outMsg = "Usage: EXPORT_PLT <file>"; return false; }
        const std::string path = resolvePath(tok[1]);
        std::string err;
        if (!PltExporter::exportDocument(path, history.document(), {}, &err)) {
            outMsg = "EXPORT_PLT failed: " + err;
            return false;
        }
        outMsg = "Exported PLT: " + path;
        return true;
    }

    // 7. EXPORT_SVG <file> [TECHPACK]
    if (outCmd == "EXPORT_SVG") {
        if (argc < 2) { outMsg = "Usage: EXPORT_SVG <file> [TECHPACK]"; return false; }
        const std::string path = resolvePath(tok[1]);
        const bool techpack = (argc >= 3 && toUpperAscii(tok[2]) == "TECHPACK");
        std::string err;
        const bool ok = techpack
            ? SvgExporter::exportTechPackSvg(path, history.document(), {}, &err)
            : SvgExporter::exportDocument(path, history.document(), {}, &err);
        if (!ok) {
            outMsg = "EXPORT_SVG failed: " + err;
            return false;
        }
        outMsg = "Exported SVG" + std::string(techpack ? " (TECHPACK)" : "") + ": " + path;
        return true;
    }

    // 8. EXPORT_PDF <file> [TECHPACK|1TO1|FIT]
    if (outCmd == "EXPORT_PDF") {
        if (argc < 2) { outMsg = "Usage: EXPORT_PDF <file> [TECHPACK|1TO1|FIT]"; return false; }
        const std::string path = resolvePath(tok[1]);
        const std::string mode = (argc >= 3) ? toUpperAscii(tok[2]) : "TECHPACK";
        std::string err;
        bool ok = false;
        if (mode == "TECHPACK") {
            ok = PdfExporter::exportTechPackPdf(path, history.document(), {}, &err);
        } else if (mode == "1TO1" || mode == "FIT") {
            PdfPatternOptions opts;
            opts.trueScale1To1 = (mode == "1TO1");
            ok = PdfExporter::exportPatternPdf(path, history.document(), opts, &err);
        } else {
            outMsg = "Unknown EXPORT_PDF mode: " + mode;
            return false;
        }
        if (!ok) {
            outMsg = "EXPORT_PDF failed: " + err;
            return false;
        }
        outMsg = "Exported PDF (" + mode + "): " + path;
        return true;
    }

    // 9. EXPORT_CSV <file> [FULL|BOM|POM]
    if (outCmd == "EXPORT_CSV") {
        if (argc < 2) { outMsg = "Usage: EXPORT_CSV <file> [FULL|BOM|POM]"; return false; }
        const std::string path = resolvePath(tok[1]);
        const std::string mode = (argc >= 3) ? toUpperAscii(tok[2]) : "FULL";
        std::string err;
        bool ok = false;
        if (mode == "FULL") ok = CsvReportExporter::exportFullTechPackCsv(path, history.document(), &err);
        else if (mode == "BOM") ok = CsvReportExporter::exportBomCsv(path, history.document(), &err);
        else if (mode == "POM") ok = CsvReportExporter::exportPomCsv(path, history.document(), &err);
        else { outMsg = "Unknown EXPORT_CSV mode: " + mode; return false; }
        if (!ok) {
            outMsg = "EXPORT_CSV failed: " + err;
            return false;
        }
        outMsg = "Exported CSV (" + mode + "): " + path;
        return true;
    }

    // 10. SET_SEAM <widthMm> [pieceName|*]
    if (outCmd == "SET_SEAM") {
        if (argc < 2) { outMsg = "Usage: SET_SEAM <widthMm> [pieceName|*]"; return false; }
        double widthMm = 0.0;
        if (!parseDoubleArg(tok[1], widthMm) || widthMm < 0.0 || widthMm > 200.0) {
            outMsg = "Invalid seam width: " + tok[1];
            return false;
        }
        const std::string filter = (argc >= 3) ? tok[2] : "*";
        int count = 0;
        history.executeFullMutation("batch_set_seam", "批处理设置缝份", [&](PatternDocument& doc) {
            for (auto& p : doc.pieces) {
                if (!matchesPieceFilter(p, filter)) continue;
                setPieceSeam(p, widthMm);
                ++count;
            }
            return count > 0;
        });
        if (count == 0) {
            outMsg = "No pieces matched filter: " + filter;
            return false;
        }
        outMsg = "Set seam " + tok[1] + " mm on " + std::to_string(count) + " piece(s)";
        return true;
    }

    // 11. SET_CORNER <typeName> [pieceName|*]
    if (outCmd == "SET_CORNER") {
        if (argc < 2) { outMsg = "Usage: SET_CORNER <typeName> [pieceName|*]"; return false; }
        CornerType ct = CornerType::Miter;
        if (!parseCornerTypeArg(tok[1], ct)) {
            outMsg = "Unknown corner type: " + tok[1];
            return false;
        }
        const std::string filter = (argc >= 3) ? tok[2] : "*";
        int count = 0;
        history.executeFullMutation("batch_set_corner", "批处理设置缝角", [&](PatternDocument& doc) {
            for (auto& p : doc.pieces) {
                if (!matchesPieceFilter(p, filter)) continue;
                for (int i = 0; i < static_cast<int>(p.boundary.size()); ++i) {
                    setCornerType(p, i, ct);
                }
                rebuildSeamOutline(p);
                ++count;
            }
            return count > 0;
        });
        if (count == 0) {
            outMsg = "No pieces matched filter: " + filter;
            return false;
        }
        outMsg = "Set corner " + tok[1] + " (" + std::string(cornerTypeNameZh(ct)) + ") on " + std::to_string(count) + " piece(s)";
        return true;
    }

    // 12. REMOVE_SEAM [pieceName|*]
    if (outCmd == "REMOVE_SEAM") {
        const std::string filter = (argc >= 2) ? tok[1] : "*";
        int count = 0;
        history.executeFullMutation("batch_remove_seam", "批处理移除缝份", [&](PatternDocument& doc) {
            for (auto& p : doc.pieces) {
                if (!matchesPieceFilter(p, filter)) continue;
                removeSeam(p);
                ++count;
            }
            return count > 0;
        });
        if (count == 0) {
            outMsg = "No pieces matched filter: " + filter;
            return false;
        }
        outMsg = "Removed seam on " + std::to_string(count) + " piece(s)";
        return true;
    }

    // 13. SWAP_SEW_CUT [pieceName|*]
    if (outCmd == "SWAP_SEW_CUT") {
        const std::string filter = (argc >= 2) ? tok[1] : "*";
        int count = 0;
        history.executeFullMutation("batch_swap_sew_cut", "批处理互换净毛样", [&](PatternDocument& doc) {
            for (auto& p : doc.pieces) {
                if (!matchesPieceFilter(p, filter)) continue;
                if (swapSewAndCutGeometry(p, doc.nextId)) ++count;
            }
            return count > 0;
        });
        outMsg = "Swapped sew/cut geometry on " + std::to_string(count) + " piece(s)";
        return true;
    }

    // 14. SCALE <scaleX%> <scaleY%> [pieceName|*]
    if (outCmd == "SCALE") {
        if (argc < 3) { outMsg = "Usage: SCALE <scaleX%> <scaleY%> [pieceName|*]"; return false; }
        double sx = 100.0, sy = 100.0;
        if (!parseDoubleArg(tok[1], sx) || !parseDoubleArg(tok[2], sy) || sx <= 1.0 || sy <= 1.0 || sx > 500.0 || sy > 500.0) {
            outMsg = "Invalid scale percentages: " + tok[1] + ", " + tok[2];
            return false;
        }
        const std::string filter = (argc >= 4) ? tok[3] : "*";
        int count = 0;
        history.executeFullMutation("batch_scale", "批处理缩水率缩放", [&](PatternDocument& doc) {
            for (auto& p : doc.pieces) {
                if (!matchesPieceFilter(p, filter)) continue;
                if (scalePieceWithShrinkage(p, sx, sy, true, true)) ++count;
            }
            return count > 0;
        });
        if (count == 0) {
            outMsg = "No pieces matched filter: " + filter;
            return false;
        }
        outMsg = "Scaled " + std::to_string(count) + " piece(s) by " + tok[1] + "% x " + tok[2] + "%";
        return true;
    }

    // 15. CLEANUP_POINTS <tolMm>
    if (outCmd == "CLEANUP_POINTS") {
        if (argc < 2) { outMsg = "Usage: CLEANUP_POINTS <tolMm>"; return false; }
        double tol = 0.25;
        if (!parseDoubleArg(tok[1], tol) || tol <= 0.0) {
            outMsg = "Invalid tolerance: " + tok[1];
            return false;
        }
        int removed = 0;
        history.executeFullMutation("batch_cleanup_points", "批处理清理冗余点", [&](PatternDocument& doc) {
            for (auto& p : doc.pieces) {
                removed += cleanupRedundantPoints(p, tol);
            }
            return removed > 0;
        });
        outMsg = "Cleaned up " + std::to_string(removed) + " redundant contour point(s) (tol=" + tok[1] + "mm)";
        return true;
    }

    // 16. ARRANGE_WORKSPACE [gapMm]
    if (outCmd == "ARRANGE_WORKSPACE") {
        double gapMm = 40.0;
        if (argc >= 2 && (!parseDoubleArg(tok[1], gapMm) || gapMm < 0.0)) {
            outMsg = "Invalid gapMm: " + tok[1];
            return false;
        }
        int arranged = 0;
        history.executeFullMutation("batch_arrange", "批处理自动排版工作区", [&](PatternDocument& doc) {
            arranged = arrangeWorkspacePieces(doc, gapMm);
            return arranged > 0;
        });
        outMsg = "Arranged " + std::to_string(arranged) + " workspace piece(s) (gap=" + std::to_string(static_cast<int>(gapMm)) + "mm)";
        return true;
    }

    // 17. SOLVE_CONSTRAINTS
    if (outCmd == "SOLVE_CONSTRAINTS") {
        ConstraintSolveResult sr;
        history.executeFullMutation("batch_solve_constraints", "批处理求解跨片约束", [&](PatternDocument& doc) {
            sr = solveConstraints(doc);
            return !sr.modifiedPieceIds.empty();
        });
        std::ostringstream oss;
        oss << "Solved constraints: converged=" << (sr.converged ? "true" : "false")
            << ", iters=" << sr.iterations
            << ", maxResidual=" << std::fixed << std::setprecision(3) << sr.maxResidualMm << "mm"
            << ", violations=" << sr.violations.size();
        outMsg = oss.str();
        return sr.converged || sr.violations.empty();
    }

    // 18. RECOMPUTE_POM
    if (outCmd == "RECOMPUTE_POM") {
        int total = 0, passed = 0;
        history.executeFullMutation("batch_recompute_pom", "批处理重算 POM 尺寸表", [&](PatternDocument& doc) {
            recomputeAllPomItems(doc);
            total = static_cast<int>(doc.pomItems.size());
            for (const auto& item : doc.pomItems) {
                if (std::fabs(item.measuredMm - item.targetMm) <= std::fabs(item.toleranceMm) + 1e-6) {
                    ++passed;
                }
            }
            return total > 0;
        });
        outMsg = "Recomputed " + std::to_string(total) + " POM item(s) (PASS=" + std::to_string(passed)
               + ", FAIL=" + std::to_string(total - passed) + ")";
        return true;
    }

    // 19. NEST <fabricWidthMm> <sets> <outputDir>
    if (outCmd == "NEST") {
        if (argc < 4) { outMsg = "Usage: NEST <fabricWidthMm> <sets> <outputDir>"; return false; }
        double fabricW = 1500.0;
        int sets = 1;
        if (!parseDoubleArg(tok[1], fabricW) || fabricW < 50.0) {
            outMsg = "Invalid fabric width: " + tok[1];
            return false;
        }
        if (!parseIntArg(tok[2], sets) || sets < 1) {
            outMsg = "Invalid sets count: " + tok[2];
            return false;
        }
        const std::string outDir = resolvePath(tok[3]);
        const auto& doc = history.document();
        const auto fabrics = NestingEngine::listFabricTypes(doc);
        if (fabrics.empty()) {
            outMsg = "NEST failed: document has no pieces to nest";
            return false;
        }
        std::vector<FabricNestConfig> configs;
        configs.reserve(fabrics.size());
        for (const auto& f : fabrics) {
            FabricNestConfig cfg;
            cfg.fabricType = f;
            cfg.fabricWidthMm = fabricW;
            cfg.requestedSets = sets;
            cfg.mode = NestingMode::FixedSets;
            configs.push_back(std::move(cfg));
        }
        const auto results = NestingEngine::nestAllFabrics(doc, configs, stopFlag);
        if (stopFlag && stopFlag->load()) {
            outMsg = "NEST stopped by stopFlag";
            return false;
        }
        BatchExportOptions expOpts;
        expOpts.outputDir = outDir;
        expOpts.stylePrefix = doc.styleName.empty() ? "Style" : doc.styleName;
        expOpts.exportPlt = true;
        expOpts.exportDxf = true;
        expOpts.exportSummaryReport = true;
        const auto expRes = NestingExporter::exportByFabric(doc, results, expOpts);
        if (!expRes.ok) {
            outMsg = "NEST export failed: " + expRes.error;
            return false;
        }
        outMsg = "Nested " + std::to_string(results.size()) + " fabric(s) x " + std::to_string(sets)
               + " set(s), generated " + std::to_string(expRes.generatedFiles.size()) + " file(s) in " + outDir;
        return true;
    }

    // 20. VERIFY_NAMES
    if (outCmd == "VERIFY_NAMES") {
        const PieceNameAudit audit = verifyPieceNames(history.document());
        if (audit.ok()) {
            outMsg = "All " + std::to_string(history.document().pieces.size()) + " piece name(s) are valid and unique";
            return true;
        }
        std::ostringstream oss;
        oss << "Piece name audit failed: empty=" << audit.emptyNameIds.size()
            << ", duplicates=" << audit.duplicateNames.size();
        for (const auto& dup : audit.duplicateNames) {
            oss << " [" << dup.first << " x" << dup.second.size() << "]";
        }
        outMsg = oss.str();
        return false;
    }

    outMsg = "Unknown batch command: " + outCmd;
    return false;
}

std::string BatchEngine::formatLogReport() const {
    std::ostringstream out;
    out << "=== PatternStudio Batch Execution Report ===\n";
    out << "Status: " << (result_.ok ? "SUCCESS" : (result_.stopped ? "STOPPED" : "FAILED"))
        << " | Progress: " << result_.currentLine << "/" << result_.totalLines
        << " | Entries: " << result_.logs.size() << "\n";
    out << "--------------------------------------------\n";
    for (const auto& log : result_.logs) {
        out << "[Line " << log.lineNo << "] [" << (log.ok ? "OK" : "ERR") << "] "
            << log.command << " - " << log.message << "\n";
    }
    return out.str();
}

std::string BatchEngine::formatJsonReport() const {
    std::ostringstream out;
    out << "{\n";
    out << "  \"ok\": " << (result_.ok ? "true" : "false") << ",\n";
    out << "  \"stopped\": " << (result_.stopped ? "true" : "false") << ",\n";
    out << "  \"currentLine\": " << result_.currentLine << ",\n";
    out << "  \"totalLines\": " << result_.totalLines << ",\n";
    out << "  \"logs\": [\n";
    for (size_t i = 0; i < result_.logs.size(); ++i) {
        const auto& l = result_.logs[i];
        out << "    {"
            << "\"lineNo\": " << l.lineNo
            << ", \"command\": \"" << jsonEscape(l.command) << "\""
            << ", \"ok\": " << (l.ok ? "true" : "false")
            << ", \"message\": \"" << jsonEscape(l.message) << "\""
            << "}" << (i + 1 < result_.logs.size() ? "," : "") << "\n";
    }
    out << "  ]\n";
    out << "}\n";
    return out.str();
}

} // namespace pds::batch
