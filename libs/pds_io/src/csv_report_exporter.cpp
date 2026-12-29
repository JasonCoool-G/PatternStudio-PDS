#include "pds_io/csv_report_exporter.hpp"
#include "io_util.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_seam.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace pds::io {

namespace {

using namespace pds::geo;

std::string csvField(const std::string& raw) {
    bool needsQuote = false;
    for (char c : raw) {
        if (c == ',' || c == '\"' || c == '\r' || c == '\n') {
            needsQuote = true;
            break;
        }
    }
    if (!needsQuote) return raw;
    std::string out;
    out.reserve(raw.size() + 4);
    out.push_back('\"');
    for (char c : raw) {
        if (c == '\"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('\"');
    return out;
}

std::string fmtFixed(double v, int prec = 2) {
    if (!std::isfinite(v)) v = 0.0;
    if (std::fabs(v) < 1e-9) v = 0.0;
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

void writeRow(std::ostringstream& out, const std::vector<std::string>& cols) {
    for (size_t i = 0; i < cols.size(); ++i) {
        if (i > 0) out << ',';
        out << csvField(cols[i]);
    }
    out << "\r\n";
}

double pieceAverageSeamMm(const Piece& piece) {
    if (!piece.seamVisible || piece.boundary.empty()) return 0.0;
    double sum = 0.0;
    for (const auto& cp : piece.boundary) {
        sum += std::max(0.0, cp.seamAllowance);
    }
    return sum / static_cast<double>(piece.boundary.size());
}

double pieceCutAreaMm2(const Piece& piece) {
    auto cutPoly = pieceWorldCutPolygon(piece);
    if (cutPoly.size() < 3) return pieceNetAreaMm2(piece);
    return polygonArea(cutPoly);
}

const char* pomKindLabelZh(PomKind kind) {
    switch (kind) {
        case PomKind::PointToPoint:   return "两点直线距(mm)";
        case PomKind::SegmentChain:   return "线段链弧长(mm)";
        case PomKind::PiecePerimeter: return "裁片周长(mm)";
        case PomKind::PieceArea:      return "裁片净面积(cm²)";
        default:                      return "测量项";
    }
}

void appendBomSection(std::ostringstream& out, const PatternDocument& doc) {
    writeRow(out, {
        "序号", "裁片编号", "裁片名称", "面料类型", "单套数量", "左右镜像",
        "净面积(cm²)", "毛面积(cm²)", "净周长(mm)", "平均缝宽(mm)",
        "剪口数", "钻孔数", "内部线数", "备注"
    });

    int idx = 1;
    int totalQtyPerSet = 0;
    double totalNetCm2 = 0.0;
    double totalCutCm2 = 0.0;
    double totalPerimMm = 0.0;

    for (const auto& p : doc.pieces) {
        const int qty = std::max(1, p.quantityPerSet);
        const int mult = qty * (p.isPairMirrored ? 2 : 1);
        const double netCm2 = pieceNetAreaMm2(p) / 100.0;
        const double cutCm2 = pieceCutAreaMm2(p) / 100.0;
        const double perimMm = pieceTotalPerimeter(p);
        const double avgSeam = pieceAverageSeamMm(p);

        totalQtyPerSet += mult;
        totalNetCm2 += netCm2 * static_cast<double>(mult);
        totalCutCm2 += cutCm2 * static_cast<double>(mult);
        totalPerimMm += perimMm * static_cast<double>(mult);

        writeRow(out, {
            std::to_string(idx++),
            p.code,
            p.name,
            p.fabricType,
            std::to_string(qty),
            p.isPairMirrored ? "是(左右对称)" : "否",
            fmtFixed(netCm2, 2),
            fmtFixed(cutCm2, 2),
            fmtFixed(perimMm, 2),
            fmtFixed(avgSeam, 2),
            std::to_string(p.notches.size()),
            std::to_string(p.drillHoles.size()),
            std::to_string(p.internals.size()),
            p.notes
        });
    }

    writeRow(out, {
        "合计", "", "单套总计(" + std::to_string(doc.pieces.size()) + "片)", "",
        std::to_string(totalQtyPerSet), "",
        fmtFixed(totalNetCm2, 2),
        fmtFixed(totalCutCm2, 2),
        fmtFixed(totalPerimMm, 2),
        "", "", "", "", ""
    });

    out << "\r\n";
    writeRow(out, {"[分面料面积统计]"});
    writeRow(out, {"面料类型", "裁片种类数", "单套总片数", "净面积(m²)", "毛面积(m²)", "总周长(m)"});
    const auto summaries = computeFabricAreaSummaries(doc);
    double sumNetM2 = 0.0;
    double sumCutM2 = 0.0;
    double sumPerimM = 0.0;
    int sumPieces = 0;
    int sumQty = 0;
    for (const auto& s : summaries) {
        sumPieces += s.pieceCount;
        sumQty += s.totalPiecesPerSet;
        sumNetM2 += s.netAreaM2;
        sumCutM2 += s.cutAreaM2;
        sumPerimM += s.totalPerimeterM;
        writeRow(out, {
            s.fabricType,
            std::to_string(s.pieceCount),
            std::to_string(s.totalPiecesPerSet),
            fmtFixed(s.netAreaM2, 4),
            fmtFixed(s.cutAreaM2, 4),
            fmtFixed(s.totalPerimeterM, 3)
        });
    }
    writeRow(out, {
        "面料合计",
        std::to_string(sumPieces),
        std::to_string(sumQty),
        fmtFixed(sumNetM2, 4),
        fmtFixed(sumCutM2, 4),
        fmtFixed(sumPerimM, 3)
    });
}

void appendPomSection(std::ostringstream& out, const PatternDocument& doc) {
    writeRow(out, {
        "测点编号", "测量名称(中文)", "测量名称(英文)", "测量类型",
        "标准目标值", "允许公差(±)", "实测值", "偏差", "判定状态", "备注"
    });

    int passCount = 0;
    int failCount = 0;
    for (const auto& item : doc.pomItems) {
        double measured = evaluatePomItem(doc, item);
        if (measured <= 0.0 && item.measuredMm > 0.0) {
            measured = item.measuredMm;
        }
        const double delta = measured - item.targetMm;
        const double tol = std::fabs(item.toleranceMm);
        const bool pass = std::fabs(delta) <= tol + 1e-6;
        if (pass) ++passCount;
        else ++failCount;

        writeRow(out, {
            item.code,
            item.nameZh,
            item.nameEn,
            pomKindLabelZh(item.kind),
            fmtFixed(item.targetMm, 2),
            fmtFixed(tol, 2),
            fmtFixed(measured, 2),
            (delta >= 0.0 ? "+" : "") + fmtFixed(delta, 2),
            pass ? "PASS" : "FAIL",
            item.notes
        });
    }

    writeRow(out, {
        "统计",
        "共 " + std::to_string(doc.pomItems.size()) + " 项",
        "PASS=" + std::to_string(passCount) + " FAIL=" + std::to_string(failCount),
        "", "", "", "", "",
        (failCount == 0 ? "PASS" : "FAIL"),
        ""
    });
}

void appendCompareGroupsSection(std::ostringstream& out, const PatternDocument& doc) {
    writeRow(out, {"比对组名称", "参考基准", "正向(+)总长(mm)", "负向(-)总长(mm)", "差值(mm)", "容位比", "吃势/容位(%)"});
    for (const auto& g : doc.compareGroups) {
        const auto ev = evaluateCompareGroup(doc, g);
        writeRow(out, {
            ev.name,
            g.useSewLine ? "净样缝合线" : "毛样裁剪线",
            fmtFixed(ev.totalPlusMm, 2),
            fmtFixed(ev.totalMinusMm, 2),
            (ev.diffMm >= 0.0 ? "+" : "") + fmtFixed(ev.diffMm, 2),
            fmtFixed(ev.easeRatio, 4),
            (ev.easePercent >= 0.0 ? "+" : "") + fmtFixed(ev.easePercent, 2) + "%"
        });
    }
}

} // namespace

std::string CsvReportExporter::exportBomCsvToString(const PatternDocument& doc) {
    std::ostringstream out;
    out << "\xEF\xBB\xBF"; // UTF-8 BOM for Excel
    writeRow(out, {"款式名称", doc.styleName, "版师", doc.designer, "单位", unitSuffix(doc.unit)});
    out << "\r\n";
    appendBomSection(out, doc);
    return out.str();
}

std::string CsvReportExporter::exportPomCsvToString(const PatternDocument& doc) {
    std::ostringstream out;
    out << "\xEF\xBB\xBF"; // UTF-8 BOM for Excel
    writeRow(out, {"款式名称", doc.styleName, "版师", doc.designer, "单码 POM 尺寸与公差核验表"});
    out << "\r\n";
    appendPomSection(out, doc);
    return out.str();
}

std::string CsvReportExporter::exportFullTechPackCsvToString(const PatternDocument& doc) {
    std::ostringstream out;
    out << "\xEF\xBB\xBF"; // UTF-8 BOM for Excel
    const auto fabricSummaries = computeFabricAreaSummaries(doc);

    writeRow(out, {"[PatternStudio PDS 工业制版工艺单汇总报表]"});
    writeRow(out, {"款式名称", doc.styleName, "版师", doc.designer, "计量单位", unitSuffix(doc.unit)});
    writeRow(out, {
        "裁片总数", std::to_string(doc.pieces.size()),
        "面料种类数", std::to_string(fabricSummaries.size()),
        "POM测点数", std::to_string(doc.pomItems.size()),
        "长度比对组数", std::to_string(doc.compareGroups.size())
    });

    out << "\r\n";
    writeRow(out, {"[一、裁片 BOM 清单与面料面积统计]"});
    appendBomSection(out, doc);

    out << "\r\n";
    writeRow(out, {"[二、单码 POM 测量尺寸与公差核验表]"});
    appendPomSection(out, doc);

    out << "\r\n";
    writeRow(out, {"[三、多段长度比对组(Compare Length)]"});
    appendCompareGroupsSection(out, doc);

    return out.str();
}

bool CsvReportExporter::exportBomCsv(const std::string& filePath,
                                     const PatternDocument& doc,
                                     std::string* outError) {
    return detail::writeFileBytes(filePath, exportBomCsvToString(doc), outError);
}

bool CsvReportExporter::exportPomCsv(const std::string& filePath,
                                     const PatternDocument& doc,
                                     std::string* outError) {
    return detail::writeFileBytes(filePath, exportPomCsvToString(doc), outError);
}

bool CsvReportExporter::exportFullTechPackCsv(const std::string& filePath,
                                              const PatternDocument& doc,
                                              std::string* outError) {
    return detail::writeFileBytes(filePath, exportFullTechPackCsvToString(doc), outError);
}

} // namespace pds::io
