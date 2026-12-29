#pragma once

#include "pds_io/io_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>

namespace pds::io {

enum class PdfPageSize : int {
    A4 = 0,      // 210 x 297 mm
    A3 = 1,      // 297 x 420 mm
    A1 = 2,      // 594 x 841 mm
    A0 = 3,      // 841 x 1189 mm
    Letter = 4,  // 215.9 x 279.4 mm
    Custom = 5
};

struct PdfPatternOptions {
    PdfPageSize pageSize = PdfPageSize::A4;
    bool landscape = false;
    bool trueScale1To1 = true;          // true = 1:1 mm scale (72/25.4 pt/mm) auto multi-page tiling; false = fit single page
    double marginMm = 12.0;
    double overlapMm = 6.0;             // tiling overlap guide strip (mm)
    double customWidthMm = 210.0;
    double customHeightMm = 297.0;
    bool drawSeamOutline = true;
    bool drawInternals = true;
    bool drawNotches = true;
    bool drawDrills = true;
    bool drawGrainline = true;
    bool drawAnnotations = true;
    bool drawTileMarks = true;          // crop crosshairs, page numbers & tile index matrix
    bool drawCalibrationSquare = true;  // 50mm x 50mm 1:1 scale verification box
    bool onlyVisiblePieces = true;
};

struct PdfTechPackOptions {
    std::string companyName = "PatternStudio PDS";
    std::string season;
    std::string sizeLabel = "Base";
    bool includePatternOverview = true;
    bool includeBomTable = true;
    bool includeFabricSummary = true;
    bool includePomTable = true;
    bool includeCompareGroups = true;
    bool onlyVisiblePieces = true;
};

class PDS_IO_API PdfExporter {
public:
    static bool exportPatternPdf(const std::string& filePath,
                                 const pds::geo::PatternDocument& doc,
                                 const PdfPatternOptions& opts = {},
                                 std::string* outError = nullptr);

    static bool exportTechPackPdf(const std::string& filePath,
                                  const pds::geo::PatternDocument& doc,
                                  const PdfTechPackOptions& opts = {},
                                  std::string* outError = nullptr);

    static std::string exportPatternPdfToBytes(const pds::geo::PatternDocument& doc,
                                               const PdfPatternOptions& opts = {});

    static std::string exportTechPackPdfToBytes(const pds::geo::PatternDocument& doc,
                                                const PdfTechPackOptions& opts = {});
};

} // namespace pds::io
