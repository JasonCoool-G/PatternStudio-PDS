#pragma once

#include "pds_io/io_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>
#include <vector>

namespace pds::io {

struct DxfImportOptions {
    double unitScaleOverride = 0.0; // 0 = auto detect from $INSUNITS
    bool autoStitchLooseEntities = true;
    bool detectAamaLayers = true;
};

struct DxfImportResult {
    bool ok = false;
    bool isAamaFormat = false;
    std::string detectedUnit = "mm";
    pds::geo::PatternDocument doc;
    std::vector<std::string> warnings;
    std::string error;
};

class PDS_IO_API DxfImporter {
public:
    static DxfImportResult importFile(const std::string& filePath, const DxfImportOptions& opts = {});
    static DxfImportResult importString(const std::string& dxfText, const std::string& styleName = "DXF导入款式", const DxfImportOptions& opts = {});
};

} // namespace pds::io
