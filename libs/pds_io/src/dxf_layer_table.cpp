#include "pds_io/dxf_layer_table.hpp"
#include "io_util.hpp"

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace pds::io {

namespace {

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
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

// Minimal recursive-descent pure C++20 JSON parser (zero external dependencies)
class MiniJsonParser {
public:
    explicit MiniJsonParser(const std::string& text) : src_(text) {}

    void skipWs() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    bool consume(char ch) {
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ch) {
            ++pos_;
            return true;
        }
        return false;
    }

    char peek() {
        skipWs();
        return pos_ < src_.size() ? src_[pos_] : '\0';
    }

    bool parseString(std::string& out) {
        skipWs();
        if (pos_ >= src_.size() || src_[pos_] != '\"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '\"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char esc = src_[pos_++];
                switch (esc) {
                    case '\"': out.push_back('\"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) return false;
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = src_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= static_cast<unsigned int>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned int>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned int>(h - 'A' + 10);
                            else return false;
                        }
                        if (cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default:
                        out.push_back(esc);
                        break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parseInt(int& out) {
        skipWs();
        size_t start = pos_;
        if (pos_ < src_.size() && (src_[pos_] == '-' || src_[pos_] == '+')) ++pos_;
        size_t digits = 0;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
            ++digits;
        }
        if (digits == 0) return false;
        std::string numStr = src_.substr(start, pos_ - start);
        return detail::parseIntStrict(numStr, out);
    }

    bool parseBool(bool& out) {
        skipWs();
        if (src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = true;
            return true;
        }
        if (src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = false;
            return true;
        }
        return false;
    }

    bool skipValue() {
        char c = peek();
        if (c == '\"') {
            std::string dummy;
            return parseString(dummy);
        }
        if (c == '{') {
            ++pos_;
            if (consume('}')) return true;
            while (true) {
                std::string k;
                if (!parseString(k) || !consume(':') || !skipValue()) return false;
                if (consume('}')) return true;
                if (!consume(',')) return false;
            }
        }
        if (c == '[') {
            ++pos_;
            if (consume(']')) return true;
            while (true) {
                if (!skipValue()) return false;
                if (consume(']')) return true;
                if (!consume(',')) return false;
            }
        }
        if (c == 't' && src_.compare(pos_, 4, "true") == 0) { pos_ += 4; return true; }
        if (c == 'f' && src_.compare(pos_, 5, "false") == 0) { pos_ += 5; return true; }
        if (c == 'n' && src_.compare(pos_, 4, "null") == 0) { pos_ += 4; return true; }
        // Number
        size_t start = pos_;
        while (pos_ < src_.size() &&
               (std::isdigit(static_cast<unsigned char>(src_[pos_])) ||
                src_[pos_] == '-' || src_[pos_] == '+' || src_[pos_] == '.' ||
                src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
        }
        return pos_ > start;
    }

    bool parseEntry(DxfLayerEntry& e) {
        if (!consume('{')) return false;
        if (consume('}')) return true;
        while (true) {
            std::string key;
            if (!parseString(key) || !consume(':')) return false;
            if (key == "id") {
                if (!parseInt(e.id)) return false;
            } else if (key == "role") {
                if (!parseString(e.role)) return false;
            } else if (key == "labelZh") {
                if (!parseString(e.labelZh)) return false;
            } else if (key == "layerCode") {
                if (!parseString(e.layerCode)) return false;
            } else if (key == "aciColor") {
                if (!parseInt(e.aciColor)) return false;
            } else if (key == "lineType") {
                if (!parseString(e.lineType)) return false;
            } else if (key == "exportEnabled") {
                if (!parseBool(e.exportEnabled)) return false;
            } else if (key == "importEnabled") {
                if (!parseBool(e.importEnabled)) return false;
            } else if (key == "description") {
                if (!parseString(e.description)) return false;
            } else {
                if (!skipValue()) return false;
            }
            if (consume('}')) return true;
            if (!consume(',')) return false;
        }
    }

    bool parseTable(DxfLayerTable& table) {
        if (!consume('{')) return false;
        table.entries.clear();
        if (consume('}')) return true;
        while (true) {
            std::string key;
            if (!parseString(key) || !consume(':')) return false;
            if (key == "profileName") {
                if (!parseString(table.profileName)) return false;
            } else if (key == "entries") {
                if (!consume('[')) return false;
                if (!consume(']')) {
                    while (true) {
                        DxfLayerEntry e;
                        if (!parseEntry(e)) return false;
                        table.entries.push_back(std::move(e));
                        if (consume(']')) break;
                        if (!consume(',')) return false;
                    }
                }
            } else {
                if (!skipValue()) return false;
            }
            if (consume('}')) return true;
            if (!consume(',')) return false;
        }
    }

private:
    const std::string& src_;
    size_t pos_ = 0;
};

} // namespace

DxfLayerTable DxfLayerTable::defaultAama() {
    DxfLayerTable t;
    t.profileName = "AAMA/ASTM";
    t.entries = {
        { 1, "boundary_sew",    "净样外轮廓/缝合线", "1",  7,   "CONTINUOUS", true, true, "Primary sew/net perimeter boundary (AAMA Layer 1)" },
        { 2, "turn_point",      "轮廓折点/端点",     "2",  7,   "CONTINUOUS", true, true, "Contour turn/corner points (AAMA Layer 2)" },
        { 3, "curve_point",     "轮廓曲线点",        "3",  5,   "CONTINUOUS", true, true, "Contour smooth curve points (AAMA Layer 3)" },
        { 4, "notch",           "剪口/刀口",         "4",  1,   "CONTINUOUS", true, true, "Standard slit/T/castle notches (AAMA Layer 4)" },
        { 5, "notch_v",         "V型/特种剪口",      "5",  2,   "CONTINUOUS", true, true, "V/U/L specialty notches (AAMA Layer 5)" },
        { 6, "mirror_line",     "对称折叠轴线",      "6",  6,   "CENTER",     true, true, "Half-piece symmetry/mirror fold axis (AAMA Layer 6)" },
        { 7, "grainline",       "布纹/经纬丝绺线",   "7",  3,   "CONTINUOUS", true, true, "Piece grainline orientation vector (AAMA Layer 7)" },
        { 8, "internal_line",   "内部线/结构线",     "8",  4,   "CONTINUOUS", true, true, "Internal construction/design lines (AAMA Layer 8)" },
        { 9, "stripe_plaid",    "对格/对条参考线",   "9",  8,   "DASHED",     true, true, "Stripe and plaid matching reference lines" },
        {10, "dart",            "省道折线/省帽线",   "10", 210, "DASHED",     true, true, "Dart legs, fold axis and dart cap guides" },
        {11, "drill_hole",      "钻孔/省尖止口孔",   "11", 6,   "CONTINUOUS", true, true, "Drill holes and dart apex punch marks (AAMA Layer 11)" },
        {12, "button_hole",     "钮位/扣眼标记",     "12", 30,  "CONTINUOUS", true, true, "Button placement and buttonhole marks" },
        {13, "internal_cutout", "内部挖空/镂空线",   "13", 1,   "CONTINUOUS", true, true, "Closed internal cutout openings (AAMA Layer 13)" },
        {14, "cut_seam",        "毛样裁剪线/缝份框", "14", 2,   "DASHED",     true, true, "Outer cut perimeter with seam allowance (AAMA Layer 14)" },
        {15, "text_annotation", "裁片文字/编号标注", "15", 5,   "CONTINUOUS", true, true, "Piece text annotations and metadata (AAMA Layer 15)" },
        {16, "pleat_line",      "褶皱折痕/褶位线",   "16", 140, "DASHED",     true, true, "Knife/box/inverted pleat crease lines" },
        {17, "fold_line",       "折边/压烫折线",     "17", 40,  "PHANTOM",    true, true, "Ironing and placket fold lines" },
        {18, "hem_line",        "下摆/袖口折边线",   "18", 42,  "DASHED",     true, true, "Hem turn-up allowance guide line" },
        {19, "piece_info",      "款式与裁片元信息",  "19", 7,   "CONTINUOUS", true, true, "Style/piece system header info (AAMA Layer 19)" },
        {20, "reference_line",  "辅助参考线/痕迹线", "20", 9,   "DOTTED",     true, true, "Track lines and non-cutting reference lines" },
        {21, "constraint_link", "约束/拼合指示线",   "21", 94,  "DOTTED",     true, true, "Cross-piece equal segment & connection guides" },
        {22, "stitch_line",     "明线/压线工艺线",   "22", 32,  "DASHED",     true, true, "Topstitch and decorative seam guides" },
        {23, "marker_border",   "排料幅宽边框线",    "23", 8,   "CONTINUOUS", true, true, "Fabric width marker frame border" },
        {24, "plot_auxiliary",  "绘图仪对位十字/页标","24", 8,  "CONTINUOUS", true, true, "Plotter alignment crosshairs and tile marks" }
    };
    return t;
}

DxfLayerTable DxfLayerTable::defaultAutoCad() {
    DxfLayerTable t = defaultAama();
    t.profileName = "AutoCAD";
    const char* codes[24] = {
        "SEW", "TURN_PT", "CURVE_PT", "NOTCH", "NOTCH_V", "MIRROR_AXIS",
        "GRAIN", "INTERNAL", "STRIPE", "DART", "DRILL", "BUTTON",
        "CUTOUT", "CUT", "TEXT", "PLEAT", "FOLD", "HEM",
        "PIECE_INFO", "REFERENCE", "CONSTRAINT", "STITCH", "BORDER", "PLOT_AUX"
    };
    for (size_t i = 0; i < t.entries.size() && i < 24; ++i) {
        t.entries[i].layerCode = codes[i];
    }
    return t;
}

const DxfLayerEntry* DxfLayerTable::findByRole(const std::string& role) const {
    for (const auto& e : entries) {
        if (e.role == role) return &e;
    }
    return nullptr;
}

DxfLayerEntry* DxfLayerTable::findByRole(const std::string& role) {
    for (auto& e : entries) {
        if (e.role == role) return &e;
    }
    return nullptr;
}

const DxfLayerEntry* DxfLayerTable::findByLayerCode(const std::string& code) const {
    const std::string upper = detail::toUpperAscii(detail::trim(code));
    for (const auto& e : entries) {
        if (detail::toUpperAscii(detail::trim(e.layerCode)) == upper) return &e;
    }
    return nullptr;
}

std::string DxfLayerTable::layerCodeForRole(const std::string& role, const std::string& fallback) const {
    const auto* e = findByRole(role);
    if (e && !e->layerCode.empty()) return e->layerCode;
    return fallback;
}

bool DxfLayerTable::setLayerCode(const std::string& role, const std::string& newCode) {
    auto* e = findByRole(role);
    if (!e || detail::trim(newCode).empty()) return false;
    e->layerCode = detail::trim(newCode);
    return true;
}

std::string DxfLayerTable::toJson() const {
    std::ostringstream out;
    out << "{\n";
    out << "  \"profileName\": \"" << jsonEscape(profileName) << "\",\n";
    out << "  \"layerCount\": " << entries.size() << ",\n";
    out << "  \"entries\": [\n";
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        out << "    {\n";
        out << "      \"id\": " << e.id << ",\n";
        out << "      \"role\": \"" << jsonEscape(e.role) << "\",\n";
        out << "      \"labelZh\": \"" << jsonEscape(e.labelZh) << "\",\n";
        out << "      \"layerCode\": \"" << jsonEscape(e.layerCode) << "\",\n";
        out << "      \"aciColor\": " << e.aciColor << ",\n";
        out << "      \"lineType\": \"" << jsonEscape(e.lineType) << "\",\n";
        out << "      \"exportEnabled\": " << (e.exportEnabled ? "true" : "false") << ",\n";
        out << "      \"importEnabled\": " << (e.importEnabled ? "true" : "false") << ",\n";
        out << "      \"description\": \"" << jsonEscape(e.description) << "\"\n";
        out << "    }" << (i + 1 < entries.size() ? "," : "") << "\n";
    }
    out << "  ]\n";
    out << "}\n";
    return out.str();
}

bool DxfLayerTable::fromJson(const std::string& jsonText, DxfLayerTable& outTable, std::string* outError) {
    const std::string utf8 = detail::ensureUtf8(jsonText);
    DxfLayerTable parsed;
    MiniJsonParser parser(utf8);
    if (!parser.parseTable(parsed)) {
        if (outError) *outError = "Invalid DXF layer table JSON syntax";
        return false;
    }
    if (parsed.entries.empty()) {
        if (outError) *outError = "DXF layer table JSON contains no layer entries";
        return false;
    }
    outTable = std::move(parsed);
    return true;
}

bool DxfLayerTable::saveJson(const std::string& filePath, std::string* outError) const {
    return detail::writeFileBytes(filePath, toJson(), outError);
}

bool DxfLayerTable::loadJson(const std::string& filePath, DxfLayerTable& outTable, std::string* outError) {
    std::string bytes;
    if (!detail::readFileBytes(filePath, bytes, outError)) {
        return false;
    }
    return fromJson(bytes, outTable, outError);
}

} // namespace pds::io
