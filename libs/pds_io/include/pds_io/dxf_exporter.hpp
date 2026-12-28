#pragma once

#include "pds_io/io_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>
#include <vector>

namespace pds::io {

enum class DxfExportFormat : int {
    Aama = 0,
    GenericAutoCad = 1
};

struct ExportPolylineItem {
    std::vector<pds::geo::Vec2> points;
    bool closed = true;
    std::string layer;     // e.g. "1", "4", "7", "8", "14", "15"
    int penNumber = 1;     // HPGL pen: 1=cut, 2=internal/notch, 3=grainline/text
};

struct ExportTextItem {
    pds::geo::Vec2 pos;
    std::string text;
    double heightMm = 10.0;
    double angleDeg = 0.0;
    std::string layer = "15";
    int penNumber = 3;
};

struct ExportSheet {
    std::string name;
    double widthMm = 0.0;
    double lengthMm = 0.0;
    std::vector<ExportPolylineItem> polylines;
    std::vector<ExportTextItem> texts;
};

class PDS_IO_API DxfExporter {
public:
    static bool exportDocument(const std::string& filePath,
                               const pds::geo::PatternDocument& doc,
                               DxfExportFormat format = DxfExportFormat::Aama,
                               std::string* outError = nullptr);

    static std::string exportDocumentToString(const pds::geo::PatternDocument& doc,
                                              DxfExportFormat format = DxfExportFormat::Aama);

    static bool exportSheet(const std::string& filePath,
                            const ExportSheet& sheet,
                            DxfExportFormat format = DxfExportFormat::GenericAutoCad,
                            std::string* outError = nullptr);
};

} // namespace pds::io
