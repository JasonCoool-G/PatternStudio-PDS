#include "pds_io/plt_exporter.hpp"
#include "io_util.hpp"
#include "pds_geo/geo_seam.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace pds::io {

namespace {

using namespace pds::geo;

struct StrokeSeg {
    float x0, y0, x1, y1;
};

// Simple crisp single-stroke vector font on a 0..4 (width) x 0..6 (height) grid.
std::vector<StrokeSeg> glyphStrokes(char ch) {
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    switch (ch) {
        case 'A': return {{0,0,2,6},{2,6,4,0},{0.8f,2.2f,3.2f,2.2f}};
        case 'B': return {{0,0,0,6},{0,6,3,6},{3,6,4,5},{4,5,4,4},{4,4,3,3},{0,3,3,3},{3,3,4,2},{4,2,4,1},{4,1,3,0},{3,0,0,0}};
        case 'C': return {{4,5,3,6},{3,6,1,6},{1,6,0,5},{0,5,0,1},{0,1,1,0},{1,0,3,0},{3,0,4,1}};
        case 'D': return {{0,0,0,6},{0,6,2.5f,6},{2.5f,6,4,4.5f},{4,4.5f,4,1.5f},{4,1.5f,2.5f,0},{2.5f,0,0,0}};
        case 'E': return {{4,6,0,6},{0,6,0,0},{0,0,4,0},{0,3,3,3}};
        case 'F': return {{4,6,0,6},{0,6,0,0},{0,3,3,3}};
        case 'G': return {{4,5,3,6},{3,6,1,6},{1,6,0,5},{0,5,0,1},{0,1,1,0},{1,0,3,0},{3,0,4,1},{4,1,4,3},{4,3,2,3}};
        case 'H': return {{0,0,0,6},{4,0,4,6},{0,3,4,3}};
        case 'I': return {{1,6,3,6},{2,6,2,0},{1,0,3,0}};
        case 'J': return {{1,6,4,6},{3,6,3,1},{3,1,2,0},{2,0,1,0},{1,0,0,1}};
        case 'K': return {{0,0,0,6},{4,6,0,2.5f},{1.2f,3.5f,4,0}};
        case 'L': return {{0,6,0,0},{0,0,4,0}};
        case 'M': return {{0,0,0,6},{0,6,2,2.5f},{2,2.5f,4,6},{4,6,4,0}};
        case 'N': return {{0,0,0,6},{0,6,4,0},{4,0,4,6}};
        case 'O': return {{1,6,3,6},{3,6,4,5},{4,5,4,1},{4,1,3,0},{3,0,1,0},{1,0,0,1},{0,1,0,5},{0,5,1,6}};
        case 'P': return {{0,0,0,6},{0,6,3,6},{3,6,4,5},{4,5,4,4},{4,4,3,3},{3,3,0,3}};
        case 'Q': return {{1,6,3,6},{3,6,4,5},{4,5,4,1},{4,1,3,0},{3,0,1,0},{1,0,0,1},{0,1,0,5},{0,5,1,6},{2.2f,1.8f,4,0}};
        case 'R': return {{0,0,0,6},{0,6,3,6},{3,6,4,5},{4,5,4,4},{4,4,3,3},{3,3,0,3},{2,3,4,0}};
        case 'S': return {{4,5,3,6},{3,6,1,6},{1,6,0,5},{0,5,0,4},{0,4,1,3},{1,3,3,3},{3,3,4,2},{4,2,4,1},{4,1,3,0},{3,0,1,0},{1,0,0,1}};
        case 'T': return {{0,6,4,6},{2,6,2,0}};
        case 'U': return {{0,6,0,1},{0,1,1,0},{1,0,3,0},{3,0,4,1},{4,1,4,6}};
        case 'V': return {{0,6,2,0},{2,0,4,6}};
        case 'W': return {{0,6,1,0},{1,0,2,3.2f},{2,3.2f,3,0},{3,0,4,6}};
        case 'X': return {{0,6,4,0},{0,0,4,6}};
        case 'Y': return {{0,6,2,3},{4,6,2,3},{2,3,2,0}};
        case 'Z': return {{0,6,4,6},{4,6,0,0},{0,0,4,0}};
        case '0': return {{1,6,3,6},{3,6,4,5},{4,5,4,1},{4,1,3,0},{3,0,1,0},{1,0,0,1},{0,1,0,5},{0,5,1,6},{0.5f,1,3.5f,5}};
        case '1': return {{1,4.5f,2,6},{2,6,2,0},{1,0,3,0}};
        case '2': return {{0,5,1,6},{1,6,3,6},{3,6,4,5},{4,5,4,3.5f},{4,3.5f,0,0},{0,0,4,0}};
        case '3': return {{0,5,1,6},{1,6,3,6},{3,6,4,5},{4,5,4,4},{4,4,3,3},{1.5f,3,3,3},{3,3,4,2},{4,2,4,1},{4,1,3,0},{3,0,1,0},{1,0,0,1}};
        case '4': return {{3,0,3,6},{3,6,0,2},{0,2,4,2}};
        case '5': return {{4,6,0,6},{0,6,0,3},{0,3,3,3},{3,3,4,2},{4,2,4,1},{4,1,3,0},{3,0,1,0},{1,0,0,1}};
        case '6': return {{3.5f,5.5f,2.5f,6},{2.5f,6,1,6},{1,6,0,5},{0,5,0,1},{0,1,1,0},{1,0,3,0},{3,0,4,1},{4,1,4,2},{4,2,3,3},{3,3,0,3}};
        case '7': return {{0,6,4,6},{4,6,1.5f,0}};
        case '8': return {{1,3,0,4},{0,4,0,5},{0,5,1,6},{1,6,3,6},{3,6,4,5},{4,5,4,4},{4,4,3,3},{1,3,3,3},{1,3,0,2},{0,2,0,1},{0,1,1,0},{1,0,3,0},{3,0,4,1},{4,1,4,2},{4,2,3,3}};
        case '9': return {{4,3,1,3},{1,3,0,4},{0,4,0,5},{0,5,1,6},{1,6,3,6},{3,6,4,5},{4,5,4,1},{4,1,3,0},{3,0,1,0},{1,0,0.5f,0.5f}};
        case '-': return {{0.5f,3,3.5f,3}};
        case '_': return {{0,0,4,0}};
        case '.': return {{1.8f,0,2.2f,0},{2,0,2,0.5f}};
        case ',': return {{2,1,1.5f,-0.5f}};
        case ':': return {{2,4.5f,2,4},{2,1.5f,2,1}};
        case ';': return {{2,4.5f,2,4},{2,1.5f,1.5f,-0.2f}};
        case '/': return {{0.5f,0,3.5f,6}};
        case '+': return {{0.5f,3,3.5f,3},{2,1.5f,2,4.5f}};
        case '=': return {{0.5f,4,3.5f,4},{0.5f,2,3.5f,2}};
        case '(': return {{3,6,1.5f,4.5f},{1.5f,4.5f,1.5f,1.5f},{1.5f,1.5f,3,0}};
        case ')': return {{1,6,2.5f,4.5f},{2.5f,4.5f,2.5f,1.5f},{2.5f,1.5f,1,0}};
        case '[': return {{3,6,1,6},{1,6,1,0},{1,0,3,0}};
        case ']': return {{1,6,3,6},{3,6,3,0},{3,0,1,0}};
        case '#': return {{1.2f,0,1.2f,6},{2.8f,0,2.8f,6},{0,2,4,2},{0,4,4,4}};
        case '*': return {{2,1.5f,2,4.5f},{0.7f,2.2f,3.3f,3.8f},{0.7f,3.8f,3.3f,2.2f}};
        case '%': return {{0.5f,0,3.5f,6},{0.5f,5.2f,1.3f,5.2f},{2.7f,0.8f,3.5f,0.8f}};
        case '!': return {{2,6,2,2},{2,0.5f,2,0}};
        case '?': return {{0.5f,5,1.5f,6},{1.5f,6,3,6},{3,6,3.5f,5},{3.5f,5,2,3.2f},{2,3.2f,2,2},{2,0.5f,2,0}};
        case ' ': return {};
        default:  return {{0.5f,1,3.5f,1},{3.5f,1,3.5f,5},{3.5f,5,0.5f,5},{0.5f,5,0.5f,1}};
    }
}

void writePt(std::ostringstream& out, const char* cmd, Vec2 p, double scale) {
    if (!p.isFinite()) return;
    long long ix = std::llround(p.x * scale);
    long long iy = std::llround(p.y * scale);
    out << cmd << ix << "," << iy << ";";
}

void emitPolyline(std::ostringstream& out, const std::vector<Vec2>& pts, bool closed, double scale) {
    if (pts.size() < 2) return;
    writePt(out, "PU", pts[0], scale);
    out << "PD";
    bool first = true;
    for (size_t i = 1; i < pts.size(); ++i) {
        if (!pts[i].isFinite()) continue;
        if (!first) out << ",";
        out << std::llround(pts[i].x * scale) << "," << std::llround(pts[i].y * scale);
        first = false;
    }
    if (closed && pts[0].isFinite()) {
        if (!first) out << ",";
        out << std::llround(pts[0].x * scale) << "," << std::llround(pts[0].y * scale);
    }
    out << ";\n";
}

void emitVectorText(std::ostringstream& out, const ExportTextItem& item, double scale) {
    if (item.text.empty()) return;
    const double h = std::max(2.0, item.heightMm);
    const double charScale = h / 6.0;
    const double advance = 5.4 * charScale;
    const double rad = item.angleDeg * kPi / 180.0;
    const double ca = std::cos(rad);
    const double sa = std::sin(rad);

    // Filter to printable ASCII characters so plotters receive clean strokes
    std::string label;
    label.reserve(item.text.size());
    for (size_t i = 0; i < item.text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(item.text[i]);
        if (c >= 0x20 && c < 0x7F) {
            label.push_back(static_cast<char>(c));
        } else if (c >= 0xC0) {
            // Skip UTF-8 multibyte character (non-ASCII CJK)
            while (i + 1 < item.text.size() && (static_cast<unsigned char>(item.text[i + 1]) & 0xC0) == 0x80) {
                ++i;
            }
        }
    }
    label = detail::trim(label);
    if (label.empty()) return;

    double cursorX = 0.0;
    for (char ch : label) {
        const auto segs = glyphStrokes(ch);
        for (const auto& s : segs) {
            Vec2 p0Local{(cursorX + s.x0 * charScale), s.y0 * charScale};
            Vec2 p1Local{(cursorX + s.x1 * charScale), s.y1 * charScale};
            Vec2 p0{item.pos.x + p0Local.x * ca - p0Local.y * sa,
                    item.pos.y + p0Local.x * sa + p0Local.y * ca};
            Vec2 p1{item.pos.x + p1Local.x * ca - p1Local.y * sa,
                    item.pos.y + p1Local.x * sa + p1Local.y * ca};
            writePt(out, "PU", p0, scale);
            writePt(out, "PD", p1, scale);
        }
        cursorX += advance;
    }
    out << "\n";
}

ExportSheet documentToSheet(const PatternDocument& doc) {
    ExportSheet sheet;
    sheet.name = doc.styleName;
    const BBox wb = documentWorldBBox(doc);
    if (wb.valid()) {
        sheet.lengthMm = wb.maxX;
        sheet.widthMm = wb.maxY;
    }

    for (const auto& piece : doc.pieces) {
        // Cut line (pen 1)
        auto cutPoly = pieceWorldCutPolygon(piece);
        if (cutPoly.size() >= 3) {
            sheet.polylines.push_back({cutPoly, true, "14", 1});
        }

        // Sew line (pen 2) if distinct from cut line
        if (piece.seamVisible) {
            auto sewPoly = pieceWorldSewPolygon(piece);
            if (sewPoly.size() >= 3) {
                sheet.polylines.push_back({sewPoly, true, "1", 2});
            }
        }

        // Notches (pen 2) — all 6 types (V / U / BOX / T / I / L)
        for (const auto& n : piece.notches) {
            auto localPolys = notchLocalPolylines(piece, n, false);
            for (const auto& lp : localPolys) {
                if (lp.size() < 2) continue;
                std::vector<Vec2> wp;
                wp.reserve(lp.size());
                for (const auto& pt : lp) wp.push_back(piece.transform.apply(pt));
                sheet.polylines.push_back({std::move(wp), false, "4", 2});
            }
        }

        // Internals (pen 2)
        for (const auto& s : piece.internals) {
            auto localPts = tessellateBoundary(s.points, s.closed);
            if (localPts.size() >= 2) {
                std::vector<Vec2> wp;
                wp.reserve(localPts.size());
                for (const auto& p : localPts) wp.push_back(piece.transform.apply(p));
                sheet.polylines.push_back({std::move(wp), s.closed, "8", 2});
            }
        }

        // Drill holes (pen 2, approximated by 16-gon)
        for (const auto& h : piece.drillHoles) {
            const double r = std::max(0.5, h.radiusMm);
            std::vector<Vec2> circle;
            circle.reserve(16);
            for (int k = 0; k < 16; ++k) {
                double ang = 2.0 * kPi * k / 16.0;
                circle.push_back(piece.transform.apply(h.pos + Vec2{std::cos(ang) * r, std::sin(ang) * r}));
            }
            sheet.polylines.push_back({std::move(circle), true, "11", 2});
        }

        // Grainline (pen 3)
        if (piece.grainline.visible && (piece.grainline.end - piece.grainline.start).length() > 1e-3) {
            Vec2 gs = piece.transform.apply(piece.grainline.start);
            Vec2 ge = piece.transform.apply(piece.grainline.end);
            sheet.polylines.push_back({{gs, ge}, false, "7", 3});
        }

        // Plotter-safe ASCII label (pen 3)
        const BBox lb = pieceLocalBBox(piece);
        const Vec2 center = piece.transform.apply(lb.valid() ? lb.center() : Vec2{0.0, 0.0});
        std::string label = !piece.code.empty() ? piece.code : piece.name;
        if (!detail::isAsciiOnly(label)) {
            label = "P" + std::to_string(piece.id);
        }
        label += " X" + std::to_string(std::max(1, piece.quantityPerSet));
        sheet.texts.push_back({center, label, 8.0, piece.transform.rotationDeg(), "15", 3});
    }

    return sheet;
}

} // namespace

std::string PltExporter::exportSheetToString(const ExportSheet& sheet, const PltExportOptions& opts) {
    const double scale = (opts.unitsPerMm > 0.0 && std::isfinite(opts.unitsPerMm)) ? opts.unitsPerMm : 40.0;
    std::ostringstream out;
    out << "IN;VS10;PA;\n";

    // Optional border on pen 2
    if (opts.drawBorder && sheet.widthMm > 0.0 && sheet.lengthMm > 0.0) {
        out << "SP2;\n";
        const std::vector<Vec2> frame = {
            {0.0, 0.0}, {sheet.lengthMm, 0.0},
            {sheet.lengthMm, sheet.widthMm}, {0.0, sheet.widthMm}
        };
        emitPolyline(out, frame, true, scale);
    }

    // Group polylines by pen: 1 (cut), 2 (internal/notch/sew), 3 (grainline)
    int currentPen = -1;
    auto selectPen = [&](int pen) {
        if (pen < 1) pen = 1;
        if (pen > 3) pen = 3;
        if (pen != currentPen) {
            out << "SP" << pen << ";\n";
            currentPen = pen;
        }
    };

    for (int targetPen = 1; targetPen <= 3; ++targetPen) {
        for (const auto& poly : sheet.polylines) {
            int p = std::clamp(poly.penNumber, 1, 3);
            if (p != targetPen || poly.points.size() < 2) continue;
            selectPen(p);
            emitPolyline(out, poly.points, poly.closed, scale);
        }
    }

    if (opts.drawLabels && !sheet.texts.empty()) {
        for (const auto& t : sheet.texts) {
            selectPen(t.penNumber >= 1 && t.penNumber <= 3 ? t.penNumber : 3);
            emitVectorText(out, t, scale);
        }
    }

    out << "PU0,0;SP0;\n";
    return out.str();
}

bool PltExporter::exportSheet(const std::string& filePath,
                              const ExportSheet& sheet,
                              const PltExportOptions& opts,
                              std::string* outError) {
    return detail::writeFileBytes(filePath, exportSheetToString(sheet, opts), outError);
}

bool PltExporter::exportDocument(const std::string& filePath,
                                 const PatternDocument& doc,
                                 const PltExportOptions& opts,
                                 std::string* outError) {
    ExportSheet sheet = documentToSheet(doc);
    return exportSheet(filePath, sheet, opts, outError);
}

} // namespace pds::io
