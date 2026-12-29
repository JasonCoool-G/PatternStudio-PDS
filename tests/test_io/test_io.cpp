#include "pds_io/csv_report_exporter.hpp"
#include "pds_io/dxf_exporter.hpp"
#include "pds_io/dxf_importer.hpp"
#include "pds_io/dxf_layer_table.hpp"
#include "pds_io/pdf_exporter.hpp"
#include "pds_io/plt_exporter.hpp"
#include "pds_io/sample_patterns.hpp"
#include "pds_io/svg_exporter.hpp"
#include "pds_geo/geo_math.hpp"
#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_seam.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

using namespace pds::geo;
using namespace pds::io;

namespace {

int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << std::endl;
        ++g_failed;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

double directedHausdorff(const std::vector<Vec2>& src, const std::vector<Vec2>& dst) {
    if (src.empty() || dst.empty()) return 1e9;
    double maxD = 0.0;
    for (const auto& p : src) {
        double best = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < dst.size(); ++i) {
            best = std::min(best, pointToSegment(p, dst[i], dst[(i + 1) % dst.size()]).dist);
        }
        maxD = std::max(maxD, best);
    }
    return maxD;
}

double piecePolyError(const Piece& a, const Piece& b) {
    std::vector<Vec2> pa, pb;
    for (const auto& cp : a.boundary) pa.push_back(a.transform.apply(cp.pos));
    for (const auto& cp : b.boundary) pb.push_back(b.transform.apply(cp.pos));
    return std::max(directedHausdorff(pa, pb), directedHausdorff(pb, pa));
}

void testSamplePatterns() {
    auto list = SamplePatterns::listSamples();
    CHECK(list.size() == 3);

    for (int i = 0; i < 3; ++i) {
        PatternDocument doc = SamplePatterns::loadSample(i);
        CHECK(!doc.styleName.empty());
        CHECK(doc.pieces.size() >= 5);
        std::unordered_set<std::string> fabrics;
        bool hasMirror = false;
        for (const auto& p : doc.pieces) {
            CHECK(p.id != kInvalidId);
            CHECK(p.boundary.size() >= 3);
            CHECK(pieceNetAreaMm2(p) > 100.0);
            CHECK(polygonSignedArea(rawBoundaryPoints(p)) > 0.0); // CCW
            fabrics.insert(p.fabricType);
            if (p.isPairMirrored) hasMirror = true;
        }
        CHECK(fabrics.size() >= 2);
        if (i == 1) { // Classic shirt: multi-fabric (主布/里布/粘合衬) + paired L/R
            CHECK(fabrics.size() == 3);
            CHECK(hasMirror);
            CHECK(doc.pieces.size() >= 10);
        }
        if (i == 2) { // A-Line skirt: multi-fabric
            CHECK(fabrics.size() == 3);
        }
    }
}

void testDxfRoundTripFormat(DxfExportFormat fmt, const char* label) {
    for (int s = 0; s < 3; ++s) {
        PatternDocument orig = SamplePatterns::loadSample(s);
        std::string dxf = DxfExporter::exportDocumentToString(orig, fmt);
        CHECK(!dxf.empty());
        CHECK(dxf.find("EOF") != std::string::npos);

        DxfImportResult imp = DxfImporter::importString(dxf, orig.styleName);
        if (!imp.ok) {
            std::cerr << "[FAIL] " << label << " sample " << s << " import error: " << imp.error << std::endl;
        }
        CHECK(imp.ok);
        CHECK(imp.doc.pieces.size() == orig.pieces.size());
        if (fmt == DxfExportFormat::Aama) {
            CHECK(imp.isAamaFormat);
        }

        double maxErr = 0.0;
        for (size_t i = 0; i < orig.pieces.size(); ++i) {
            double bestErr = 1e9;
            size_t bestIdx = 0;
            for (size_t j = 0; j < imp.doc.pieces.size(); ++j) {
                double e = piecePolyError(orig.pieces[i], imp.doc.pieces[j]);
                if (e < bestErr) {
                    bestErr = e;
                    bestIdx = j;
                }
            }
            maxErr = std::max(maxErr, bestErr);
            if (fmt == DxfExportFormat::Aama) {
                const Piece& op = orig.pieces[i];
                const Piece& ip = imp.doc.pieces[bestIdx];
                CHECK(ip.name == op.name);
                CHECK(ip.fabricType == op.fabricType);
                CHECK(ip.quantityPerSet == op.quantityPerSet);
                CHECK(ip.code == op.code);
                CHECK(ip.isPairMirrored == op.isPairMirrored);
                CHECK(ip.notches.size() == op.notches.size());
                CHECK(ip.drillHoles.size() == op.drillHoles.size());
                CHECK(ip.internals.size() == op.internals.size());
            }
        }
        std::cout << "[INFO] " << label << " sample " << s << " max round-trip err: " << maxErr << " mm" << std::endl;
        CHECK(maxErr < 0.01);
    }
}

void testDxfFileUtf8Path() {
    auto tmp = std::filesystem::temp_directory_path() / u8"pds_io_测试_导出.dxf";
    auto u8 = tmp.u8string();
    std::string path(reinterpret_cast<const char*>(u8.data()), u8.size());

    PatternDocument doc = SamplePatterns::loadSample(1);
    std::string err;
    CHECK(DxfExporter::exportDocument(path, doc, DxfExportFormat::Aama, &err));
    DxfImportResult imp = DxfImporter::importFile(path);
    CHECK(imp.ok);
    CHECK(imp.doc.pieces.size() == doc.pieces.size());
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
}

void testGenericLooseEntityStitchingAndUnits() {
    // 4 loose LINEs in centimeters ($INSUNITS = 5) forming a 20cm x 30cm (200mm x 300mm) rectangle
    const std::string dxfCm =
        "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n5\n0\nENDSEC\n"
        "0\nSECTION\n2\nENTITIES\n"
        "0\nLINE\n8\n0\n10\n0\n20\n0\n11\n20\n21\n0\n"
        "0\nLINE\n8\n0\n10\n20\n20\n0\n11\n20\n21\n30\n"
        "0\nLINE\n8\n0\n10\n20\n20\n30\n11\n0\n21\n30\n"
        "0\nLINE\n8\n0\n10\n0\n20\n30\n11\n0\n21\n0\n"
        "0\nENDSEC\n0\nEOF\n";

    DxfImportResult res = DxfImporter::importString(dxfCm, "LooseCM");
    CHECK(res.ok);
    CHECK(res.detectedUnit == "cm");
    CHECK(res.doc.pieces.size() == 1);
    BBox bb = pieceWorldBBox(res.doc.pieces[0]);
    CHECK(std::fabs(bb.width() - 200.0) < 0.01);
    CHECK(std::fabs(bb.height() - 300.0) < 0.01);

    // LWPOLYLINE with bulge + inches ($INSUNITS = 1)
    const std::string dxfIn =
        "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n1\n0\nENDSEC\n"
        "0\nSECTION\n2\nENTITIES\n"
        "0\nLWPOLYLINE\n8\nCUT\n70\n1\n"
        "10\n0\n20\n0\n42\n0.5\n"
        "10\n10\n20\n0\n"
        "10\n10\n20\n10\n"
        "10\n0\n20\n10\n"
        "0\nENDSEC\n0\nEOF\n";
    DxfImportResult resIn = DxfImporter::importString(dxfIn, "InchBulge");
    CHECK(resIn.ok);
    CHECK(resIn.detectedUnit == "in");
    CHECK(resIn.doc.pieces.size() == 1);
    CHECK(resIn.doc.pieces[0].boundary.size() > 4); // arc was tessellated!

    // Loose LINE + ARC + SPLINE stitching test
    const std::string dxfMixed =
        "0\nSECTION\n2\nENTITIES\n"
        "0\nLINE\n8\n0\n10\n0\n20\n0\n11\n100\n21\n0\n"
        "0\nARC\n8\n0\n10\n100\n20\n50\n40\n50\n50\n-90\n51\n90\n"
        "0\nSPLINE\n8\n0\n71\n2\n10\n100\n20\n100\n10\n50\n20\n120\n10\n0\n20\n100\n"
        "0\nLINE\n8\n0\n10\n0\n20\n100\n11\n0\n21\n0\n"
        "0\nENDSEC\n0\nEOF\n";
    DxfImportResult resMix = DxfImporter::importString(dxfMixed, "Mixed");
    CHECK(resMix.ok);
    CHECK(resMix.doc.pieces.size() == 1);
    CHECK(pieceNetAreaMm2(resMix.doc.pieces[0]) > 10000.0);
}

void testPltExporter() {
    PatternDocument doc = SamplePatterns::loadSample(1);
    ExportSheet sheet;
    sheet.name = "TEST_MARKER";
    sheet.lengthMm = 1200.0;
    sheet.widthMm = 1500.0;
    sheet.polylines.push_back({{{0, 0}, {100, 0}, {100, 200}, {0, 200}}, true, "14", 1});
    sheet.polylines.push_back({{{10, 10}, {90, 10}, {90, 190}, {10, 190}}, true, "8", 2});
    sheet.polylines.push_back({{{50, 20}, {50, 180}}, false, "7", 3});
    sheet.texts.push_back({{20, 100}, "SH-FR #1 X2", 10.0, 0.0, "15", 3});

    PltExportOptions opts;
    opts.unitsPerMm = 40.0;
    opts.drawLabels = true;
    opts.drawBorder = true;

    std::string plt = PltExporter::exportSheetToString(sheet, opts);
    CHECK(plt.find("IN;") != std::string::npos);
    CHECK(plt.find("PA;") != std::string::npos);
    CHECK(plt.find("SP1;") != std::string::npos);
    CHECK(plt.find("SP2;") != std::string::npos);
    CHECK(plt.find("SP3;") != std::string::npos);
    CHECK(plt.find("SP0;") != std::string::npos);
    // 100mm * 40 = 4000, 200mm * 40 = 8000
    CHECK(plt.find("4000,8000") != std::string::npos);

    auto tmp = std::filesystem::temp_directory_path() / u8"pds_io_测试_排料.plt";
    auto u8 = tmp.u8string();
    std::string path(reinterpret_cast<const char*>(u8.data()), u8.size());
    std::string err;
    CHECK(PltExporter::exportDocument(path, doc, opts, &err));
    std::error_code ec;
    CHECK(std::filesystem::exists(tmp, ec) && std::filesystem::file_size(tmp, ec) > 200);
    std::filesystem::remove(tmp, ec);
}

void testMalformedAndFuzzDxf20Cases() {
    std::vector<std::string> fuzzInputs = {
        "",                                                                          // 1. empty
        "   \r\n\t\n  ",                                                             // 2. whitespace
        std::string("ABC\0DEF\0GHI", 11),                                            // 3. embedded NUL binary
        "AutoCAD Binary DXF\r\n\x1a\0binarydata",                                    // 4. binary DXF header
        "0\n",                                                                       // 5. odd single line
        "not_a_code\nSECTION\nabc\nENTITIES\n",                                      // 6. non-numeric group codes
        "0\nSECTION\n2\nENTITIES\n0\nPOLYLINE\n8\n1\n66\n1\n0\nVERTEX\n10\n0\n20\n", // 7. truncated vertex
        "0\nSECTION\n2\nENTITIES\n0\nPOLYLINE\n8\n1\n0\nVERTEX\n10\n0\n20\n0\n",     // 8. unterminated polyline
        "0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n70\n1\n10\nNaN\n20\n0\n10\n10\n20\n0\n10\n10\n20\n10\n0\nENDSEC\n", // 9. NaN
        "0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n70\n1\n10\ninf\n20\n-inf\n10\n10\n20\n0\n0\nENDSEC\n",              // 10. Inf
        "0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n70\n1\n10\n1e30\n20\n1e30\n10\n-1e30\n20\n0\n10\n0\n20\n1e30\n0\nENDSEC\n", // 11. huge coords
        "0\nSECTION\n2\nENTITIES\n0\nCIRCLE\n8\n0\n10\n0\n20\n0\n40\n-50\n0\nENDSEC\n",                              // 12. negative radius
        "0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n70\n1\n10\n0\n20\n0\n10\n0\n20\n0\n10\n0\n20\n0\n0\nENDSEC\n",       // 13. zero-area
        "0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n70\n1\n10\n0\n20\n0\n10\n100\n20\n0\n0\nENDSEC\n",                   // 14. 2-vertex line loop
        "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n999999\n",                                                         // 15. missing ENDSEC/EOF & weird units
        "0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nLOOP\n0\nINSERT\n2\nLOOP\n0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nINSERT\n2\nLOOP\n0\nENDSEC\n", // 16. recursive INSERT
        "0\nSECTION\n2\nENTITIES\n0\nSPLINE\n71\n999\n10\n0\n20\n0\n0\nENDSEC\n",                                    // 17. bad spline degree / 1 pt
        "0\nSECTION\n2\nENTITIES\n0\nARC\n10\n0\n20\n0\n40\n1e20\n50\nNaN\n51\nInf\n0\nENDSEC\n",                    // 18. corrupt arc
        std::string(5000, '\xFE'),                                                                                   // 19. non-UTF8 garbage bytes
        "0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1027\n0\nENDSEC\n0\nEOF\n"                                         // 20. valid header, no entities
    };

    CHECK(fuzzInputs.size() == 20);
    for (size_t i = 0; i < fuzzInputs.size(); ++i) {
        DxfImportResult res = DxfImporter::importString(fuzzInputs[i], "Fuzz_" + std::to_string(i));
        // Must never crash and must reject all invalid/empty/degenerate cases cleanly
        if (res.ok) {
            std::cerr << "[FAIL] Fuzz case " << (i + 1) << " unexpectedly succeeded!" << std::endl;
        }
        CHECK(!res.ok);
        CHECK(!res.error.empty());
    }
}

void testAamaSeamInferenceAfterMove() {
    PatternDocument orig = SamplePatterns::loadSample(1); // Classic Shirt
    std::string dxf = DxfExporter::exportDocumentToString(orig, DxfExportFormat::Aama);
    DxfImportResult imp = DxfImporter::importString(dxf, "ShirtSeamTest");
    CHECK(imp.ok);
    CHECK(!imp.doc.pieces.empty());

    Piece front = imp.doc.pieces[0];
    CHECK(front.seamVisible);
    CHECK(front.boundary[0].seamAllowance > 5.0);
    double maxSa = 0.0;
    for (const auto& cp : front.boundary) {
        maxSa = std::max(maxSa, cp.seamAllowance);
    }
    CHECK(maxSa >= 14.0); // hem is 15mm

    const double w0 = pieceWorldBBox(front).width();
    const double cx = pieceLocalBBox(front).center().x;
    for (auto& cp : front.boundary) {
        if (cp.pos.x > cx) {
            cp.pos.x += 15.0;
        }
    }
    rebuildSeamOutline(front);
    const double w1 = pieceWorldBBox(front).width();
    const double deltaW = w1 - w0;
    std::cout << "[INFO] AAMA seam-after-move: w0=" << w0 << " mm, w1=" << w1
              << " mm, deltaW=" << deltaW << " mm (expected ~15.0)" << std::endl;
    CHECK(std::fabs(deltaW - 15.0) < 0.5);

    // Also test flat (non-BLOCK) AAMA ENTITIES path
    const std::string flatAama =
        "0\nSECTION\n2\nENTITIES\n"
        "0\nPOLYLINE\n8\n1\n66\n1\n70\n1\n"
        "0\nVERTEX\n8\n1\n10\n0\n20\n0\n"
        "0\nVERTEX\n8\n1\n10\n200\n20\n0\n"
        "0\nVERTEX\n8\n1\n10\n200\n20\n300\n"
        "0\nVERTEX\n8\n1\n10\n0\n20\n300\n"
        "0\nSEQEND\n"
        "0\nPOLYLINE\n8\n14\n66\n1\n70\n1\n"
        "0\nVERTEX\n8\n14\n10\n-10\n20\n-15\n"
        "0\nVERTEX\n8\n14\n10\n212\n20\n-15\n"
        "0\nVERTEX\n8\n14\n10\n212\n20\n310\n"
        "0\nVERTEX\n8\n14\n10\n-10\n20\n310\n"
        "0\nSEQEND\n"
        "0\nENDSEC\n0\nEOF\n";
    DxfImportResult flatImp = DxfImporter::importString(flatAama, "FlatAama");
    CHECK(flatImp.ok);
    CHECK(flatImp.doc.pieces.size() == 1);
    Piece fp = flatImp.doc.pieces[0];
    CHECK(fp.seamVisible);
    const double fw0 = pieceWorldBBox(fp).width();
    CHECK(std::fabs(fw0 - 222.0) < 0.01);
    for (auto& cp : fp.boundary) {
        if (cp.pos.x > 100.0) cp.pos.x += 15.0;
    }
    rebuildSeamOutline(fp);
    const double fw1 = pieceWorldBBox(fp).width();
    std::cout << "[INFO] Flat AAMA seam-after-move: fw0=" << fw0 << " mm, fw1=" << fw1
              << " mm, deltaW=" << (fw1 - fw0) << " mm" << std::endl;
    CHECK(std::fabs((fw1 - fw0) - 15.0) < 0.05);
}

void testSvgPdfCsvAndLayerTableTier2() {
    PatternDocument doc = SamplePatterns::loadSample(1); // Classic Shirt
    // Add POM item & compare group for rich tech-pack export
    if (doc.pieces.size() >= 2) {
        PomMeasurementItem pom;
        pom.id = doc.allocId();
        pom.code = "POM-01";
        pom.nameZh = "衣长";
        pom.nameEn = "Body Length";
        pom.kind = PomKind::SegmentChain;
        pom.segments = {{doc.pieces[0].id, 1, false}};
        pom.targetMm = segmentArcLength(doc.pieces[0], 1);
        pom.toleranceMm = 3.0;
        doc.pomItems.push_back(pom);

        CompareLengthGroup cg;
        cg.id = doc.allocId();
        cg.name = "前后侧缝";
        cg.plusSegments = {{doc.pieces[0].id, 1, false}};
        cg.minusSegments = {{doc.pieces[1].id, 1, false}};
        doc.compareGroups.push_back(cg);
        recomputeAllPomItems(doc);
    }

    auto tmpDir = std::filesystem::temp_directory_path() / u8"pds_tier2_io_qa";
    std::error_code ec;
    std::filesystem::create_directories(tmpDir, ec);
    auto toU8 = [](const std::filesystem::path& p) {
        auto u = p.u8string();
        return std::string(reinterpret_cast<const char*>(u.data()), u.size());
    };

    // 1. SVG Vector Exporter (document + techpack)
    {
        SvgExportOptions sOpts;
        sOpts.includeSeamOutline = true;
        sOpts.includeNotches = true;
        sOpts.includeLegendAndScaleBar = true;
        std::string svgStr = SvgExporter::exportDocumentToString(doc, sOpts);
        CHECK(svgStr.find("<?xml") != std::string::npos);
        CHECK(svgStr.find("<svg") != std::string::npos);
        CHECK(svgStr.find("viewBox=") != std::string::npos);
        CHECK(svgStr.find("</svg>") != std::string::npos);
        CHECK(svgStr.find("<path") != std::string::npos || svgStr.find("<polygon") != std::string::npos);

        std::string tpSvg = SvgExporter::exportTechPackSvgToString(doc, sOpts);
        CHECK(tpSvg.find("<svg") != std::string::npos && tpSvg.find("</svg>") != std::string::npos);

        std::string err;
        auto svgFile = tmpDir / u8"pattern_export.svg";
        auto tpSvgFile = tmpDir / u8"techpack_export.svg";
        CHECK(SvgExporter::exportDocument(toU8(svgFile), doc, sOpts, &err));
        CHECK(SvgExporter::exportTechPackSvg(toU8(tpSvgFile), doc, sOpts, &err));
        CHECK(std::filesystem::file_size(svgFile, ec) > 1000);
        CHECK(std::filesystem::file_size(tpSvgFile, ec) > 1000);
    }

    // 2. Pure C++ Vector PDF 1.4 Exporter (1:1 multi-page tiling + single-page fit + A4 TechPack)
    {
        PdfPatternOptions tileOpts;
        tileOpts.pageSize = PdfPageSize::A4;
        tileOpts.trueScale1To1 = true;
        tileOpts.drawTileMarks = true;
        tileOpts.drawCalibrationSquare = true;
        std::string pdf1to1 = PdfExporter::exportPatternPdfToBytes(doc, tileOpts);
        CHECK(pdf1to1.rfind("%PDF-1.4", 0) == 0);
        CHECK(pdf1to1.find("xref") != std::string::npos);
        CHECK(pdf1to1.find("trailer") != std::string::npos);
        CHECK(pdf1to1.find("%%EOF") != std::string::npos);
        // Count "/Type /Page" (not "/Type /Pages") -> shirt at 1:1 on A4 MUST tile across multiple pages!
        int pageCount = 0;
        size_t pos = 0;
        while ((pos = pdf1to1.find("/Type /Page", pos)) != std::string::npos) {
            if (pos + 11 >= pdf1to1.size() || pdf1to1[pos + 11] != 's') {
                ++pageCount;
            }
            pos += 11;
        }
        std::cout << "[INFO] Pure C++ PDF 1:1 A4 tiled pages = " << pageCount
                  << ", bytes = " << pdf1to1.size() << std::endl;
        CHECK(pageCount >= 2);

        PdfPatternOptions fitOpts = tileOpts;
        fitOpts.trueScale1To1 = false;
        std::string err;
        auto pdfFitFile = tmpDir / u8"pattern_fit.pdf";
        CHECK(PdfExporter::exportPatternPdf(toU8(pdfFitFile), doc, fitOpts, &err));
        CHECK(std::filesystem::file_size(pdfFitFile, ec) > 500);

        PdfTechPackOptions tpOpts;
        tpOpts.companyName = "PatternStudio QA";
        auto pdfTpFile = tmpDir / u8"techpack_a4.pdf";
        CHECK(PdfExporter::exportTechPackPdf(toU8(pdfTpFile), doc, tpOpts, &err));
        std::string tpBytes = PdfExporter::exportTechPackPdfToBytes(doc, tpOpts);
        CHECK(tpBytes.rfind("%PDF-1.4", 0) == 0);
        CHECK(tpBytes.find("POM-01") != std::string::npos);
        CHECK(tpBytes.find("%%EOF") != std::string::npos);
        CHECK(std::filesystem::file_size(pdfTpFile, ec) > 1000);
    }

    // 3. UTF-8 BOM CSV Report Exporter (BOM, POM, Full TechPack)
    {
        std::string bom = CsvReportExporter::exportBomCsvToString(doc);
        CHECK(bom.size() > 50);
        CHECK(static_cast<unsigned char>(bom[0]) == 0xEF &&
              static_cast<unsigned char>(bom[1]) == 0xBB &&
              static_cast<unsigned char>(bom[2]) == 0xBF);
        CHECK(bom.find(doc.pieces[0].name) != std::string::npos);

        std::string pom = CsvReportExporter::exportPomCsvToString(doc);
        CHECK(pom.find("POM-01") != std::string::npos);
        CHECK(pom.find("PASS") != std::string::npos);

        std::string err;
        auto csvFile = tmpDir / u8"full_techpack.csv";
        CHECK(CsvReportExporter::exportFullTechPackCsv(toU8(csvFile), doc, &err));
        CHECK(std::filesystem::file_size(csvFile, ec) > 200);
    }

    // 4. 24-layer DxfLayerTable (AAMA + AutoCAD + JSON round-trip)
    {
        DxfLayerTable aama = DxfLayerTable::defaultAama();
        DxfLayerTable acad = DxfLayerTable::defaultAutoCad();
        CHECK(aama.entries.size() == 24);
        CHECK(acad.entries.size() == 24);
        CHECK(aama.findByRole("boundary_sew") != nullptr);
        CHECK(aama.setLayerCode("boundary_sew", "101"));
        CHECK(aama.layerCodeForRole("boundary_sew") == "101");

        auto jsonFile = tmpDir / u8"dxf_layers_24.json";
        std::string err;
        CHECK(aama.saveJson(toU8(jsonFile), &err));
        DxfLayerTable loaded;
        CHECK(DxfLayerTable::loadJson(toU8(jsonFile), loaded, &err));
        CHECK(loaded.entries.size() == 24);
        CHECK(loaded.layerCodeForRole("boundary_sew") == "101");
    }

    std::filesystem::remove_all(tmpDir, ec);
}

} // namespace

int main() {
    testSamplePatterns();
    testDxfRoundTripFormat(DxfExportFormat::Aama, "AAMA");
    testDxfRoundTripFormat(DxfExportFormat::GenericAutoCad, "GenericAutoCAD");
    testDxfFileUtf8Path();
    testGenericLooseEntityStitchingAndUnits();
    testAamaSeamInferenceAfterMove();
    testPltExporter();
    testMalformedAndFuzzDxf20Cases();
    testSvgPdfCsvAndLayerTableTier2();

    if (g_failed == 0) {
        std::cout << "[PASS] test_io: all checks passed!" << std::endl;
        return 0;
    }
    std::cerr << "[FAIL] test_io: " << g_failed << " check(s) failed." << std::endl;
    return 1;
}
