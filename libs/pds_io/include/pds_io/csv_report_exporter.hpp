#pragma once

#include "pds_io/io_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>

namespace pds::io {

class PDS_IO_API CsvReportExporter {
public:
    static bool exportBomCsv(const std::string& filePath,
                             const pds::geo::PatternDocument& doc,
                             std::string* outError = nullptr);

    static bool exportPomCsv(const std::string& filePath,
                             const pds::geo::PatternDocument& doc,
                             std::string* outError = nullptr);

    static bool exportFullTechPackCsv(const std::string& filePath,
                                      const pds::geo::PatternDocument& doc,
                                      std::string* outError = nullptr);

    static std::string exportBomCsvToString(const pds::geo::PatternDocument& doc);
    static std::string exportPomCsvToString(const pds::geo::PatternDocument& doc);
    static std::string exportFullTechPackCsvToString(const pds::geo::PatternDocument& doc);
};

} // namespace pds::io
