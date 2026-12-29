#include "pds_io/svg_exporter.hpp"
#include "io_util.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_seam.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace pds::io {

namespace {

using namespace pds::geo;

std::string xmlEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '\"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string fmtNum(double v, int prec = 2) {
    if (!std::isfinite(v)) v = 0.0;
    if (std::fabs(v) < 1e-9) v = 0.0;
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

std::string fabricColorHex(const PatternDocument& doc, const std::string& fabric) {
    auto it = doc.fabricColors.find(fabric);
    if (it != doc.fabricColors.end() && it->second.size() == 7 && it->second[0] == '#') {
        return it->second;
    }
    if (fabric == "主布" || fabric == "Main" || fabric == "Shell") return "#2563EB";
    if (fabric == "里布" || fabric == "Lining") return "#059669";
    if (fabric == "粘合衬" || fabric == "Interlining") return "#D97706";
    if (fabric == "配色布" || fabric == "Contrast") return "#7C3AED";
    if (fabric == "罗纹" || fabric == "Rib") return "#DB2777";

    // Deterministic industrial palette fallback
    static const char* kPalette[] = {
        "#2563EB", "#059669", "#D97706", "#7C3AED", "#0891B2", "#DC2626", "#4F46E5", "#65A30D"
    };
    size_t h = 0;
    for (unsigned char c : fabric) h = h * 131 + c;
    return kPalette[h % 8];
}

struct SvgMapper {
    double minX = 0.0;
    double maxY = 0.0;
    double offsetX = 0.0;
    double offsetY = 0.0;
    double scale = 1.0;

    Vec2 map(Vec2 world) const {
        return {
            offsetX + (world.x - minX) * scale,
            offsetY + (maxY - world.y) * scale
        };
    }
};

std::string buildPathData(const std::vector<Vec2>& pts, bool closed, const SvgMapper& m) {
    if (pts.size() < 2) return {};
    std::ostringstream d;
    bool first = true;
    for (const auto& wp : pts) {
        if (!wp.isFinite()) continue;
        Vec2 sp = m.map(wp);
        d << (first ? "M " : " L ") << fmtNum(sp.x) << " " << fmtNum(sp.y);
        first = false;
    }
    if (closed && !first) d << " Z";
    return d.str();
}

std::vector<const Piece*> collectExportPieces(const PatternDocument& doc, bool onlyVisible) {
    std::vector<const Piece*> out;
    out.reserve(doc.pieces.size());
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

BBox computePiecesWorldBBox(const std::vector<const Piece*>& pieces) {
    BBox bb;
    for (const Piece* p : pieces) {
        bb.expand(pieceWorldBBox(*p));
    }
    if (!bb.valid()) {
        bb.minX = 0.0; bb.minY = 0.0; bb.maxX = 200.0; bb.maxY = 200.0;
    }
    return bb;
}

void emitPieceSvg(std::ostringstream& out,
                  const PatternDocument& doc,
                  const Piece& piece,
                  const SvgMapper& m,
                  const SvgExportOptions& opts,
                  double strokeScale) {
    const std::string color = fabricColorHex(doc, piece.fabricType);
    const std::string textMain = opts.darkBackground ? "#E5E7EB" : "#111827";
    const std::string textSub  = opts.darkBackground ? "#9CA3AF" : "#4B5563";
    const std::string seamCol  = opts.darkBackground ? "#F59E0B" : "#EA580C";
    const std::string notchCol = opts.darkBackground ? "#F87171" : "#DC2626";
    const std::string grainCol = opts.darkBackground ? "#34D399" : "#047857";
    const std::string drillCol = opts.darkBackground ? "#C084FC" : "#7C3AED";
    const double sw = std::max(0.2, opts.strokeWidthMm * strokeScale);

    out << "  <g id=\"piece-" << piece.id << "\" data-name=\"" << xmlEscape(piece.name)
        << "\" data-fabric=\"" << xmlEscape(piece.fabricType) << "\">\n";

    // Sew & Cut world polygons
    const auto sewPoly = pieceWorldSewPolygon(piece, 0.35);
    const auto cutPoly = pieceWorldCutPolygon(piece, 0.35);

    // 1. Fabric fill + sew/primary contour
    if (sewPoly.size() >= 3) {
        const std::string d = buildPathData(sewPoly, true, m);
        out << "    <path d=\"" << d << "\" fill=\""
            << (opts.includeFabricFill ? color : "none")
            << "\" fill-opacity=\"" << (opts.includeFabricFill ? (opts.darkBackground ? "0.18" : "0.12") : "0")
            << "\" stroke=\"" << color << "\" stroke-width=\"" << fmtNum(sw * 1.35)
            << "\" stroke-linejoin=\"round\"/>\n";
    }

    // 2. Seam / cut dashed outline
    if (opts.includeSeamOutline && piece.seamVisible && cutPoly.size() >= 3) {
        const std::string d = buildPathData(cutPoly, true, m);
        out << "    <path d=\"" << d << "\" fill=\"none\" stroke=\"" << seamCol
            << "\" stroke-width=\"" << fmtNum(sw * 1.0)
            << "\" stroke-dasharray=\"" << fmtNum(4.0 * strokeScale) << " " << fmtNum(2.4 * strokeScale)
            << "\" stroke-linejoin=\"round\"/>\n";
    }

    // 3. Track lines (ghost comparison snapshots)
    if (opts.includeInternals && !piece.trackLines.empty()) {
        for (const auto& tl : piece.trackLines) {
            if (tl.localPolyline.size() < 2) continue;
            std::vector<Vec2> wp;
            wp.reserve(tl.localPolyline.size());
            for (const auto& pt : tl.localPolyline) wp.push_back(piece.transform.apply(pt));
            out << "    <path d=\"" << buildPathData(wp, tl.closed, m)
                << "\" fill=\"none\" stroke=\"#94A3B8\" stroke-width=\"" << fmtNum(sw * 0.75)
                << "\" stroke-dasharray=\"" << fmtNum(2.0 * strokeScale) << " " << fmtNum(2.0 * strokeScale)
                << "\" opacity=\"0.75\"/>\n";
        }
    }

    // 4. Internal shapes (differentiated by InternalKind)
    if (opts.includeInternals) {
        for (const auto& s : piece.internals) {
            auto localPts = tessellateBoundary(s.points, s.closed, 0.35);
            if (localPts.size() < 2) continue;
            std::vector<Vec2> wp;
            wp.reserve(localPts.size());
            for (const auto& lp : localPts) wp.push_back(piece.transform.apply(lp));

            std::string stroke = "#0D9488";
            std::string dash;
            switch (s.kind) {
                case InternalKind::Dart:
                    stroke = opts.darkBackground ? "#C084FC" : "#7E22CE";
                    dash = fmtNum(3.0 * strokeScale) + " " + fmtNum(1.8 * strokeScale);
                    break;
                case InternalKind::PleatLine:
                    stroke = opts.darkBackground ? "#38BDF8" : "#0284C7";
                    dash = fmtNum(4.5 * strokeScale) + " " + fmtNum(2.0 * strokeScale);
                    break;
                case InternalKind::Cutout:
                    stroke = opts.darkBackground ? "#FB7185" : "#E11D48";
                    break;
                case InternalKind::Reference:
                    stroke = "#64748B";
                    dash = fmtNum(1.5 * strokeScale) + " " + fmtNum(1.8 * strokeScale);
                    break;
                case InternalKind::InternalLine:
                default:
                    stroke = opts.darkBackground ? "#2DD4BF" : "#0F766E";
                    break;
            }
            out << "    <path d=\"" << buildPathData(wp, s.closed, m)
                << "\" fill=\"none\" stroke=\"" << stroke
                << "\" stroke-width=\"" << fmtNum(sw * 0.9) << "\"";
            if (!dash.empty()) out << " stroke-dasharray=\"" << dash << "\"";
            out << "/>\n";
        }
    }

    // 5. All 6 Notch types (Slit / VNotch / TNotch / Castle / UNotch / LNotch)
    if (opts.includeNotches) {
        for (const auto& n : piece.notches) {
            auto localPolys = notchLocalPolylines(piece, n, false);
            for (const auto& lp : localPolys) {
                if (lp.size() < 2) continue;
                std::vector<Vec2> wp;
                wp.reserve(lp.size());
                for (const auto& pt : lp) wp.push_back(piece.transform.apply(pt));
                out << "    <path d=\"" << buildPathData(wp, false, m)
                    << "\" fill=\"none\" stroke=\"" << notchCol
                    << "\" stroke-width=\"" << fmtNum(sw * 1.1)
                    << "\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n";
            }
        }
    }

    // 6. Drill holes (circle + crosshair)
    if (opts.includeDrills) {
        for (const auto& h : piece.drillHoles) {
            Vec2 c = m.map(piece.transform.apply(h.pos));
            double r = std::max(0.8, h.radiusMm * m.scale);
            double arm = r * 1.8;
            out << "    <circle cx=\"" << fmtNum(c.x) << "\" cy=\"" << fmtNum(c.y)
                << "\" r=\"" << fmtNum(r) << "\" fill=\"none\" stroke=\"" << drillCol
                << "\" stroke-width=\"" << fmtNum(sw * 0.95) << "\"/>\n";
            out << "    <path d=\"M " << fmtNum(c.x - arm) << " " << fmtNum(c.y)
                << " L " << fmtNum(c.x + arm) << " " << fmtNum(c.y)
                << " M " << fmtNum(c.x) << " " << fmtNum(c.y - arm)
                << " L " << fmtNum(c.x) << " " << fmtNum(c.y + arm)
                << "\" stroke=\"" << drillCol << "\" stroke-width=\"" << fmtNum(sw * 0.65) << "\"/>\n";
        }
    }

    // 7. Grainline with directional arrowheads
    if (opts.includeGrainline && piece.grainline.visible) {
        Vec2 gs = m.map(piece.transform.apply(piece.grainline.start));
        Vec2 ge = m.map(piece.transform.apply(piece.grainline.end));
        Vec2 diff = ge - gs;
        double len = diff.length();
        if (len > 1.0) {
            Vec2 dir = diff / len;
            Vec2 perp{-dir.y, dir.x};
            double head = std::clamp(len * 0.11, 2.5 * strokeScale, 8.0 * strokeScale);
            double wing = head * 0.48;

            out << "    <line x1=\"" << fmtNum(gs.x) << "\" y1=\"" << fmtNum(gs.y)
                << "\" x2=\"" << fmtNum(ge.x) << "\" y2=\"" << fmtNum(ge.y)
                << "\" stroke=\"" << grainCol << "\" stroke-width=\"" << fmtNum(sw * 0.95) << "\"/>\n";

            // End arrowhead (always drawn)
            Vec2 e1 = ge - dir * head + perp * wing;
            Vec2 e2 = ge - dir * head - perp * wing;
            out << "    <path d=\"M " << fmtNum(e1.x) << " " << fmtNum(e1.y)
                << " L " << fmtNum(ge.x) << " " << fmtNum(ge.y)
                << " L " << fmtNum(e2.x) << " " << fmtNum(e2.y)
                << "\" fill=\"none\" stroke=\"" << grainCol << "\" stroke-width=\"" << fmtNum(sw * 0.95) << "\"/>\n";

            // Start arrowhead for bidirectional / 90-deg constraints
            if (piece.grainline.constraint != GrainConstraint::Lock0) {
                Vec2 s1 = gs + dir * head + perp * wing;
                Vec2 s2 = gs + dir * head - perp * wing;
                out << "    <path d=\"M " << fmtNum(s1.x) << " " << fmtNum(s1.y)
                    << " L " << fmtNum(gs.x) << " " << fmtNum(gs.y)
                    << " L " << fmtNum(s2.x) << " " << fmtNum(s2.y)
                    << "\" fill=\"none\" stroke=\"" << grainCol << "\" stroke-width=\"" << fmtNum(sw * 0.95) << "\"/>\n";
            }
            if (piece.grainline.constraint == GrainConstraint::Allow90) {
                Vec2 mid = (gs + ge) * 0.5;
                Vec2 p1 = mid + perp * (head * 0.7);
                Vec2 p2 = mid - perp * (head * 0.7);
                out << "    <line x1=\"" << fmtNum(p1.x) << "\" y1=\"" << fmtNum(p1.y)
                    << "\" x2=\"" << fmtNum(p2.x) << "\" y2=\"" << fmtNum(p2.y)
                    << "\" stroke=\"" << grainCol << "\" stroke-width=\"" << fmtNum(sw * 0.85) << "\"/>\n";
            }
        }
    }

    // 8. Piece title, fabric/qty, net area & custom text annotations
    if (opts.includeAnnotations) {
        const BBox lb = pieceLocalBBox(piece);
        const Vec2 center = m.map(piece.transform.apply(lb.valid() ? lb.center() : Vec2{}));
        const double pieceSpan = std::max(10.0, std::min(lb.width(), lb.height()) * m.scale);
        const double fontSize = std::clamp(pieceSpan * 0.085, 3.2 * strokeScale, 12.0 * strokeScale);
        const double areaCm2 = pieceNetAreaMm2(piece) / 100.0;

        std::string title = piece.name;
        if (!piece.code.empty()) title = "[" + piece.code + "] " + title;
        std::string sub = piece.fabricType + " x" + std::to_string(std::max(1, piece.quantityPerSet));
        if (piece.isPairMirrored) sub += " (L/R)";
        sub += " | " + fmtNum(areaCm2, 1) + " cm²";

        out << "    <text x=\"" << fmtNum(center.x) << "\" y=\"" << fmtNum(center.y - fontSize * 0.25)
            << "\" text-anchor=\"middle\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\""
            << " font-size=\"" << fmtNum(fontSize) << "\" font-weight=\"600\" fill=\"" << textMain << "\">"
            << xmlEscape(title) << "</text>\n";
        out << "    <text x=\"" << fmtNum(center.x) << "\" y=\"" << fmtNum(center.y + fontSize * 1.05)
            << "\" text-anchor=\"middle\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\""
            << " font-size=\"" << fmtNum(fontSize * 0.78) << "\" fill=\"" << textSub << "\">"
            << xmlEscape(sub) << "</text>\n";

        for (const auto& t : piece.texts) {
            Vec2 tp = m.map(piece.transform.apply(t.pos));
            double fs = std::max(2.5, t.fontSizeMm * m.scale * 0.8);
            double ang = -(t.angleDeg + piece.transform.rotationDeg());
            out << "    <text x=\"" << fmtNum(tp.x) << "\" y=\"" << fmtNum(tp.y)
                << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\""
                << " font-size=\"" << fmtNum(fs) << "\" fill=\"" << textSub << "\"";
            if (std::fabs(ang) > 0.05) {
                out << " transform=\"rotate(" << fmtNum(ang, 1) << " " << fmtNum(tp.x) << " " << fmtNum(tp.y) << ")\"";
            }
            out << ">" << xmlEscape(t.text) << "</text>\n";
        }
    }

    out << "  </g>\n";
}

} // namespace

std::string SvgExporter::exportDocumentToString(const PatternDocument& doc, const SvgExportOptions& opts) {
    const auto pieces = collectExportPieces(doc, opts.onlyVisiblePieces);
    const BBox wb = computePiecesWorldBBox(pieces);
    const double scale = (opts.scale > 0.0 && std::isfinite(opts.scale)) ? opts.scale : 1.0;
    const double margin = std::max(5.0, opts.marginMm) * scale;
    const double footerH = opts.includeLegendAndScaleBar ? (46.0 * scale) : 0.0;

    const double contentW = std::max(20.0, wb.width() * scale);
    const double contentH = std::max(20.0, wb.height() * scale);
    const double svgW = contentW + margin * 2.0;
    const double svgH = contentH + margin * 2.0 + footerH;

    SvgMapper mapper;
    mapper.minX = wb.minX;
    mapper.maxY = wb.maxY;
    mapper.offsetX = margin;
    mapper.offsetY = margin;
    mapper.scale = scale;

    const std::string bg = opts.darkBackground ? "#111827" : "#FFFFFF";
    const std::string borderCol = opts.darkBackground ? "#334155" : "#CBD5E1";
    const std::string textCol = opts.darkBackground ? "#E2E8F0" : "#1E293B";
    const std::string subCol = opts.darkBackground ? "#94A3B8" : "#475569";

    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << fmtNum(svgW) << "mm\" height=\""
        << fmtNum(svgH) << "mm\" viewBox=\"0 0 " << fmtNum(svgW) << " " << fmtNum(svgH) << "\">\n";
    out << "  <title>" << xmlEscape(doc.styleName) << " - PatternStudio PDS</title>\n";
    out << "  <rect x=\"0\" y=\"0\" width=\"" << fmtNum(svgW) << "\" height=\"" << fmtNum(svgH)
        << "\" fill=\"" << bg << "\"/>\n";

    // Render all pieces
    for (const Piece* p : pieces) {
        emitPieceSvg(out, doc, *p, mapper, opts, scale);
    }

    // Legend & metric scale bar
    if (opts.includeLegendAndScaleBar) {
        const double barTop = contentH + margin * 1.4;
        const double fs = std::max(6.5, 9.0 * scale);
        out << "  <g id=\"legend-and-scale\">\n";
        out << "    <line x1=\"" << fmtNum(margin) << "\" y1=\"" << fmtNum(barTop)
            << "\" x2=\"" << fmtNum(svgW - margin) << "\" y2=\"" << fmtNum(barTop)
            << "\" stroke=\"" << borderCol << "\" stroke-width=\"" << fmtNum(0.6 * scale) << "\"/>\n";

        // Metric scale bar (100 mm or 50 mm depending on canvas width)
        double barMm = (wb.width() >= 250.0) ? 100.0 : 50.0;
        double barLen = barMm * scale;
        double sx = margin;
        double sy = barTop + 14.0 * scale;
        double tickH = 5.0 * scale;
        out << "    <path d=\"M " << fmtNum(sx) << " " << fmtNum(sy - tickH)
            << " L " << fmtNum(sx) << " " << fmtNum(sy)
            << " L " << fmtNum(sx + barLen) << " " << fmtNum(sy)
            << " L " << fmtNum(sx + barLen) << " " << fmtNum(sy - tickH)
            << " M " << fmtNum(sx + barLen * 0.5) << " " << fmtNum(sy - tickH * 0.7)
            << " L " << fmtNum(sx + barLen * 0.5) << " " << fmtNum(sy)
            << "\" fill=\"none\" stroke=\"" << textCol << "\" stroke-width=\"" << fmtNum(0.9 * scale) << "\"/>\n";
        out << "    <text x=\"" << fmtNum(sx) << "\" y=\"" << fmtNum(sy + fs * 1.2)
            << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\""
            << fmtNum(fs * 0.85) << "\" fill=\"" << subCol << "\">0</text>\n";
        out << "    <text x=\"" << fmtNum(sx + barLen) << "\" y=\"" << fmtNum(sy + fs * 1.2)
            << "\" text-anchor=\"end\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\""
            << fmtNum(fs * 0.85) << "\" fill=\"" << subCol << "\">" << fmtNum(barMm, 0) << " mm (1:"
            << fmtNum(1.0 / scale, 2) << ")</text>\n";

        // Fabric color swatches
        const auto summaries = computeFabricAreaSummaries(doc);
        double lx = sx + barLen + 26.0 * scale;
        double ly = barTop + 10.0 * scale;
        for (const auto& s : summaries) {
            const std::string fc = fabricColorHex(doc, s.fabricType);
            out << "    <rect x=\"" << fmtNum(lx) << "\" y=\"" << fmtNum(ly)
                << "\" width=\"" << fmtNum(10.0 * scale) << "\" height=\"" << fmtNum(10.0 * scale)
                << "\" rx=\"" << fmtNum(1.5 * scale) << "\" fill=\"" << fc << "\" fill-opacity=\"0.35\""
                << " stroke=\"" << fc << "\" stroke-width=\"" << fmtNum(0.8 * scale) << "\"/>\n";
            std::string lbl = s.fabricType + " (" + std::to_string(s.pieceCount) + "片, "
                            + fmtNum(s.netAreaM2, 3) + " m²)";
            out << "    <text x=\"" << fmtNum(lx + 14.0 * scale) << "\" y=\"" << fmtNum(ly + 8.5 * scale)
                << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\""
                << fmtNum(fs * 0.9) << "\" fill=\"" << textCol << "\">" << xmlEscape(lbl) << "</text>\n";
            lx += std::max(115.0 * scale, static_cast<double>(lbl.size()) * fs * 0.55);
            if (lx > svgW - margin - 90.0 * scale) {
                lx = sx + barLen + 26.0 * scale;
                ly += 16.0 * scale;
            }
        }
        out << "  </g>\n";
    }

    out << "</svg>\n";
    return out.str();
}

std::string SvgExporter::exportTechPackSvgToString(const PatternDocument& doc, const SvgExportOptions& opts) {
    // A4 Landscape industrial tech-pack layout: 297 x 210 mm
    const double pageW = 297.0;
    const double pageH = 210.0;
    const double pad = 10.0;
    const auto pieces = collectExportPieces(doc, opts.onlyVisiblePieces);
    const BBox wb = computePiecesWorldBBox(pieces);
    const auto summaries = computeFabricAreaSummaries(doc);

    const std::string bg = opts.darkBackground ? "#0F172A" : "#FFFFFF";
    const std::string cardBg = opts.darkBackground ? "#1E293B" : "#F8FAFC";
    const std::string borderCol = opts.darkBackground ? "#334155" : "#CBD5E1";
    const std::string textCol = opts.darkBackground ? "#F1F5F9" : "#0F172A";
    const std::string subCol = opts.darkBackground ? "#94A3B8" : "#475569";

    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"297mm\" height=\"210mm\" viewBox=\"0 0 297 210\">\n";
    out << "  <title>" << xmlEscape(doc.styleName) << " - Tech Pack</title>\n";
    out << "  <rect x=\"0\" y=\"0\" width=\"297\" height=\"210\" fill=\"" << bg << "\"/>\n";

    // Header Banner
    out << "  <rect x=\"" << pad << "\" y=\"" << pad << "\" width=\"" << (pageW - 2 * pad)
        << "\" height=\"20\" rx=\"2\" fill=\"" << cardBg << "\" stroke=\"" << borderCol << "\" stroke-width=\"0.4\"/>\n";
    out << "  <text x=\"" << (pad + 5) << "\" y=\"" << (pad + 8.5)
        << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"6.2\" font-weight=\"700\" fill=\""
        << textCol << "\">PatternStudio PDS 工业工艺单 | " << xmlEscape(doc.styleName) << "</text>\n";
    double totalNetM2 = 0.0, totalCutM2 = 0.0;
    for (const auto& s : summaries) { totalNetM2 += s.netAreaM2; totalCutM2 += s.cutAreaM2; }
    std::string meta = "版师: " + (doc.designer.empty() ? "-" : doc.designer)
                     + "  |  裁片数: " + std::to_string(doc.pieces.size())
                     + "  |  净面积: " + fmtNum(totalNetM2, 3) + " m²"
                     + "  |  毛面积: " + fmtNum(totalCutM2, 3) + " m²"
                     + "  |  POM测点: " + std::to_string(doc.pomItems.size());
    out << "  <text x=\"" << (pad + 5) << "\" y=\"" << (pad + 15.5)
        << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"3.6\" fill=\""
        << subCol << "\">" << xmlEscape(meta) << "</text>\n";

    // Left Viewport: Pattern Layout Preview (x=10..185, y=34..198)
    const double vx = pad;
    const double vy = 34.0;
    const double vw = 175.0;
    const double vh = 164.0;
    out << "  <rect x=\"" << vx << "\" y=\"" << vy << "\" width=\"" << vw << "\" height=\"" << vh
        << "\" rx=\"1.5\" fill=\"" << bg << "\" stroke=\"" << borderCol << "\" stroke-width=\"0.4\"/>\n";

    const double innerPad = 8.0;
    const double fitScale = std::min((vw - 2 * innerPad) / std::max(1.0, wb.width()),
                                     (vh - 2 * innerPad) / std::max(1.0, wb.height()));
    const double drawnW = wb.width() * fitScale;
    const double drawnH = wb.height() * fitScale;

    SvgMapper mapper;
    mapper.minX = wb.minX;
    mapper.maxY = wb.maxY;
    mapper.scale = fitScale;
    mapper.offsetX = vx + (vw - drawnW) * 0.5;
    mapper.offsetY = vy + (vh - drawnH) * 0.5;

    SvgExportOptions previewOpts = opts;
    previewOpts.strokeWidthMm = 0.35;
    for (const Piece* p : pieces) {
        emitPieceSvg(out, doc, *p, mapper, previewOpts, 0.55);
    }

    // Scale label inside viewport
    out << "  <text x=\"" << (vx + vw - 4) << "\" y=\"" << (vy + vh - 3)
        << "\" text-anchor=\"end\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"3.1\" fill=\""
        << subCol << "\">缩放比例 1:" << fmtNum(1.0 / std::max(1e-6, fitScale), 2) << "</text>\n";

    // Right Column: Fabric Summary + BOM + POM (x=189..287, y=34..198)
    const double rx = 189.0;
    const double rw = pageW - pad - rx;
    double ry = vy;

    // Fabric Summary Card
    out << "  <rect x=\"" << rx << "\" y=\"" << ry << "\" width=\"" << rw << "\" height=\"38\" rx=\"1.5\" fill=\""
        << cardBg << "\" stroke=\"" << borderCol << "\" stroke-width=\"0.35\"/>\n";
    out << "  <text x=\"" << (rx + 3) << "\" y=\"" << (ry + 5.5)
        << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"3.8\" font-weight=\"700\" fill=\""
        << textCol << "\">分面料面积统计</text>\n";
    double ty = ry + 11.0;
    for (size_t i = 0; i < summaries.size() && i < 5; ++i) {
        const auto& s = summaries[i];
        const std::string fc = fabricColorHex(doc, s.fabricType);
        out << "  <rect x=\"" << (rx + 3) << "\" y=\"" << (ty - 2.6) << "\" width=\"3\" height=\"3\" fill=\"" << fc << "\"/>\n";
        std::string row = s.fabricType + " (" + std::to_string(s.totalPiecesPerSet) + "片) 净"
                        + fmtNum(s.netAreaM2, 3) + " / 毛" + fmtNum(s.cutAreaM2, 3) + " m²";
        out << "  <text x=\"" << (rx + 8) << "\" y=\"" << ty
            << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"3.0\" fill=\""
            << textCol << "\">" << xmlEscape(row) << "</text>\n";
        ty += 5.2;
    }

    // Piece BOM Card
    ry += 42.0;
    const double bomH = doc.pomItems.empty() ? 122.0 : 68.0;
    out << "  <rect x=\"" << rx << "\" y=\"" << ry << "\" width=\"" << rw << "\" height=\"" << bomH
        << "\" rx=\"1.5\" fill=\"" << cardBg << "\" stroke=\"" << borderCol << "\" stroke-width=\"0.35\"/>\n";
    out << "  <text x=\"" << (rx + 3) << "\" y=\"" << (ry + 5.5)
        << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"3.8\" font-weight=\"700\" fill=\""
        << textCol << "\">BOM 裁片清单</text>\n";
    ty = ry + 11.0;
    const int maxBomRows = doc.pomItems.empty() ? 22 : 11;
    for (size_t i = 0; i < doc.pieces.size() && static_cast<int>(i) < maxBomRows; ++i) {
        const auto& p = doc.pieces[i];
        std::string row = std::to_string(i + 1) + ". " + p.name + " [" + p.fabricType + "] x"
                        + std::to_string(std::max(1, p.quantityPerSet)) + " ("
                        + fmtNum(pieceNetAreaMm2(p) / 100.0, 1) + "cm²)";
        out << "  <text x=\"" << (rx + 3) << "\" y=\"" << ty
            << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"2.9\" fill=\""
            << subCol << "\">" << xmlEscape(row) << "</text>\n";
        ty += 4.8;
    }

    // POM Table Card (if present)
    if (!doc.pomItems.empty()) {
        ry += bomH + 4.0;
        const double pomH = (vy + vh) - ry;
        out << "  <rect x=\"" << rx << "\" y=\"" << ry << "\" width=\"" << rw << "\" height=\"" << pomH
            << "\" rx=\"1.5\" fill=\"" << cardBg << "\" stroke=\"" << borderCol << "\" stroke-width=\"0.35\"/>\n";
        out << "  <text x=\"" << (rx + 3) << "\" y=\"" << (ry + 5.5)
            << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"3.8\" font-weight=\"700\" fill=\""
            << textCol << "\">单码 POM 尺寸与公差</text>\n";
        ty = ry + 11.0;
        for (size_t i = 0; i < doc.pomItems.size() && ty < (ry + pomH - 2.0); ++i) {
            const auto& item = doc.pomItems[i];
            double meas = evaluatePomItem(doc, item);
            if (meas <= 0.0 && item.measuredMm > 0.0) meas = item.measuredMm;
            const bool pass = std::fabs(meas - item.targetMm) <= std::fabs(item.toleranceMm) + 1e-6;
            std::string row = item.code + " " + item.nameZh + ": " + fmtNum(meas, 1)
                            + " / " + fmtNum(item.targetMm, 1) + " [" + (pass ? "PASS" : "FAIL") + "]";
            out << "  <text x=\"" << (rx + 3) << "\" y=\"" << ty
                << "\" font-family=\"Microsoft YaHei UI, Segoe UI, Arial, sans-serif\" font-size=\"2.9\" fill=\""
                << (pass ? "#10B981" : "#EF4444") << "\">" << xmlEscape(row) << "</text>\n";
            ty += 4.8;
        }
    }

    out << "</svg>\n";
    return out.str();
}

bool SvgExporter::exportDocument(const std::string& filePath,
                                 const PatternDocument& doc,
                                 const SvgExportOptions& opts,
                                 std::string* outError) {
    return detail::writeFileBytes(filePath, exportDocumentToString(doc, opts), outError);
}

bool SvgExporter::exportTechPackSvg(const std::string& filePath,
                                    const PatternDocument& doc,
                                    const SvgExportOptions& opts,
                                    std::string* outError) {
    return detail::writeFileBytes(filePath, exportTechPackSvgToString(doc, opts), outError);
}

} // namespace pds::io
