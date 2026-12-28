#pragma once

#include "pds_io/io_export.hpp"
#include "pds_io/dxf_exporter.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>

namespace pds::io {

struct PltExportOptions {
    double unitsPerMm = 40.0; // Standard HPGL: 40 units/mm (1016 DPI approx)
    bool drawLabels = true;
    bool drawBorder = false;
};

class PDS_IO_API PltExporter {
public:
    static bool exportSheet(const std::string& filePath,
                            const ExportSheet& sheet,
                            const PltExportOptions& opts = {},
                            std::string* outError = nullptr);

    static std::string exportSheetToString(const ExportSheet& sheet,
                                           const PltExportOptions& opts = {});

    static bool exportDocument(const std::string& filePath,
                               const pds::geo::PatternDocument& doc,
                               const PltExportOptions& opts = {},
                               std::string* outError = nullptr);
};

} // namespace pds::io
