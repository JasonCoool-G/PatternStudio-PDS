#pragma once

#include "pds_io/io_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>

namespace pds::io {

struct SvgExportOptions {
    double marginMm = 25.0;
    double scale = 1.0;                 // 1.0 = 1 SVG user unit per mm
    double strokeWidthMm = 0.65;
    bool includeSeamOutline = true;
    bool includeInternals = true;
    bool includeNotches = true;
    bool includeDrills = true;
    bool includeGrainline = true;
    bool includeAnnotations = true;
    bool includeFabricFill = true;
    bool includeLegendAndScaleBar = true;
    bool onlyVisiblePieces = true;
    bool darkBackground = false;
};

class PDS_IO_API SvgExporter {
public:
    static bool exportDocument(const std::string& filePath,
                               const pds::geo::PatternDocument& doc,
                               const SvgExportOptions& opts = {},
                               std::string* outError = nullptr);

    static bool exportTechPackSvg(const std::string& filePath,
                                  const pds::geo::PatternDocument& doc,
                                  const SvgExportOptions& opts = {},
                                  std::string* outError = nullptr);

    static std::string exportDocumentToString(const pds::geo::PatternDocument& doc,
                                              const SvgExportOptions& opts = {});

    static std::string exportTechPackSvgToString(const pds::geo::PatternDocument& doc,
                                                 const SvgExportOptions& opts = {});
};

} // namespace pds::io
