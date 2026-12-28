#include "pds_nesting/nesting_exporter.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_seam.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace pds::nesting {
namespace {

using pds::geo::BBox;
using pds::geo::GrainConstraint;
using pds::geo::NotchType;
using pds::geo::Piece;
using pds::geo::Vec2;

namespace fs = std::filesystem;

fs::path utf8Path(const std::string& s) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string toUtf8(const fs::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string sanitizeFilename(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    return out.empty() ? std::string("未命名") : out;
}

void appendTransformed(std::vector<Vec2>& dst,
                       const std::vector<Vec2>& localPts,
                       const pds::geo::Transform2D& tf) {
    dst.reserve(dst.size() + localPts.size());
    for (const auto& p : localPts) {
        dst.push_back(tf.apply(p));
    }
}

void addNotchPolylines(const Piece& src,
                       const pds::geo::Notch& notch,
                       const pds::geo::Transform2D& tf,
                       pds::io::ExportSheet& sheet) {
    Vec2 inward;
    pds::geo::notchAnchorLocal(src, notch, &inward);
    Vec2 tipBase = pds::geo::projectNotchToSeam(src, notch);
    if (inward.lengthSq() < 1e-12) inward = {0.0, 1.0};
    Vec2 tangent{-inward.y, inward.x};
    double depth = std::max(1.0, notch.depthMm);
    double halfW = std::max(0.5, notch.widthMm * 0.5);

    auto makeItem = [&]() {
        pds::io::ExportPolylineItem item;
        item.closed = false;
        item.layer = "4";
        item.penNumber = 2;
        return item;
    };

    switch (notch.type) {
        case NotchType::VNotch: {
            auto item = makeItem();
            item.points = {
                tf.apply(tipBase + tangent * halfW),
                tf.apply(tipBase + inward * depth),
                tf.apply(tipBase - tangent * halfW)
            };
            sheet.polylines.push_back(std::move(item));
            break;
        }
        case NotchType::TNotch: {
            auto stem = makeItem();
            stem.points = {
                tf.apply(tipBase),
                tf.apply(tipBase + inward * depth)
            };
            sheet.polylines.push_back(std::move(stem));

            auto bar = makeItem();
            Vec2 endPt = tipBase + inward * depth;
            bar.points = {
                tf.apply(endPt - tangent * halfW),
                tf.apply(endPt + tangent * halfW)
            };
            sheet.polylines.push_back(std::move(bar));
            break;
        }
        case NotchType::Castle: {
            auto item = makeItem();
            item.points = {
                tf.apply(tipBase - tangent * halfW),
                tf.apply(tipBase - tangent * halfW + inward * depth),
                tf.apply(tipBase + tangent * halfW + inward * depth),
                tf.apply(tipBase + tangent * halfW)
            };
            sheet.polylines.push_back(std::move(item));
            break;
        }
        case NotchType::Slit:
        default: {
            auto item = makeItem();
            item.points = {
                tf.apply(tipBase),
                tf.apply(tipBase + inward * depth)
            };
            sheet.polylines.push_back(std::move(item));
            break;
        }
    }
}

void addDrillHolePolylines(const pds::geo::DrillHole& hole,
                           const pds::geo::Transform2D& tf,
                           pds::io::ExportSheet& sheet) {
    double r = std::max(0.5, hole.radiusMm);
    constexpr int kSegs = 16;
    pds::io::ExportPolylineItem circle;
    circle.closed = true;
    circle.layer = "11";
    circle.penNumber = 2;
    circle.points.reserve(kSegs);
    for (int i = 0; i < kSegs; ++i) {
        double a = (2.0 * pds::geo::kPi * i) / kSegs;
        circle.points.push_back(tf.apply(hole.pos + Vec2{std::cos(a) * r, std::sin(a) * r}));
    }
    sheet.polylines.push_back(std::move(circle));

    pds::io::ExportPolylineItem crossH;
    crossH.closed = false;
    crossH.layer = "11";
    crossH.penNumber = 2;
    crossH.points = {
        tf.apply(hole.pos + Vec2{-r * 1.4, 0.0}),
        tf.apply(hole.pos + Vec2{r * 1.4, 0.0})
    };
    sheet.polylines.push_back(std::move(crossH));

    pds::io::ExportPolylineItem crossV;
    crossV.closed = false;
    crossV.layer = "11";
    crossV.penNumber = 2;
    crossV.points = {
        tf.apply(hole.pos + Vec2{0.0, -r * 1.4}),
        tf.apply(hole.pos + Vec2{0.0, r * 1.4})
    };
    sheet.polylines.push_back(std::move(crossV));
}

void addGrainlinePolylines(const pds::geo::Grainline& gl,
                           const pds::geo::Transform2D& tf,
                           pds::io::ExportSheet& sheet) {
    if (!gl.visible) return;
    Vec2 dir = (gl.end - gl.start);
    double len = dir.length();
    if (len < 1e-3) return;
    Vec2 u = dir / len;
    Vec2 perp{-u.y, u.x};
    double arrowLen = std::clamp(len * 0.12, 4.0, 12.0);
    double arrowW = arrowLen * 0.4;

    pds::io::ExportPolylineItem shaft;
    shaft.closed = false;
    shaft.layer = "7";
    shaft.penNumber = 3;
    shaft.points = {tf.apply(gl.start), tf.apply(gl.end)};
    sheet.polylines.push_back(std::move(shaft));

    pds::io::ExportPolylineItem headEnd;
    headEnd.closed = false;
    headEnd.layer = "7";
    headEnd.penNumber = 3;
    headEnd.points = {
        tf.apply(gl.end - u * arrowLen + perp * arrowW),
        tf.apply(gl.end),
        tf.apply(gl.end - u * arrowLen - perp * arrowW)
    };
    sheet.polylines.push_back(std::move(headEnd));

    if (gl.constraint != GrainConstraint::Lock0) {
        pds::io::ExportPolylineItem headStart;
        headStart.closed = false;
        headStart.layer = "7";
        headStart.penNumber = 3;
        headStart.points = {
            tf.apply(gl.start + u * arrowLen + perp * arrowW),
            tf.apply(gl.start),
            tf.apply(gl.start + u * arrowLen - perp * arrowW)
        };
        sheet.polylines.push_back(std::move(headStart));
    }
}

std::string formatDouble(double v, int prec = 1) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

bool writeUtf8File(const fs::path& path, const std::string& content, std::string* err) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        if (err) *err = "无法写入文件: " + toUtf8(path);
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!ofs.good()) {
        if (err) *err = "写入文件失败: " + toUtf8(path);
        return false;
    }
    return true;
}

std::string csvEscape(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += "\"";
    return out;
}

const Piece* findPieceById(const pds::geo::PatternDocument& doc, pds::geo::EntityId id) {
    for (const auto& p : doc.pieces) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

} // namespace

pds::io::ExportSheet NestingExporter::buildSheet(const pds::geo::PatternDocument& doc,
                                                 const FabricNestResult& result) {
    pds::io::ExportSheet sheet;
    sheet.name = doc.styleName + "_" + result.fabricType + "_" + std::to_string(result.placedSets) + "套";
    sheet.widthMm = result.fabricWidthMm;
    sheet.lengthMm = result.usedLengthMm;

    for (const auto& pp : result.placements) {
        const Piece* src = findPieceById(doc, pp.sourcePieceId);

        // 1. Cut outline (Layer 14 = AAMA seam/cut outline, GenericAutoCAD = CUT, Pen 1)
        if (pp.worldCutPolygon.size() >= 3) {
            pds::io::ExportPolylineItem cut;
            cut.points = pp.worldCutPolygon;
            cut.closed = true;
            cut.layer = "14";
            cut.penNumber = 1;
            sheet.polylines.push_back(std::move(cut));
        }

        // 2. Sew outline (Layer 1 = AAMA boundary/sew line, GenericAutoCAD = SEW, Pen 2) when distinct from cut outline
        if (src && src->seamVisible && pp.worldSewPolygon.size() >= 3) {
            pds::io::ExportPolylineItem sew;
            sew.points = pp.worldSewPolygon;
            sew.closed = true;
            sew.layer = "1";
            sew.penNumber = 2;
            sheet.polylines.push_back(std::move(sew));
        }

        if (src) {
            // 3. Notches (Layer 4, Pen 2)
            for (const auto& notch : src->notches) {
                addNotchPolylines(*src, notch, pp.transform, sheet);
            }

            // 4. Drill holes (Layer 11, Pen 2)
            for (const auto& hole : src->drillHoles) {
                addDrillHolePolylines(hole, pp.transform, sheet);
            }

            // 5. Internal shapes / darts / pleats / cutouts (Layer 8, Pen 2)
            for (const auto& in : src->internals) {
                auto localPts = pds::geo::tessellateBoundary(in.points, in.closed, 0.5);
                if (localPts.size() < 2) continue;
                pds::io::ExportPolylineItem item;
                item.closed = in.closed;
                item.layer = "8";
                item.penNumber = 2;
                appendTransformed(item.points, localPts, pp.transform);
                sheet.polylines.push_back(std::move(item));
            }

            // 6. Grainline (Layer 7, Pen 3)
            addGrainlinePolylines(src->grainline, pp.transform, sheet);

            // 7. Source text annotations (Layer 15, Pen 3)
            for (const auto& tx : src->texts) {
                pds::io::ExportTextItem t;
                t.pos = pp.transform.apply(tx.pos);
                t.text = tx.text;
                t.heightMm = std::max(3.0, tx.fontSizeMm);
                double rad = tx.angleDeg * pds::geo::kPi / 180.0;
                Vec2 d = pp.transform.applyVector({std::cos(rad), std::sin(rad)});
                t.angleDeg = std::atan2(d.y, d.x) * 180.0 / pds::geo::kPi;
                t.layer = "15";
                t.penNumber = 3;
                sheet.texts.push_back(std::move(t));
            }
        }

        // 8. Piece label + set number + L/R side indicator (Layer 15, Pen 3)
        BBox bb = pp.bbox.valid() ? pp.bbox : pds::geo::computeBBox(pp.worldCutPolygon);
        Vec2 labelPos = bb.center();
        if (pp.worldCutPolygon.size() >= 3) {
            Vec2 c = pds::geo::polygonCentroid(pp.worldCutPolygon);
            if (bb.contains(c) && pds::geo::pointInPolygon(c, pp.worldCutPolygon)) {
                labelPos = c;
            }
        }
        std::string sideTag;
        if (src && src->isPairMirrored) {
            sideTag = pp.mirrored ? " R" : " L";
        } else if (pp.mirrored) {
            sideTag = " M";
        }
        std::string labelText;
        if (src && !src->code.empty()) {
            labelText = src->code + " " + pp.pieceName;
        } else {
            labelText = pp.pieceName;
        }
        labelText += " S" + std::to_string(pp.setIndex) + sideTag;

        pds::io::ExportTextItem lbl;
        lbl.pos = labelPos;
        lbl.text = std::move(labelText);
        lbl.heightMm = std::clamp(std::min(bb.width(), bb.height()) * 0.08, 6.0, 14.0);
        lbl.angleDeg = 0.0;
        lbl.layer = "15";
        lbl.penNumber = 3;
        sheet.texts.push_back(std::move(lbl));
    }

    return sheet;
}

BatchExportResult NestingExporter::exportByFabric(const pds::geo::PatternDocument& doc,
                                                  const std::vector<FabricNestResult>& results,
                                                  const BatchExportOptions& opts) {
    BatchExportResult out;
    if (opts.outputDir.empty()) {
        out.error = "输出目录为空";
        return out;
    }

    fs::path dirPath = utf8Path(opts.outputDir);
    std::error_code ec;
    fs::create_directories(dirPath, ec);
    if (ec) {
        out.error = "无法创建输出目录: " + ec.message();
        return out;
    }

    std::string prefix = sanitizeFilename(opts.stylePrefix.empty() ? doc.styleName : opts.stylePrefix);
    std::ostringstream txt;
    std::ostringstream csv;
    csv << "\xEF\xBB\xBF"; // UTF-8 BOM for Excel
    csv << "款式,面料,套数,裁片数,幅宽(mm),已用长度(mm),余料(mm),裁片面积(m2),利用率(%),状态,导出文件\n";

    txt << "=== 排料批量导出汇总报告 ===\n";
    txt << "款式名称: " << doc.styleName << "\n";
    txt << "导出前缀: " << prefix << "\n";
    txt << "面料组数: " << results.size() << "\n\n";

    bool hadError = false;
    std::string firstError;

    for (const auto& res : results) {
        std::string fabClean = sanitizeFilename(res.fabricType);
        double areaM2 = res.totalPieceAreaMm2 / 1e6;
        std::vector<std::string> fabFiles;

        if (!res.success || res.placements.empty()) {
            txt << "[跳过] 面料: " << res.fabricType
                << " | 状态: " << (res.cancelled ? "已取消" : "未成功")
                << " | 说明: " << res.message << "\n";
            csv << csvEscape(doc.styleName) << "," << csvEscape(res.fabricType) << ",0,0,"
                << formatDouble(res.fabricWidthMm) << ",0,0,0,0,"
                << csvEscape(res.message) << ",\n";
            continue;
        }

        auto sheet = buildSheet(doc, res);
        std::string baseName = prefix + "_" + fabClean + "_" + std::to_string(res.placedSets) + "套";

        if (opts.exportPlt) {
            fs::path pltPath = dirPath / utf8Path(baseName + ".plt");
            std::string pathStr = toUtf8(pltPath);
            std::string err;
            if (!pds::io::PltExporter::exportSheet(pathStr, sheet, opts.pltOpts, &err)) {
                hadError = true;
                if (firstError.empty()) firstError = err;
            } else {
                fabFiles.push_back(baseName + ".plt");
                out.generatedFiles.push_back(std::move(pathStr));
            }
        }

        if (opts.exportDxf) {
            fs::path dxfPath = dirPath / utf8Path(baseName + ".dxf");
            // Use DxfExporter::exportSheet via path string
            std::string err;
            std::string pathStr = toUtf8(dxfPath);
            if (!pds::io::DxfExporter::exportSheet(pathStr, sheet, opts.dxfFormat, &err)) {
                hadError = true;
                if (firstError.empty()) firstError = err;
            } else {
                fabFiles.push_back(baseName + ".dxf");
                out.generatedFiles.push_back(std::move(pathStr));
            }
        }

        std::string filesJoined;
        for (size_t i = 0; i < fabFiles.size(); ++i) {
            if (i > 0) filesJoined += "; ";
            filesJoined += fabFiles[i];
        }

        txt << "[已导出] 面料: " << res.fabricType
            << " | 套数: " << res.placedSets
            << " | 裁片数: " << res.placements.size()
            << " | 幅宽: " << formatDouble(res.fabricWidthMm) << "mm"
            << " | 用料长度: " << formatDouble(res.usedLengthMm) << "mm"
            << " | 余料: " << formatDouble(res.remainingLengthMm) << "mm"
            << " | 净面积: " << formatDouble(areaM2, 4) << "m2"
            << " | 利用率: " << formatDouble(res.utilizationPercent, 2) << "%"
            << " | 文件: " << filesJoined << "\n";

        csv << csvEscape(doc.styleName) << ","
            << csvEscape(res.fabricType) << ","
            << res.placedSets << ","
            << res.placements.size() << ","
            << formatDouble(res.fabricWidthMm) << ","
            << formatDouble(res.usedLengthMm) << ","
            << formatDouble(res.remainingLengthMm) << ","
            << formatDouble(areaM2, 4) << ","
            << formatDouble(res.utilizationPercent, 2) << ","
            << "OK,"
            << csvEscape(filesJoined) << "\n";
    }

    out.summaryText = txt.str();

    if (opts.exportSummaryReport) {
        fs::path txtPath = dirPath / utf8Path(prefix + "_排料汇总报告.txt");
        std::string err;
        if (writeUtf8File(txtPath, out.summaryText, &err)) {
            out.generatedFiles.push_back(toUtf8(txtPath));
        } else {
            hadError = true;
            if (firstError.empty()) firstError = err;
        }

        fs::path csvPath = dirPath / utf8Path(prefix + "_排料汇总报告.csv");
        if (writeUtf8File(csvPath, csv.str(), &err)) {
            out.generatedFiles.push_back(toUtf8(csvPath));
        } else {
            hadError = true;
            if (firstError.empty()) firstError = err;
        }
    }

    out.error = firstError;
    out.ok = !hadError && !out.generatedFiles.empty();
    return out;
}

} // namespace pds::nesting
