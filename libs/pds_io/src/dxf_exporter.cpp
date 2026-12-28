#include "pds_io/dxf_exporter.hpp"
#include "io_util.hpp"
#include "pds_geo/geo_seam.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace pds::io {

namespace {

using namespace pds::geo;

std::string fmtNum(double v) {
    if (!std::isfinite(v)) v = 0.0;
    if (std::fabs(v) < 1e-9) v = 0.0;
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4) << v;
    return oss.str();
}

void writePair(std::ostringstream& out, int code, const std::string& val) {
    out << code << "\r\n" << val << "\r\n";
}

void writePairInt(std::ostringstream& out, int code, int val) {
    out << code << "\r\n" << val << "\r\n";
}

void writePairDouble(std::ostringstream& out, int code, double val) {
    out << code << "\r\n" << fmtNum(val) << "\r\n";
}

void writeDxfHeader(std::ostringstream& out) {
    writePair(out, 0, "SECTION");
    writePair(out, 2, "HEADER");
    writePair(out, 9, "$ACADVER");
    writePair(out, 1, "AC1009");
    writePair(out, 9, "$INSUNITS");
    writePairInt(out, 70, 4); // 4 = Millimeters
    writePair(out, 0, "ENDSEC");
}

void writeLayerDef(std::ostringstream& out, const std::string& name, int color) {
    writePair(out, 0, "LAYER");
    writePair(out, 2, name);
    writePairInt(out, 70, 0);
    writePairInt(out, 62, color);
    writePair(out, 6, "CONTINUOUS");
}

void writeDxfTables(std::ostringstream& out, DxfExportFormat format) {
    writePair(out, 0, "SECTION");
    writePair(out, 2, "TABLES");
    writePair(out, 0, "TABLE");
    writePair(out, 2, "LAYER");
    writePairInt(out, 70, 8);
    if (format == DxfExportFormat::Aama) {
        writeLayerDef(out, "0", 7);
        writeLayerDef(out, "1", 7);   // boundary / sew
        writeLayerDef(out, "4", 1);   // notch
        writeLayerDef(out, "7", 3);   // grainline
        writeLayerDef(out, "8", 4);   // internal
        writeLayerDef(out, "11", 6);  // drill
        writeLayerDef(out, "14", 2);  // seam / cut outline
        writeLayerDef(out, "15", 5);  // text annotation
    } else {
        writeLayerDef(out, "0", 7);
        writeLayerDef(out, "CUT", 1);
        writeLayerDef(out, "SEW", 7);
        writeLayerDef(out, "NOTCH", 2);
        writeLayerDef(out, "GRAIN", 3);
        writeLayerDef(out, "INTERNAL", 4);
        writeLayerDef(out, "DRILL", 6);
        writeLayerDef(out, "TEXT", 5);
    }
    writePair(out, 0, "ENDTAB");
    writePair(out, 0, "ENDSEC");
}

void writeLineEntity(std::ostringstream& out, const std::string& layer, Vec2 a, Vec2 b) {
    writePair(out, 0, "LINE");
    writePair(out, 8, layer);
    writePairDouble(out, 10, a.x);
    writePairDouble(out, 20, a.y);
    writePairDouble(out, 30, 0.0);
    writePairDouble(out, 11, b.x);
    writePairDouble(out, 21, b.y);
    writePairDouble(out, 31, 0.0);
}

void writeCircleEntity(std::ostringstream& out, const std::string& layer, Vec2 center, double radius) {
    writePair(out, 0, "CIRCLE");
    writePair(out, 8, layer);
    writePairDouble(out, 10, center.x);
    writePairDouble(out, 20, center.y);
    writePairDouble(out, 30, 0.0);
    writePairDouble(out, 40, radius);
}

void writeTextEntity(std::ostringstream& out, const std::string& layer, Vec2 pos,
                     double height, double angleDeg, const std::string& text) {
    const std::string clean = detail::sanitizeSingleLine(text);
    if (clean.empty()) return;
    writePair(out, 0, "TEXT");
    writePair(out, 8, layer);
    writePairDouble(out, 10, pos.x);
    writePairDouble(out, 20, pos.y);
    writePairDouble(out, 30, 0.0);
    writePairDouble(out, 40, std::max(1.0, height));
    writePair(out, 1, clean);
    writePairDouble(out, 50, angleDeg);
}

void writePolylineContour(std::ostringstream& out, const std::string& layer,
                          const std::vector<ContourPoint>& pts, bool closed,
                          const Transform2D* tf = nullptr) {
    if (pts.size() < 2) return;
    writePair(out, 0, "POLYLINE");
    writePair(out, 8, layer);
    writePairInt(out, 66, 1); // vertices follow
    writePairInt(out, 70, closed ? 1 : 0);
    writePairDouble(out, 10, 0.0);
    writePairDouble(out, 20, 0.0);
    writePairDouble(out, 30, 0.0);
    for (const auto& pt : pts) {
        Vec2 p = tf ? tf->apply(pt.pos) : pt.pos;
        writePair(out, 0, "VERTEX");
        writePair(out, 8, layer);
        writePairDouble(out, 10, p.x);
        writePairDouble(out, 20, p.y);
        writePairDouble(out, 30, 0.0);
        int flag = 0;
        if (pt.isCurve) flag |= 1;
        if (pt.isGradeMark) flag |= 2;
        if (flag != 0) {
            writePairInt(out, 70, flag);
        }
    }
    writePair(out, 0, "SEQEND");
    writePair(out, 8, layer);
}

void writePolylineVec(std::ostringstream& out, const std::string& layer,
                      const std::vector<Vec2>& pts, bool closed,
                      const Transform2D* tf = nullptr) {
    if (pts.size() < 2) return;
    writePair(out, 0, "POLYLINE");
    writePair(out, 8, layer);
    writePairInt(out, 66, 1);
    writePairInt(out, 70, closed ? 1 : 0);
    writePairDouble(out, 10, 0.0);
    writePairDouble(out, 20, 0.0);
    writePairDouble(out, 30, 0.0);
    for (const auto& raw : pts) {
        Vec2 p = tf ? tf->apply(raw) : raw;
        writePair(out, 0, "VERTEX");
        writePair(out, 8, layer);
        writePairDouble(out, 10, p.x);
        writePairDouble(out, 20, p.y);
        writePairDouble(out, 30, 0.0);
    }
    writePair(out, 0, "SEQEND");
    writePair(out, 8, layer);
}

void writePieceEntities(std::ostringstream& out, const Piece& piece, DxfExportFormat format) {
    const bool aama = (format == DxfExportFormat::Aama);
    const std::string lBound = aama ? "1" : "SEW";
    const std::string lCut   = aama ? "14" : "CUT";
    const std::string lNotch = aama ? "4" : "NOTCH";
    const std::string lGrain = aama ? "7" : "GRAIN";
    const std::string lInt   = aama ? "8" : "INTERNAL";
    const std::string lDrill = aama ? "11" : "DRILL";
    const std::string lText  = aama ? "15" : "TEXT";

    const Transform2D* tf = &piece.transform;

    // Boundary / sew line
    if (piece.boundary.size() >= 3) {
        if (!aama && !piece.seamVisible) {
            writePolylineContour(out, lCut, piece.boundary, true, tf);
        } else {
            writePolylineContour(out, lBound, piece.boundary, true, tf);
        }
    }

    // Seam / cut outline
    if (piece.seamVisible && piece.boundary.size() >= 3) {
        std::vector<Vec2> seamPoly = piece.cachedSeamOutline;
        if (seamPoly.size() < 3) {
            seamPoly = computeSeamOutline(piece);
        }
        if (seamPoly.size() >= 3) {
            writePolylineVec(out, lCut, seamPoly, true, tf);
        }
    }

    // Notches
    for (const auto& n : piece.notches) {
        Vec2 inward{0.0, 1.0};
        Vec2 anchor = notchAnchorLocal(piece, n, &inward);
        Vec2 tip = anchor + inward * std::max(1.0, n.depthMm);
        writeLineEntity(out, lNotch, tf->apply(anchor), tf->apply(tip));
    }

    // Grainline
    if (piece.grainline.visible && (piece.grainline.end - piece.grainline.start).length() > 1e-3) {
        writeLineEntity(out, lGrain, tf->apply(piece.grainline.start), tf->apply(piece.grainline.end));
    }

    // Internals
    for (const auto& s : piece.internals) {
        if (s.points.size() >= 2) {
            writePolylineContour(out, lInt, s.points, s.closed, tf);
        }
    }

    // Drill holes
    for (const auto& h : piece.drillHoles) {
        writeCircleEntity(out, lDrill, tf->apply(h.pos), std::max(0.5, h.radiusMm));
    }

    // Metadata annotations
    const BBox lb = pieceLocalBBox(piece);
    const Vec2 center = lb.valid() ? lb.center() : Vec2{0.0, 0.0};
    const double textH = 10.0;
    const double angleDeg = piece.transform.rotationDeg();
    if (!piece.name.empty()) {
        writeTextEntity(out, lText, tf->apply(center + Vec2{0.0, 12.0}), textH, angleDeg,
                        "Piece Name: " + piece.name);
    }
    if (!piece.fabricType.empty()) {
        writeTextEntity(out, lText, tf->apply(center), textH * 0.85, angleDeg,
                        "Material: " + piece.fabricType);
    }
    writeTextEntity(out, lText, tf->apply(center + Vec2{0.0, -12.0}), textH * 0.85, angleDeg,
                    "Quantity: " + std::to_string(std::max(1, piece.quantityPerSet)));
    if (!piece.code.empty()) {
        writeTextEntity(out, lText, tf->apply(center + Vec2{0.0, -24.0}), textH * 0.8, angleDeg,
                        "Code: " + piece.code);
    }
    if (piece.isPairMirrored) {
        writeTextEntity(out, lText, tf->apply(center + Vec2{0.0, -36.0}), textH * 0.8, angleDeg,
                        "MirrorPair: 1");
    }

    // User text annotations
    for (const auto& t : piece.texts) {
        writeTextEntity(out, lText, tf->apply(t.pos), t.fontSizeMm,
                        t.angleDeg + angleDeg, t.text);
    }
}

std::string mapLayerForFormat(const std::string& rawLayer, int penNumber, DxfExportFormat format) {
    if (!rawLayer.empty()) {
        if (format == DxfExportFormat::Aama) {
            return rawLayer;
        }
        if (rawLayer == "1") return "SEW";
        if (rawLayer == "4") return "NOTCH";
        if (rawLayer == "7") return "GRAIN";
        if (rawLayer == "8") return "INTERNAL";
        if (rawLayer == "11") return "DRILL";
        if (rawLayer == "14") return "CUT";
        if (rawLayer == "15" || rawLayer == "19") return "TEXT";
        return rawLayer;
    }
    if (format == DxfExportFormat::Aama) {
        if (penNumber == 1) return "14";
        if (penNumber == 2) return "8";
        return "7";
    }
    if (penNumber == 1) return "CUT";
    if (penNumber == 2) return "INTERNAL";
    return "GRAIN";
}

} // namespace

std::string DxfExporter::exportDocumentToString(const PatternDocument& doc, DxfExportFormat format) {
    std::ostringstream out;
    writeDxfHeader(out);
    writeDxfTables(out, format);

    if (format == DxfExportFormat::Aama) {
        // Export each piece in its own named BLOCK and reference it via INSERT in ENTITIES
        writePair(out, 0, "SECTION");
        writePair(out, 2, "BLOCKS");
        for (size_t i = 0; i < doc.pieces.size(); ++i) {
            const std::string blockName = "PIECE_" + std::to_string(i + 1);
            writePair(out, 0, "BLOCK");
            writePair(out, 8, "0");
            writePair(out, 2, blockName);
            writePairInt(out, 70, 0);
            writePairDouble(out, 10, 0.0);
            writePairDouble(out, 20, 0.0);
            writePairDouble(out, 30, 0.0);
            writePieceEntities(out, doc.pieces[i], format);
            writePair(out, 0, "ENDBLK");
            writePair(out, 8, "0");
        }
        writePair(out, 0, "ENDSEC");

        writePair(out, 0, "SECTION");
        writePair(out, 2, "ENTITIES");
        for (size_t i = 0; i < doc.pieces.size(); ++i) {
            const std::string blockName = "PIECE_" + std::to_string(i + 1);
            writePair(out, 0, "INSERT");
            writePair(out, 8, "0");
            writePair(out, 2, blockName);
            writePairDouble(out, 10, 0.0);
            writePairDouble(out, 20, 0.0);
            writePairDouble(out, 30, 0.0);
        }
        writePair(out, 0, "ENDSEC");
    } else {
        writePair(out, 0, "SECTION");
        writePair(out, 2, "BLOCKS");
        writePair(out, 0, "ENDSEC");

        writePair(out, 0, "SECTION");
        writePair(out, 2, "ENTITIES");
        for (const auto& piece : doc.pieces) {
            writePieceEntities(out, piece, format);
        }
        writePair(out, 0, "ENDSEC");
    }

    writePair(out, 0, "EOF");
    return out.str();
}

bool DxfExporter::exportDocument(const std::string& filePath,
                                 const PatternDocument& doc,
                                 DxfExportFormat format,
                                 std::string* outError) {
    const std::string content = exportDocumentToString(doc, format);
    return detail::writeFileBytes(filePath, content, outError);
}

bool DxfExporter::exportSheet(const std::string& filePath,
                              const ExportSheet& sheet,
                              DxfExportFormat format,
                              std::string* outError) {
    std::ostringstream out;
    writeDxfHeader(out);
    writeDxfTables(out, format);

    writePair(out, 0, "SECTION");
    writePair(out, 2, "BLOCKS");
    writePair(out, 0, "ENDSEC");

    writePair(out, 0, "SECTION");
    writePair(out, 2, "ENTITIES");

    if (sheet.widthMm > 0.0 && sheet.lengthMm > 0.0) {
        const std::vector<Vec2> frame = {
            {0.0, 0.0}, {sheet.lengthMm, 0.0},
            {sheet.lengthMm, sheet.widthMm}, {0.0, sheet.widthMm}
        };
        writePolylineVec(out, format == DxfExportFormat::Aama ? "14" : "BORDER", frame, true);
    }

    for (const auto& poly : sheet.polylines) {
        if (poly.points.size() < 2) continue;
        const std::string layer = mapLayerForFormat(poly.layer, poly.penNumber, format);
        writePolylineVec(out, layer, poly.points, poly.closed);
    }

    for (const auto& t : sheet.texts) {
        const std::string layer = mapLayerForFormat(t.layer.empty() ? "15" : t.layer, t.penNumber, format);
        writeTextEntity(out, layer, t.pos, t.heightMm, t.angleDeg, t.text);
    }

    writePair(out, 0, "ENDSEC");
    writePair(out, 0, "EOF");
    return detail::writeFileBytes(filePath, out.str(), outError);
}

} // namespace pds::io
