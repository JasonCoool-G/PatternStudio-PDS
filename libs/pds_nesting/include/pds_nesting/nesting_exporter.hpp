#pragma once

#include "pds_nesting/nesting_export.hpp"
#include "pds_nesting/nesting_types.hpp"
#include "pds_io/dxf_exporter.hpp"
#include "pds_io/plt_exporter.hpp"
#include <string>
#include <vector>

namespace pds::nesting {

struct BatchExportOptions {
    std::string outputDir;
    std::string stylePrefix = "款式";
    bool exportPlt = true;
    bool exportDxf = true;
    pds::io::DxfExportFormat dxfFormat = pds::io::DxfExportFormat::GenericAutoCad;
    pds::io::PltExportOptions pltOpts;
    bool exportSummaryReport = true;
};

struct BatchExportResult {
    bool ok = false;
    std::vector<std::string> generatedFiles;
    std::string summaryText;
    std::string error;
};

class PDS_NESTING_API NestingExporter {
public:
    static pds::io::ExportSheet buildSheet(const pds::geo::PatternDocument& doc,
                                           const FabricNestResult& result);

    static BatchExportResult exportByFabric(const pds::geo::PatternDocument& doc,
                                            const std::vector<FabricNestResult>& results,
                                            const BatchExportOptions& opts);
};

} // namespace pds::nesting
