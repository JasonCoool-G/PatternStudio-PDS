#include "pds_io/pdf_exporter.hpp"
#include "io_util.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_seam.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace pds::io {

namespace {

using namespace pds::geo;

constexpr double kPtPerMm = 72.0 / 25.4;

struct RgbColor {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

std::string fmtPdf(double v, int prec = 3) {
    if (!std::isfinite(v)) v = 0.0;
    if (std::fabs(v) < 1e-7) v = 0.0;
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

// Convert UTF-8 string (possibly containing Chinese garment terms) into clean, readable PDF WinAnsi ASCII
std::string toPdfSafeAscii(const std::string& utf8, const std::string& fallback = "-") {
    std::string s = utf8;
    // Common garment CAD Chinese -> crisp English/ASCII replacements
    static const std::pair<const char*, const char*> kGlossary[] = {
        {"经典男装衬衫", "Classic Shirt"},
        {"基础修身T恤", "Basic T-Shirt"},
        {"A字半身裙", "A-Line Skirt"},
        {"未命名裁片", "Unnamed Piece"},
        {"新款式", "New Style"},
        {"粘合衬", "Interlining"},
        {"配色布", "Contrast"},
        {"主布", "Main"},
        {"里布", "Lining"},
        {"罗纹", "Rib"},
        {"前中片", "Center Front"},
        {"后中片", "Center Back"},
        {"左前片", "Left Front"},
        {"右前片", "Right Front"},
        {"前片", "Front"},
        {"后片", "Back"},
        {"过肩", "Yoke"},
        {"袖片", "Sleeve"},
        {"袖克夫", "Cuff"},
        {"袖口", "Cuff"},
        {"领座", "Collar Stand"},
        {"领面", "Collar Leaf"},
        {"领片", "Collar"},
        {"口袋", "Pocket"},
        {"门襟", "Placket"},
        {"腰头", "Waistband"},
        {"裙片", "Skirt Panel"},
        {"裤片", "Trouser Panel"},
        {"下摆", "Hem"},
        {"胸围", "Chest"},
        {"腰围", "Waist"},
        {"臀围", "Hip"},
        {"衣长", "Body Length"},
        {"袖长", "Sleeve Length"},
        {"肩宽", "Shoulder"},
        {"领围", "Neck"},
        {"前", "Front "},
        {"后", "Back "},
        {"左", "L-"},
        {"右", "R-"},
        {"上", "Upper "},
        {"下", "Lower "},
        {"裙", "Skirt"},
        {"衫", "Shirt"},
        {"片", "Piece"}
    };
    for (const auto& kv : kGlossary) {
        size_t pos = 0;
        const std::string from(kv.first);
        const std::string to(kv.second);
        while ((pos = s.find(from, pos)) != std::string::npos) {
            s.replace(pos, from.size(), to);
            pos += to.size();
        }
    }

    // Keep printable ASCII 0x20..0x7E only; collapse consecutive spaces
    std::string out;
    out.reserve(s.size());
    bool lastSpace = false;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0x20 && c <= 0x7E) {
            if (c == ' ') {
                if (!lastSpace && !out.empty()) out.push_back(' ');
                lastSpace = true;
            } else {
                out.push_back(static_cast<char>(c));
                lastSpace = false;
            }
        } else if (c >= 0xC0) {
            // Skip remaining bytes of non-ASCII UTF-8 sequence
            while (i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80) {
                ++i;
            }
            if (!lastSpace && !out.empty()) {
                out.push_back(' ');
                lastSpace = true;
            }
        }
    }
    out = detail::trim(out);
    if (out.empty()) return fallback;
    return out;
}

std::string pdfEscapeString(const std::string& ascii) {
    std::string out;
    out.reserve(ascii.size() + 8);
    for (char c : ascii) {
        if (c == '(' || c == ')' || c == '\\') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

std::string truncStr(const std::string& s, size_t maxLen) {
    if (s.size() <= maxLen) return s;
    if (maxLen <= 2) return s.substr(0, maxLen);
    return s.substr(0, maxLen - 2) + "..";
}

RgbColor parseHexColor(const std::string& hex, RgbColor fallback = {0.15, 0.39, 0.92}) {
    if (hex.size() != 7 || hex[0] != '#') return fallback;
    auto hexByte = [&](size_t idx) -> int {
        auto val = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        int hi = val(hex[idx]);
        int lo = val(hex[idx + 1]);
        return (hi < 0 || lo < 0) ? -1 : (hi * 16 + lo);
    };
    int r = hexByte(1), g = hexByte(3), b = hexByte(5);
    if (r < 0 || g < 0 || b < 0) return fallback;
    return {r / 255.0, g / 255.0, b / 255.0};
}

RgbColor fabricRgb(const PatternDocument& doc, const std::string& fabric) {
    auto it = doc.fabricColors.find(fabric);
    if (it != doc.fabricColors.end()) {
        return parseHexColor(it->second);
    }
    if (fabric == "主布" || fabric == "Main") return {0.145, 0.388, 0.922};
    if (fabric == "里布" || fabric == "Lining") return {0.020, 0.588, 0.412};
    if (fabric == "粘合衬" || fabric == "Interlining") return {0.851, 0.467, 0.024};
    if (fabric == "配色布" || fabric == "Contrast") return {0.486, 0.227, 0.929};
    static const RgbColor kPal[] = {
        {0.145, 0.388, 0.922}, {0.020, 0.588, 0.412}, {0.851, 0.467, 0.024},
        {0.486, 0.227, 0.929}, {0.031, 0.569, 0.698}, {0.863, 0.149, 0.149}
    };
    size_t h = 0;
    for (unsigned char c : fabric) h = h * 131 + c;
    return kPal[h % 6];
}

// Pure C++20 PDF 1.4 Writer
class PdfDocumentWriter {
public:
    struct Page {
        double widthPt = 595.276;
        double heightPt = 841.890;
        std::ostringstream stream;
    };

    Page& addPageMm(double widthMm, double heightMm) {
        pages_.emplace_back();
        pages_.back().widthPt = widthMm * kPtPerMm;
        pages_.back().heightPt = heightMm * kPtPerMm;
        return pages_.back();
    }

    static void setStrokeRgb(std::ostringstream& s, RgbColor c) {
        s << fmtPdf(c.r) << " " << fmtPdf(c.g) << " " << fmtPdf(c.b) << " RG\n";
    }

    static void setFillRgb(std::ostringstream& s, RgbColor c) {
        s << fmtPdf(c.r) << " " << fmtPdf(c.g) << " " << fmtPdf(c.b) << " rg\n";
    }

    static void setLineWidth(std::ostringstream& s, double pt) {
        s << fmtPdf(std::max(0.15, pt)) << " w\n";
    }

    static void setDash(std::ostringstream& s, double onPt, double offPt) {
        if (onPt <= 0.0) s << "[] 0 d\n";
        else s << "[" << fmtPdf(onPt) << " " << fmtPdf(offPt) << "] 0 d\n";
    }

    static void drawLine(std::ostringstream& s, double x0, double y0, double x1, double y1) {
        s << fmtPdf(x0) << " " << fmtPdf(y0) << " m "
          << fmtPdf(x1) << " " << fmtPdf(y1) << " l S\n";
    }

    static void drawRect(std::ostringstream& s, double x, double y, double w, double h, bool fill, bool stroke) {
        s << fmtPdf(x) << " " << fmtPdf(y) << " " << fmtPdf(w) << " " << fmtPdf(h) << " re ";
        if (fill && stroke) s << "B\n";
        else if (fill) s << "f\n";
        else s << "S\n";
    }

    static void drawPolyline(std::ostringstream& s, const std::vector<Vec2>& ptsPt, bool closed, bool fill = false) {
        if (ptsPt.size() < 2) return;
        bool started = false;
        for (const auto& p : ptsPt) {
            if (!p.isFinite()) continue;
            if (!started) {
                s << fmtPdf(p.x) << " " << fmtPdf(p.y) << " m ";
                started = true;
            } else {
                s << fmtPdf(p.x) << " " << fmtPdf(p.y) << " l ";
            }
        }
        if (!started) return;
        if (closed) {
            s << (fill ? "h B\n" : "h S\n");
        } else {
            s << "S\n";
        }
    }

    static void drawText(std::ostringstream& s, double xPt, double yPt,
                         const std::string& asciiText, double fontSizePt, bool bold = false) {
        if (asciiText.empty()) return;
        s << "BT " << (bold ? "/F2 " : "/F1 ") << fmtPdf(fontSizePt, 2) << " Tf "
          << fmtPdf(xPt) << " " << fmtPdf(yPt) << " Td ("
          << pdfEscapeString(asciiText) << ") Tj ET\n";
    }

    std::string buildBytes() const {
        // Object layout:
        // 1: Catalog
        // 2: Pages
        // 3: Font /F1 Helvetica
        // 4: Font /F2 Helvetica-Bold
        // For page i (0..N-1):
        //   pageObjId    = 5 + 2*i
        //   contentObjId = 6 + 2*i
        const int numPages = static_cast<int>(pages_.size());
        const int totalObjs = 4 + numPages * 2;
        std::vector<size_t> offsets(static_cast<size_t>(totalObjs + 1), 0);

        std::string pdf;
        pdf.reserve(16384 + static_cast<size_t>(numPages) * 4096);
        pdf += "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";

        auto appendObj = [&](int objId, const std::string& body) {
            offsets[static_cast<size_t>(objId)] = pdf.size();
            pdf += std::to_string(objId) + " 0 obj\n";
            pdf += body;
            if (!body.empty() && body.back() != '\n') pdf += "\n";
            pdf += "endobj\n";
        };

        // 1: Catalog
        appendObj(1, "<< /Type /Catalog /Pages 2 0 R >>");

        // 2: Pages
        {
            std::ostringstream kids;
            kids << "<< /Type /Pages /Count " << numPages << " /Kids [";
            for (int i = 0; i < numPages; ++i) {
                if (i > 0) kids << " ";
                kids << (5 + 2 * i) << " 0 R";
            }
            kids << "] >>";
            appendObj(2, kids.str());
        }

        // 3 & 4: Standard Type1 Fonts (WinAnsiEncoding, 100% built-in across all PDF readers)
        appendObj(3, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
        appendObj(4, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");

        // Pages & Content Streams
        for (int i = 0; i < numPages; ++i) {
            const int pageObjId = 5 + 2 * i;
            const int contentObjId = 6 + 2 * i;
            const Page& pg = pages_[static_cast<size_t>(i)];

            std::ostringstream pdict;
            pdict << "<< /Type /Page /Parent 2 0 R"
                  << " /MediaBox [0 0 " << fmtPdf(pg.widthPt, 2) << " " << fmtPdf(pg.heightPt, 2) << "]"
                  << " /Resources << /Font << /F1 3 0 R /F2 4 0 R >> >>"
                  << " /Contents " << contentObjId << " 0 R >>";
            appendObj(pageObjId, pdict.str());

            const std::string streamData = pg.stream.str();
            std::ostringstream cobj;
            cobj << "<< /Length " << streamData.size() << " >>\nstream\n"
                 << streamData << "\nendstream";
            appendObj(contentObjId, cobj.str());
        }

        // XRef table (strict 20-byte entries)
        const size_t xrefPos = pdf.size();
        std::ostringstream xref;
        xref << "xref\n0 " << (totalObjs + 1) << "\n";
        xref << "0000000000 65535 f \n";
        for (int id = 1; id <= totalObjs; ++id) {
            xref << std::setw(10) << std::setfill('0') << offsets[static_cast<size_t>(id)]
                 << " 00000 n \n";
        }
        xref << "trailer\n<< /Size " << (totalObjs + 1) << " /Root 1 0 R >>\n";
        xref << "startxref\n" << xrefPos << "\n%%EOF\n";
        pdf += xref.str();
        return pdf;
    }

private:
    std::vector<Page> pages_;
};

std::pair<double, double> resolvePageSizeMm(const PdfPatternOptions& opts) {
    double w = 210.0, h = 297.0;
    switch (opts.pageSize) {
        case PdfPageSize::A4:     w = 210.0; h = 297.0; break;
        case PdfPageSize::A3:     w = 297.0; h = 420.0; break;
        case PdfPageSize::A1:     w = 594.0; h = 841.0; break;
        case PdfPageSize::A0:     w = 841.0; h = 1189.0; break;
        case PdfPageSize::Letter: w = 215.9; h = 279.4; break;
        case PdfPageSize::Custom:
            w = std::clamp(opts.customWidthMm, 50.0, 5000.0);
            h = std::clamp(opts.customHeightMm, 50.0, 5000.0);
            break;
    }
    if (opts.landscape && w < h) std::swap(w, h);
    return {w, h};
}

std::vector<const Piece*> collectPieces(const PatternDocument& doc, bool onlyVisible) {
    std::vector<const Piece*> out;
    for (const auto& p : doc.pieces) {
        if (onlyVisible && (!p.visible || !p.inWorkspace)) continue;
        if (p.boundary.size() < 3) continue;
        out.push_back(&p);
    }
    if (out.empty()) {
        for (const auto& p : doc.pieces) {
            if (p.boundary.size() >= 3) out.push_back(&p);
        }
    }
    return out;
}

BBox piecesBBox(const std::vector<const Piece*>& pieces) {
    BBox bb;
    for (const Piece* p : pieces) bb.expand(pieceWorldBBox(*p));
    if (!bb.valid()) {
        bb.minX = 0.0; bb.minY = 0.0; bb.maxX = 200.0; bb.maxY = 200.0;
    }
    return bb;
}

// Render one piece into a PDF stream given a world->pagePt transform
void drawPieceToPdfStream(std::ostringstream& s,
                          const PatternDocument& doc,
                          const Piece& piece,
                          const Vec2& originWorld,
                          const Vec2& originPagePt,
                          double ptPerWorldMm,
                          bool drawSeam,
                          bool drawInternals,
                          bool drawNotches,
                          bool drawDrills,
                          bool drawGrainline,
                          bool drawAnnotations,
                          bool fillLight = false) {
    auto mapPt = [&](Vec2 w) -> Vec2 {
        return {
            originPagePt.x + (w.x - originWorld.x) * ptPerWorldMm,
            originPagePt.y + (w.y - originWorld.y) * ptPerWorldMm
        };
    };

    const RgbColor col = fabricRgb(doc, piece.fabricType);

    // Sew contour
    const auto sewWorld = pieceWorldSewPolygon(piece, 0.35);
    if (sewWorld.size() >= 3) {
        std::vector<Vec2> pts;
        pts.reserve(sewWorld.size());
        for (const auto& p : sewWorld) pts.push_back(mapPt(p));
        PdfDocumentWriter::setDash(s, 0.0, 0.0);
        PdfDocumentWriter::setStrokeRgb(s, col);
        PdfDocumentWriter::setLineWidth(s, std::clamp(0.45 * (ptPerWorldMm / kPtPerMm + 0.65), 0.45, 1.1));
        if (fillLight) {
            RgbColor light{1.0 - (1.0 - col.r) * 0.12, 1.0 - (1.0 - col.g) * 0.12, 1.0 - (1.0 - col.b) * 0.12};
            PdfDocumentWriter::setFillRgb(s, light);
            PdfDocumentWriter::drawPolyline(s, pts, true, true);
        } else {
            PdfDocumentWriter::drawPolyline(s, pts, true, false);
        }
    }

    // Seam / cut dashed outline
    if (drawSeam && piece.seamVisible) {
        const auto cutWorld = pieceWorldCutPolygon(piece, 0.35);
        if (cutWorld.size() >= 3) {
            std::vector<Vec2> pts;
            pts.reserve(cutWorld.size());
            for (const auto& p : cutWorld) pts.push_back(mapPt(p));
            PdfDocumentWriter::setStrokeRgb(s, {0.85, 0.35, 0.05});
            PdfDocumentWriter::setLineWidth(s, 0.65);
            PdfDocumentWriter::setDash(s, 4.0, 2.5);
            PdfDocumentWriter::drawPolyline(s, pts, true, false);
            PdfDocumentWriter::setDash(s, 0.0, 0.0);
        }
    }

    // Internals
    if (drawInternals) {
        for (const auto& shape : piece.internals) {
            auto localPts = tessellateBoundary(shape.points, shape.closed, 0.35);
            if (localPts.size() < 2) continue;
            std::vector<Vec2> pts;
            pts.reserve(localPts.size());
            for (const auto& lp : localPts) pts.push_back(mapPt(piece.transform.apply(lp)));
            if (shape.kind == InternalKind::Dart) {
                PdfDocumentWriter::setStrokeRgb(s, {0.50, 0.15, 0.78});
                PdfDocumentWriter::setDash(s, 3.0, 2.0);
            } else if (shape.kind == InternalKind::PleatLine) {
                PdfDocumentWriter::setStrokeRgb(s, {0.02, 0.50, 0.75});
                PdfDocumentWriter::setDash(s, 4.0, 2.0);
            } else if (shape.kind == InternalKind::Cutout) {
                PdfDocumentWriter::setStrokeRgb(s, {0.85, 0.12, 0.25});
                PdfDocumentWriter::setDash(s, 0.0, 0.0);
            } else {
                PdfDocumentWriter::setStrokeRgb(s, {0.06, 0.48, 0.44});
                PdfDocumentWriter::setDash(s, 0.0, 0.0);
            }
            PdfDocumentWriter::setLineWidth(s, 0.55);
            PdfDocumentWriter::drawPolyline(s, pts, shape.closed, false);
        }
        PdfDocumentWriter::setDash(s, 0.0, 0.0);
    }

    // Notches (all 6 types)
    if (drawNotches && !piece.notches.empty()) {
        PdfDocumentWriter::setStrokeRgb(s, {0.82, 0.12, 0.12});
        PdfDocumentWriter::setLineWidth(s, 0.7);
        for (const auto& n : piece.notches) {
            auto localPolys = notchLocalPolylines(piece, n, false);
            for (const auto& lp : localPolys) {
                if (lp.size() < 2) continue;
                std::vector<Vec2> pts;
                pts.reserve(lp.size());
                for (const auto& pt : lp) pts.push_back(mapPt(piece.transform.apply(pt)));
                PdfDocumentWriter::drawPolyline(s, pts, false, false);
            }
        }
    }

    // Drill holes
    if (drawDrills && !piece.drillHoles.empty()) {
        PdfDocumentWriter::setStrokeRgb(s, {0.48, 0.22, 0.88});
        PdfDocumentWriter::setLineWidth(s, 0.55);
        for (const auto& h : piece.drillHoles) {
            const Vec2 c = mapPt(piece.transform.apply(h.pos));
            const double r = std::max(1.2, h.radiusMm * ptPerWorldMm);
            std::vector<Vec2> circ;
            circ.reserve(16);
            for (int k = 0; k < 16; ++k) {
                double a = 2.0 * kPi * k / 16.0;
                circ.push_back({c.x + std::cos(a) * r, c.y + std::sin(a) * r});
            }
            PdfDocumentWriter::drawPolyline(s, circ, true, false);
            PdfDocumentWriter::drawLine(s, c.x - r * 1.6, c.y, c.x + r * 1.6, c.y);
            PdfDocumentWriter::drawLine(s, c.x, c.y - r * 1.6, c.x, c.y + r * 1.6);
        }
    }

    // Grainline
    if (drawGrainline && piece.grainline.visible) {
        Vec2 gs = mapPt(piece.transform.apply(piece.grainline.start));
        Vec2 ge = mapPt(piece.transform.apply(piece.grainline.end));
        Vec2 d = ge - gs;
        double len = d.length();
        if (len > 2.0) {
            Vec2 dir = d / len;
            Vec2 perp{-dir.y, dir.x};
            double head = std::clamp(len * 0.12, 3.0, 9.0);
            double wing = head * 0.45;
            PdfDocumentWriter::setStrokeRgb(s, {0.02, 0.48, 0.34});
            PdfDocumentWriter::setLineWidth(s, 0.6);
            PdfDocumentWriter::drawLine(s, gs.x, gs.y, ge.x, ge.y);
            Vec2 e1 = ge - dir * head + perp * wing;
            Vec2 e2 = ge - dir * head - perp * wing;
            PdfDocumentWriter::drawPolyline(s, {e1, ge, e2}, false, false);
            if (piece.grainline.constraint != GrainConstraint::Lock0) {
                Vec2 s1 = gs + dir * head + perp * wing;
                Vec2 s2 = gs + dir * head - perp * wing;
                PdfDocumentWriter::drawPolyline(s, {s1, gs, s2}, false, false);
            }
        }
    }

    // Piece label
    if (drawAnnotations) {
        const BBox lb = pieceLocalBBox(piece);
        const Vec2 center = mapPt(piece.transform.apply(lb.valid() ? lb.center() : Vec2{}));
        const double spanPt = std::min(lb.width(), lb.height()) * ptPerWorldMm;
        const double fs = std::clamp(spanPt * 0.09, 5.5, 11.0);
        std::string label = !piece.code.empty()
            ? (toPdfSafeAscii(piece.code, "P") + " " + toPdfSafeAscii(piece.name, "Piece"))
            : toPdfSafeAscii(piece.name, "Piece #" + std::to_string(piece.id));
        label = truncStr(label, 26);
        std::string sub = toPdfSafeAscii(piece.fabricType, "Main")
                        + " x" + std::to_string(std::max(1, piece.quantityPerSet));
        if (piece.isPairMirrored) sub += " L/R";

        PdfDocumentWriter::setFillRgb(s, {0.10, 0.14, 0.22});
        PdfDocumentWriter::drawText(s, center.x - static_cast<double>(label.size()) * fs * 0.25,
                                    center.y + 1.5, label, fs, true);
        PdfDocumentWriter::setFillRgb(s, {0.35, 0.40, 0.48});
        PdfDocumentWriter::drawText(s, center.x - static_cast<double>(sub.size()) * fs * 0.22,
                                    center.y - fs * 1.05, sub, fs * 0.82, false);
    }
}

void drawCrosshair(std::ostringstream& s, double cx, double cy, double r) {
    PdfDocumentWriter::drawLine(s, cx - r, cy, cx + r, cy);
    PdfDocumentWriter::drawLine(s, cx, cy - r, cx, cy + r);
    // Small inner diamond/circle indicator
    PdfDocumentWriter::drawPolyline(s, {
        {cx - r * 0.4, cy}, {cx, cy + r * 0.4}, {cx + r * 0.4, cy}, {cx, cy - r * 0.4}
    }, true, false);
}

} // namespace

std::string PdfExporter::exportPatternPdfToBytes(const PatternDocument& doc, const PdfPatternOptions& opts) {
    PdfDocumentWriter writer;
    const auto pieces = collectPieces(doc, opts.onlyVisiblePieces);
    const BBox wb = piecesBBox(pieces).inflated(8.0);
    const auto [pageWmm, pageHmm] = resolvePageSizeMm(opts);
    const double marginMm = std::clamp(opts.marginMm, 5.0, std::min(pageWmm, pageHmm) * 0.2);
    const double headerFooterMm = 14.0;
    const double printWmm = std::max(20.0, pageWmm - 2.0 * marginMm);
    const double printHmm = std::max(20.0, pageHmm - 2.0 * marginMm - headerFooterMm);
    const std::string styleSafe = toPdfSafeAscii(doc.styleName, "PatternStudio Document");

    if (!opts.trueScale1To1) {
        // Single-page fit mode
        auto& pg = writer.addPageMm(pageWmm, pageHmm);
        auto& s = pg.stream;

        const double marginPt = marginMm * kPtPerMm;
        const double printWPt = printWmm * kPtPerMm;
        const double printHPt = printHmm * kPtPerMm;
        const double printY0Pt = (marginMm + headerFooterMm) * kPtPerMm;

        // Frame
        PdfDocumentWriter::setStrokeRgb(s, {0.72, 0.76, 0.82});
        PdfDocumentWriter::setLineWidth(s, 0.6);
        PdfDocumentWriter::drawRect(s, marginPt, printY0Pt, printWPt, printHPt, false, true);

        const double scaleMmToMm = std::min(printWmm / std::max(1.0, wb.width()),
                                            printHmm / std::max(1.0, wb.height())) * 0.94;
        const double ptPerWorldMm = scaleMmToMm * kPtPerMm;
        const double drawnWPt = wb.width() * ptPerWorldMm;
        const double drawnHPt = wb.height() * ptPerWorldMm;
        const Vec2 originPagePt{
            marginPt + (printWPt - drawnWPt) * 0.5,
            printY0Pt + (printHPt - drawnHPt) * 0.5
        };

        s << "q " << fmtPdf(marginPt) << " " << fmtPdf(printY0Pt) << " "
          << fmtPdf(printWPt) << " " << fmtPdf(printHPt) << " re W n\n";
        for (const Piece* p : pieces) {
            drawPieceToPdfStream(s, doc, *p, {wb.minX, wb.minY}, originPagePt, ptPerWorldMm,
                                 opts.drawSeamOutline, opts.drawInternals, opts.drawNotches,
                                 opts.drawDrills, opts.drawGrainline, opts.drawAnnotations, true);
        }
        s << "Q\n";

        // Footer bar
        PdfDocumentWriter::setFillRgb(s, {0.10, 0.14, 0.22});
        std::ostringstream footer;
        footer << "PatternStudio PDS  |  " << truncStr(styleSafe, 36)
               << "  |  Fit-to-Page (Scale 1:" << fmtPdf(1.0 / std::max(1e-6, scaleMmToMm), 2)
               << ")  |  Pieces: " << pieces.size() << "  |  Page 1 / 1";
        PdfDocumentWriter::drawText(s, marginPt, marginPt + 3.0, footer.str(), 8.5, true);
        return writer.buildBytes();
    }

    // 1:1 True Millimeter Scale Multi-Page Tiling Mode
    const double overlapMm = std::clamp(opts.overlapMm, 0.0, std::min(printWmm, printHmm) * 0.25);
    const double stepXmm = std::max(10.0, printWmm - overlapMm);
    const double stepYmm = std::max(10.0, printHmm - overlapMm);

    int cols = std::max(1, static_cast<int>(std::ceil(wb.width() / stepXmm)));
    int rows = std::max(1, static_cast<int>(std::ceil(wb.height() / stepYmm)));
    // Safety cap against pathological coordinates
    if (cols * rows > 160) {
        cols = std::min(cols, 16);
        rows = std::min(rows, 10);
    }
    const int totalPages = cols * rows;

    const double marginPt = marginMm * kPtPerMm;
    const double printWPt = printWmm * kPtPerMm;
    const double printHPt = printHmm * kPtPerMm;
    const double printY0Pt = (marginMm + headerFooterMm) * kPtPerMm;

    int pageIdx = 0;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            ++pageIdx;
            auto& pg = writer.addPageMm(pageWmm, pageHmm);
            auto& s = pg.stream;

            // Tile world window (row 0 = top of pattern, moving downward like standard sewing PDF tiles)
            const double tileMinX = wb.minX + static_cast<double>(c) * stepXmm;
            const double tileMaxY = wb.maxY - static_cast<double>(r) * stepYmm;
            const double tileMinY = tileMaxY - printHmm;
            const BBox tileWorldBox{tileMinX - 5.0, tileMinY - 5.0,
                                    tileMinX + printWmm + 5.0, tileMaxY + 5.0};

            // Clipped pattern content at exact 1:1 scale (kPtPerMm = 72/25.4)
            s << "q " << fmtPdf(marginPt) << " " << fmtPdf(printY0Pt) << " "
              << fmtPdf(printWPt) << " " << fmtPdf(printHPt) << " re W n\n";
            for (const Piece* p : pieces) {
                if (!pieceWorldBBox(*p).intersects(tileWorldBox)) continue;
                drawPieceToPdfStream(s, doc, *p, {tileMinX, tileMinY}, {marginPt, printY0Pt}, kPtPerMm,
                                     opts.drawSeamOutline, opts.drawInternals, opts.drawNotches,
                                     opts.drawDrills, opts.drawGrainline, opts.drawAnnotations, false);
            }
            s << "Q\n";

            // Tile border & alignment crosshairs
            if (opts.drawTileMarks) {
                PdfDocumentWriter::setStrokeRgb(s, {0.55, 0.60, 0.68});
                PdfDocumentWriter::setLineWidth(s, 0.5);
                PdfDocumentWriter::setDash(s, 3.0, 3.0);
                PdfDocumentWriter::drawRect(s, marginPt, printY0Pt, printWPt, printHPt, false, true);
                PdfDocumentWriter::setDash(s, 0.0, 0.0);

                PdfDocumentWriter::setStrokeRgb(s, {0.15, 0.20, 0.28});
                PdfDocumentWriter::setLineWidth(s, 0.65);
                const double cr = 7.0;
                drawCrosshair(s, marginPt, printY0Pt, cr);
                drawCrosshair(s, marginPt + printWPt, printY0Pt, cr);
                drawCrosshair(s, marginPt, printY0Pt + printHPt, cr);
                drawCrosshair(s, marginPt + printWPt, printY0Pt + printHPt, cr);

                // Mini tile index matrix in bottom-right footer
                const double cell = std::min(6.0, 26.0 / std::max(cols, rows));
                const double mapW = cell * cols;
                const double mapH = cell * rows;
                const double mx = marginPt + printWPt - mapW;
                const double my = marginPt + 2.0;
                for (int rr = 0; rr < rows; ++rr) {
                    for (int cc = 0; cc < cols; ++cc) {
                        const double cx = mx + cc * cell;
                        const double cy = my + (rows - 1 - rr) * cell;
                        if (rr == r && cc == c) {
                            PdfDocumentWriter::setFillRgb(s, {0.15, 0.39, 0.92});
                            PdfDocumentWriter::setStrokeRgb(s, {0.15, 0.39, 0.92});
                            PdfDocumentWriter::drawRect(s, cx, cy, cell, cell, true, true);
                        } else {
                            PdfDocumentWriter::setStrokeRgb(s, {0.65, 0.70, 0.78});
                            PdfDocumentWriter::drawRect(s, cx, cy, cell, cell, false, true);
                        }
                    }
                }
            }

            // 50mm x 50mm 1:1 calibration square on page 1
            if (opts.drawCalibrationSquare && pageIdx == 1) {
                const double sq = 50.0 * kPtPerMm; // 141.732 pt
                const double bx = marginPt + 8.0;
                const double by = printY0Pt + printHPt - sq - 8.0;
                if (bx + sq < marginPt + printWPt && by > printY0Pt) {
                    PdfDocumentWriter::setStrokeRgb(s, {0.15, 0.20, 0.28});
                    PdfDocumentWriter::setLineWidth(s, 0.75);
                    PdfDocumentWriter::drawRect(s, bx, by, sq, sq, false, true);
                    PdfDocumentWriter::setFillRgb(s, {0.15, 0.20, 0.28});
                    PdfDocumentWriter::drawText(s, bx + 8.0, by + sq * 0.55, "1:1 SCALE CHECK", 8.0, true);
                    PdfDocumentWriter::drawText(s, bx + 8.0, by + sq * 0.38, "50.0 mm x 50.0 mm", 7.5, false);
                }
            }

            // Footer text
            PdfDocumentWriter::setFillRgb(s, {0.12, 0.16, 0.24});
            std::ostringstream ft;
            ft << "PatternStudio PDS  |  " << truncStr(styleSafe, 28)
               << "  |  Scale 1:1 (True mm)  |  Row " << (r + 1) << "/" << rows
               << " Col " << (c + 1) << "/" << cols
               << "  |  Page " << pageIdx << "/" << totalPages;
            PdfDocumentWriter::drawText(s, marginPt, marginPt + 6.0, ft.str(), 8.0, true);
        }
    }

    return writer.buildBytes();
}

std::string PdfExporter::exportTechPackPdfToBytes(const PatternDocument& doc, const PdfTechPackOptions& opts) {
    PdfDocumentWriter writer;
    const double pageWmm = 210.0;
    const double pageHmm = 297.0;
    const double pageWPt = pageWmm * kPtPerMm;
    const double pageHPt = pageHmm * kPtPerMm;
    const double marginPt = 14.0 * kPtPerMm;
    const double usableWPt = pageWPt - 2.0 * marginPt;

    const auto pieces = collectPieces(doc, opts.onlyVisiblePieces);
    const auto summaries = computeFabricAreaSummaries(doc);
    const std::string styleSafe = toPdfSafeAscii(doc.styleName, "PatternStudio Style");
    const std::string designerSafe = toPdfSafeAscii(doc.designer, "-");
    const std::string companySafe = toPdfSafeAscii(opts.companyName, "PatternStudio PDS");

    double totalNetM2 = 0.0;
    double totalCutM2 = 0.0;
    for (const auto& fs : summaries) {
        totalNetM2 += fs.netAreaM2;
        totalCutM2 += fs.cutAreaM2;
    }

    int pageNum = 0;
    auto startNewPage = [&]() -> PdfDocumentWriter::Page& {
        ++pageNum;
        auto& pg = writer.addPageMm(pageWmm, pageHmm);
        auto& s = pg.stream;

        // Top header bar
        const double hdrH = 44.0;
        const double hdrY = pageHPt - marginPt - hdrH;
        PdfDocumentWriter::setFillRgb(s, {0.10, 0.16, 0.28});
        PdfDocumentWriter::drawRect(s, marginPt, hdrY, usableWPt, hdrH, true, false);

        PdfDocumentWriter::setFillRgb(s, {1.0, 1.0, 1.0});
        PdfDocumentWriter::drawText(s, marginPt + 10.0, hdrY + 26.0,
                                    companySafe + "  -  INDUSTRIAL TECH PACK", 12.0, true);
        std::ostringstream sub;
        sub << "Style: " << truncStr(styleSafe, 30)
            << "   |   Designer: " << truncStr(designerSafe, 16)
            << "   |   Size: " << toPdfSafeAscii(opts.sizeLabel, "Base");
        if (!opts.season.empty()) sub << "   |   Season: " << toPdfSafeAscii(opts.season, "");
        PdfDocumentWriter::setFillRgb(s, {0.82, 0.88, 0.96});
        PdfDocumentWriter::drawText(s, marginPt + 10.0, hdrY + 10.0, sub.str(), 8.5, false);

        // Footer
        PdfDocumentWriter::setStrokeRgb(s, {0.80, 0.84, 0.90});
        PdfDocumentWriter::setLineWidth(s, 0.5);
        PdfDocumentWriter::drawLine(s, marginPt, marginPt + 14.0, marginPt + usableWPt, marginPt + 14.0);
        PdfDocumentWriter::setFillRgb(s, {0.42, 0.48, 0.56});
        PdfDocumentWriter::drawText(s, marginPt, marginPt + 4.0,
                                    "Generated by PatternStudio PDS (Pure 2D CAD Engine)  |  Unit: "
                                    + std::string(unitSuffix(doc.unit)), 7.5, false);
        PdfDocumentWriter::drawText(s, marginPt + usableWPt - 48.0, marginPt + 4.0,
                                    "Page " + std::to_string(pageNum), 7.5, true);
        return pg;
    };

    // === PAGE 1: Pattern Vector Overview + Fabric Summary ===
    auto* curPage = &startNewPage();
    double cursorY = pageHPt - marginPt - 56.0;

    // KPI Summary Strip
    {
        auto& s = curPage->stream;
        const double stripH = 26.0;
        PdfDocumentWriter::setFillRgb(s, {0.95, 0.97, 0.99});
        PdfDocumentWriter::setStrokeRgb(s, {0.80, 0.85, 0.92});
        PdfDocumentWriter::setLineWidth(s, 0.5);
        PdfDocumentWriter::drawRect(s, marginPt, cursorY - stripH, usableWPt, stripH, true, true);

        std::ostringstream kpi;
        kpi << "Pieces: " << doc.pieces.size()
            << "     Fabrics: " << summaries.size()
            << "     Total Net Area: " << fmtPdf(totalNetM2, 4) << " m2"
            << "     Total Cut Area: " << fmtPdf(totalCutM2, 4) << " m2"
            << "     POM Items: " << doc.pomItems.size();
        PdfDocumentWriter::setFillRgb(s, {0.12, 0.18, 0.28});
        PdfDocumentWriter::drawText(s, marginPt + 10.0, cursorY - 16.5, kpi.str(), 8.8, true);
        cursorY -= (stripH + 12.0);
    }

    // Vector Pattern Overview Box
    if (opts.includePatternOverview) {
        auto& s = curPage->stream;
        PdfDocumentWriter::setFillRgb(s, {0.10, 0.16, 0.28});
        PdfDocumentWriter::drawText(s, marginPt, cursorY, "1. PATTERN LAYOUT OVERVIEW (VECTOR)", 10.0, true);
        cursorY -= 8.0;

        const double boxH = 385.0;
        const double boxY = cursorY - boxH;
        PdfDocumentWriter::setFillRgb(s, {1.0, 1.0, 1.0});
        PdfDocumentWriter::setStrokeRgb(s, {0.72, 0.78, 0.85});
        PdfDocumentWriter::setLineWidth(s, 0.75);
        PdfDocumentWriter::drawRect(s, marginPt, boxY, usableWPt, boxH, true, true);

        const BBox wb = piecesBBox(pieces);
        const double innerPad = 14.0;
        const double ptPerWorldMm = std::min((usableWPt - 2.0 * innerPad) / std::max(1.0, wb.width()),
                                             (boxH - 2.0 * innerPad) / std::max(1.0, wb.height()));
        const double drawnW = wb.width() * ptPerWorldMm;
        const double drawnH = wb.height() * ptPerWorldMm;
        const Vec2 originPt{
            marginPt + (usableWPt - drawnW) * 0.5,
            boxY + (boxH - drawnH) * 0.5
        };

        s << "q " << fmtPdf(marginPt + 2.0) << " " << fmtPdf(boxY + 2.0) << " "
          << fmtPdf(usableWPt - 4.0) << " " << fmtPdf(boxH - 4.0) << " re W n\n";
        for (const Piece* p : pieces) {
            drawPieceToPdfStream(s, doc, *p, {wb.minX, wb.minY}, originPt, ptPerWorldMm,
                                 true, true, true, true, true, true, true);
        }
        s << "Q\n";

        PdfDocumentWriter::setFillRgb(s, {0.42, 0.48, 0.56});
        const double ratio = kPtPerMm / std::max(1e-6, ptPerWorldMm);
        PdfDocumentWriter::drawText(s, marginPt + usableWPt - 95.0, boxY + 5.0,
                                    "Preview Scale 1:" + fmtPdf(ratio, 2), 7.5, false);
        cursorY = boxY - 16.0;
    }

    // Fabric Summary Table
    if (opts.includeFabricSummary) {
        if (cursorY < marginPt + 90.0) {
            curPage = &startNewPage();
            cursorY = pageHPt - marginPt - 56.0;
        }
        auto& s = curPage->stream;
        PdfDocumentWriter::setFillRgb(s, {0.10, 0.16, 0.28});
        PdfDocumentWriter::drawText(s, marginPt, cursorY, "2. FABRIC CONSUMPTION & AREA SUMMARY", 10.0, true);
        cursorY -= 14.0;

        const double rowH = 16.0;
        PdfDocumentWriter::setFillRgb(s, {0.91, 0.94, 0.98});
        PdfDocumentWriter::drawRect(s, marginPt, cursorY - rowH + 4.0, usableWPt, rowH, true, false);
        PdfDocumentWriter::setFillRgb(s, {0.10, 0.16, 0.28});
        PdfDocumentWriter::drawText(s, marginPt + 6.0,   cursorY - 7.5, "Fabric Type", 8.0, true);
        PdfDocumentWriter::drawText(s, marginPt + 155.0, cursorY - 7.5, "Kinds", 8.0, true);
        PdfDocumentWriter::drawText(s, marginPt + 205.0, cursorY - 7.5, "Qty/Set", 8.0, true);
        PdfDocumentWriter::drawText(s, marginPt + 265.0, cursorY - 7.5, "Net Area (m2)", 8.0, true);
        PdfDocumentWriter::drawText(s, marginPt + 355.0, cursorY - 7.5, "Cut Area (m2)", 8.0, true);
        PdfDocumentWriter::drawText(s, marginPt + 445.0, cursorY - 7.5, "Perimeter (m)", 8.0, true);
        cursorY -= rowH;

        for (const auto& fs : summaries) {
            if (cursorY < marginPt + 30.0) {
                curPage = &startNewPage();
                cursorY = pageHPt - marginPt - 56.0;
            }
            auto& ps = curPage->stream;
            const RgbColor fc = fabricRgb(doc, fs.fabricType);
            PdfDocumentWriter::setFillRgb(ps, fc);
            PdfDocumentWriter::drawRect(ps, marginPt + 6.0, cursorY - 9.0, 7.0, 7.0, true, false);
            PdfDocumentWriter::setFillRgb(ps, {0.15, 0.20, 0.28});
            PdfDocumentWriter::drawText(ps, marginPt + 18.0,  cursorY - 7.5, truncStr(toPdfSafeAscii(fs.fabricType, "Main"), 22), 8.0, false);
            PdfDocumentWriter::drawText(ps, marginPt + 155.0, cursorY - 7.5, std::to_string(fs.pieceCount), 8.0, false);
            PdfDocumentWriter::drawText(ps, marginPt + 205.0, cursorY - 7.5, std::to_string(fs.totalPiecesPerSet), 8.0, false);
            PdfDocumentWriter::drawText(ps, marginPt + 265.0, cursorY - 7.5, fmtPdf(fs.netAreaM2, 4), 8.0, false);
            PdfDocumentWriter::drawText(ps, marginPt + 355.0, cursorY - 7.5, fmtPdf(fs.cutAreaM2, 4), 8.0, false);
            PdfDocumentWriter::drawText(ps, marginPt + 445.0, cursorY - 7.5, fmtPdf(fs.totalPerimeterM, 3), 8.0, false);
            PdfDocumentWriter::setStrokeRgb(ps, {0.88, 0.90, 0.94});
            PdfDocumentWriter::setLineWidth(ps, 0.4);
            PdfDocumentWriter::drawLine(ps, marginPt, cursorY - rowH + 4.0, marginPt + usableWPt, cursorY - rowH + 4.0);
            cursorY -= rowH;
        }
        cursorY -= 12.0;
    }

    // === PAGE 2+: Piece BOM Table ===
    if (opts.includeBomTable) {
        if (cursorY < marginPt + 120.0) {
            curPage = &startNewPage();
            cursorY = pageHPt - marginPt - 56.0;
        }
        auto drawBomHeader = [&]() {
            auto& s = curPage->stream;
            const double rowH = 15.0;
            PdfDocumentWriter::setFillRgb(s, {0.91, 0.94, 0.98});
            PdfDocumentWriter::drawRect(s, marginPt, cursorY - rowH + 4.0, usableWPt, rowH, true, false);
            PdfDocumentWriter::setFillRgb(s, {0.10, 0.16, 0.28});
            PdfDocumentWriter::drawText(s, marginPt + 4.0,   cursorY - 7.0, "#", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 24.0,  cursorY - 7.0, "Code", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 76.0,  cursorY - 7.0, "Piece Name", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 195.0, cursorY - 7.0, "Fabric", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 260.0, cursorY - 7.0, "Qty", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 288.0, cursorY - 7.0, "Pair", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 320.0, cursorY - 7.0, "Net(cm2)", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 382.0, cursorY - 7.0, "Cut(cm2)", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 444.0, cursorY - 7.0, "Perim(mm)", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 498.0, cursorY - 7.0, "N/D", 7.5, true);
            cursorY -= rowH;
        };

        PdfDocumentWriter::setFillRgb(curPage->stream, {0.10, 0.16, 0.28});
        PdfDocumentWriter::drawText(curPage->stream, marginPt, cursorY, "3. PATTERN PIECE BOM LIST", 10.0, true);
        cursorY -= 14.0;
        drawBomHeader();

        const double rowH = 14.5;
        for (size_t i = 0; i < doc.pieces.size(); ++i) {
            if (cursorY < marginPt + 30.0) {
                curPage = &startNewPage();
                cursorY = pageHPt - marginPt - 56.0;
                drawBomHeader();
            }
            const auto& p = doc.pieces[i];
            auto& s = curPage->stream;
            if (i % 2 == 1) {
                PdfDocumentWriter::setFillRgb(s, {0.975, 0.982, 0.992});
                PdfDocumentWriter::drawRect(s, marginPt, cursorY - rowH + 4.0, usableWPt, rowH, true, false);
            }
            const double netCm2 = pieceNetAreaMm2(p) / 100.0;
            const auto cutPoly = pieceWorldCutPolygon(p);
            const double cutCm2 = (cutPoly.size() >= 3 ? polygonArea(cutPoly) : pieceNetAreaMm2(p)) / 100.0;
            const double perim = pieceTotalPerimeter(p);

            PdfDocumentWriter::setFillRgb(s, {0.15, 0.20, 0.28});
            PdfDocumentWriter::drawText(s, marginPt + 4.0,   cursorY - 7.0, std::to_string(i + 1), 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 24.0,  cursorY - 7.0, truncStr(toPdfSafeAscii(p.code, "-"), 9), 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 76.0,  cursorY - 7.0, truncStr(toPdfSafeAscii(p.name, "Piece"), 22), 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 195.0, cursorY - 7.0, truncStr(toPdfSafeAscii(p.fabricType, "Main"), 12), 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 260.0, cursorY - 7.0, std::to_string(std::max(1, p.quantityPerSet)), 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 288.0, cursorY - 7.0, p.isPairMirrored ? "L/R" : "-", 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 320.0, cursorY - 7.0, fmtPdf(netCm2, 1), 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 382.0, cursorY - 7.0, fmtPdf(cutCm2, 1), 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 444.0, cursorY - 7.0, fmtPdf(perim, 1), 7.5, false);
            PdfDocumentWriter::drawText(s, marginPt + 498.0, cursorY - 7.0,
                                        std::to_string(p.notches.size()) + "/" + std::to_string(p.drillHoles.size()), 7.5, false);
            cursorY -= rowH;
        }
        cursorY -= 14.0;
    }

    // === Single-Size POM Table ===
    if (opts.includePomTable) {
        if (cursorY < marginPt + 90.0) {
            curPage = &startNewPage();
            cursorY = pageHPt - marginPt - 56.0;
        }
        PdfDocumentWriter::setFillRgb(curPage->stream, {0.10, 0.16, 0.28});
        PdfDocumentWriter::drawText(curPage->stream, marginPt, cursorY,
                                    "4. SINGLE-SIZE POM MEASUREMENT & TOLERANCE VERIFICATION", 10.0, true);
        cursorY -= 14.0;

        const double rowH = 15.0;
        auto drawPomHeader = [&]() {
            auto& s = curPage->stream;
            PdfDocumentWriter::setFillRgb(s, {0.91, 0.94, 0.98});
            PdfDocumentWriter::drawRect(s, marginPt, cursorY - rowH + 4.0, usableWPt, rowH, true, false);
            PdfDocumentWriter::setFillRgb(s, {0.10, 0.16, 0.28});
            PdfDocumentWriter::drawText(s, marginPt + 4.0,   cursorY - 7.0, "Code", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 62.0,  cursorY - 7.0, "POM Description", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 235.0, cursorY - 7.0, "Target", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 295.0, cursorY - 7.0, "Tol(+-)", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 355.0, cursorY - 7.0, "Measured", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 420.0, cursorY - 7.0, "Delta", 7.5, true);
            PdfDocumentWriter::drawText(s, marginPt + 475.0, cursorY - 7.0, "Status", 7.5, true);
            cursorY -= rowH;
        };
        drawPomHeader();

        if (doc.pomItems.empty()) {
            PdfDocumentWriter::setFillRgb(curPage->stream, {0.45, 0.50, 0.58});
            PdfDocumentWriter::drawText(curPage->stream, marginPt + 6.0, cursorY - 7.0,
                                        "(No POM items defined in this document yet.)", 8.0, false);
            cursorY -= rowH;
        } else {
            for (const auto& item : doc.pomItems) {
                if (cursorY < marginPt + 30.0) {
                    curPage = &startNewPage();
                    cursorY = pageHPt - marginPt - 56.0;
                    drawPomHeader();
                }
                auto& s = curPage->stream;
                double meas = evaluatePomItem(doc, item);
                if (meas <= 0.0 && item.measuredMm > 0.0) meas = item.measuredMm;
                const double delta = meas - item.targetMm;
                const double tol = std::fabs(item.toleranceMm);
                const bool pass = std::fabs(delta) <= tol + 1e-6;

                std::string desc = !item.nameEn.empty() ? toPdfSafeAscii(item.nameEn, "POM")
                                                        : toPdfSafeAscii(item.nameZh, "POM");

                PdfDocumentWriter::setFillRgb(s, {0.15, 0.20, 0.28});
                PdfDocumentWriter::drawText(s, marginPt + 4.0,   cursorY - 7.0, truncStr(toPdfSafeAscii(item.code, "POM"), 10), 7.5, false);
                PdfDocumentWriter::drawText(s, marginPt + 62.0,  cursorY - 7.0, truncStr(desc, 32), 7.5, false);
                PdfDocumentWriter::drawText(s, marginPt + 235.0, cursorY - 7.0, fmtPdf(item.targetMm, 2), 7.5, false);
                PdfDocumentWriter::drawText(s, marginPt + 295.0, cursorY - 7.0, fmtPdf(tol, 2), 7.5, false);
                PdfDocumentWriter::drawText(s, marginPt + 355.0, cursorY - 7.0, fmtPdf(meas, 2), 7.5, false);
                PdfDocumentWriter::drawText(s, marginPt + 420.0, cursorY - 7.0, (delta >= 0.0 ? "+" : "") + fmtPdf(delta, 2), 7.5, false);
                PdfDocumentWriter::setFillRgb(s, pass ? RgbColor{0.04, 0.56, 0.36} : RgbColor{0.84, 0.14, 0.18});
                PdfDocumentWriter::drawText(s, marginPt + 475.0, cursorY - 7.0, pass ? "PASS" : "FAIL", 7.8, true);
                cursorY -= rowH;
            }
        }
        cursorY -= 12.0;
    }

    // === Compare Length Groups (if present) ===
    if (opts.includeCompareGroups && !doc.compareGroups.empty()) {
        if (cursorY < marginPt + 75.0) {
            curPage = &startNewPage();
            cursorY = pageHPt - marginPt - 56.0;
        }
        auto& s = curPage->stream;
        PdfDocumentWriter::setFillRgb(s, {0.10, 0.16, 0.28});
        PdfDocumentWriter::drawText(s, marginPt, cursorY, "5. COMPARE LENGTH GROUPS", 10.0, true);
        cursorY -= 14.0;

        const double rowH = 15.0;
        PdfDocumentWriter::setFillRgb(s, {0.91, 0.94, 0.98});
        PdfDocumentWriter::drawRect(s, marginPt, cursorY - rowH + 4.0, usableWPt, rowH, true, false);
        PdfDocumentWriter::setFillRgb(s, {0.10, 0.16, 0.28});
        PdfDocumentWriter::drawText(s, marginPt + 4.0,   cursorY - 7.0, "Group Name", 7.5, true);
        PdfDocumentWriter::drawText(s, marginPt + 190.0, cursorY - 7.0, "Plus(+) mm", 7.5, true);
        PdfDocumentWriter::drawText(s, marginPt + 275.0, cursorY - 7.0, "Minus(-) mm", 7.5, true);
        PdfDocumentWriter::drawText(s, marginPt + 365.0, cursorY - 7.0, "Diff mm", 7.5, true);
        PdfDocumentWriter::drawText(s, marginPt + 445.0, cursorY - 7.0, "Ease %", 7.5, true);
        cursorY -= rowH;

        for (const auto& g : doc.compareGroups) {
            if (cursorY < marginPt + 30.0) {
                curPage = &startNewPage();
                cursorY = pageHPt - marginPt - 56.0;
            }
            const auto ev = evaluateCompareGroup(doc, g);
            auto& ps = curPage->stream;
            PdfDocumentWriter::setFillRgb(ps, {0.15, 0.20, 0.28});
            PdfDocumentWriter::drawText(ps, marginPt + 4.0,   cursorY - 7.0, truncStr(toPdfSafeAscii(ev.name, "Group"), 30), 7.5, false);
            PdfDocumentWriter::drawText(ps, marginPt + 190.0, cursorY - 7.0, fmtPdf(ev.totalPlusMm, 2), 7.5, false);
            PdfDocumentWriter::drawText(ps, marginPt + 275.0, cursorY - 7.0, fmtPdf(ev.totalMinusMm, 2), 7.5, false);
            PdfDocumentWriter::drawText(ps, marginPt + 365.0, cursorY - 7.0, (ev.diffMm >= 0.0 ? "+" : "") + fmtPdf(ev.diffMm, 2), 7.5, false);
            PdfDocumentWriter::drawText(ps, marginPt + 445.0, cursorY - 7.0, (ev.easePercent >= 0.0 ? "+" : "") + fmtPdf(ev.easePercent, 2) + "%", 7.5, false);
            cursorY -= rowH;
        }
    }

    return writer.buildBytes();
}

bool PdfExporter::exportPatternPdf(const std::string& filePath,
                                   const PatternDocument& doc,
                                   const PdfPatternOptions& opts,
                                   std::string* outError) {
    return detail::writeFileBytes(filePath, exportPatternPdfToBytes(doc, opts), outError);
}

bool PdfExporter::exportTechPackPdf(const std::string& filePath,
                                    const PatternDocument& doc,
                                    const PdfTechPackOptions& opts,
                                    std::string* outError) {
    return detail::writeFileBytes(filePath, exportTechPackPdfToBytes(doc, opts), outError);
}

} // namespace pds::io
