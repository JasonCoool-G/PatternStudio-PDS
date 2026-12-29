#pragma once

#include "pds_io/io_export.hpp"
#include <string>
#include <vector>

namespace pds::io {

struct DxfLayerEntry {
    int id = 0;                          // 1..24 standard slot index
    std::string role;                    // stable role key (e.g. "boundary_sew", "cut_seam", "notch")
    std::string labelZh;                 // Chinese industrial description
    std::string layerCode;               // AAMA/ASTM code ("1", "14", ...) or AutoCAD name ("SEW", "CUT", ...)
    int aciColor = 7;                    // AutoCAD Color Index (1..255)
    std::string lineType = "CONTINUOUS"; // CONTINUOUS, DASHED, CENTER, DOTTED, PHANTOM
    bool exportEnabled = true;
    bool importEnabled = true;
    std::string description;
};

class PDS_IO_API DxfLayerTable {
public:
    std::string profileName = "AAMA/ASTM";
    std::vector<DxfLayerEntry> entries; // 24 industrial garment CAD layers

    static DxfLayerTable defaultAama();
    static DxfLayerTable defaultAutoCad();

    const DxfLayerEntry* findByRole(const std::string& role) const;
    DxfLayerEntry* findByRole(const std::string& role);
    const DxfLayerEntry* findByLayerCode(const std::string& code) const;

    std::string layerCodeForRole(const std::string& role, const std::string& fallback = "0") const;
    bool setLayerCode(const std::string& role, const std::string& newCode);

    std::string toJson() const;
    static bool fromJson(const std::string& jsonText, DxfLayerTable& outTable, std::string* outError = nullptr);

    bool saveJson(const std::string& filePath, std::string* outError = nullptr) const;
    static bool loadJson(const std::string& filePath, DxfLayerTable& outTable, std::string* outError = nullptr);
};

} // namespace pds::io
