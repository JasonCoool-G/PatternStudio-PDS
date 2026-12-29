#pragma once

#include "pds_history/history_export.hpp"
#include "pds_history/history_manager.hpp"
#include <string>

namespace pds::history {

struct ProjectLoadResult {
    bool ok = false;
    bool isUnsupportedBinary = false;
    std::string detectedFormat; // "pdsx", "json", etc.
    std::string error;
    std::string nestingConfigJson;
};

// .pdsx container: "PDSX0001" + uint32 crc32 + uint32 rawLen + qCompress(UTF-8 JSON)
// Written atomically via .tmp + replace.
class PDS_HISTORY_API ProjectSerializer {
public:
    static bool savePdsx(const std::string& filePath,
                         const HistoryManager& history,
                         const std::string& nestingConfigJson = "",
                         std::string* outError = nullptr);

    static ProjectLoadResult loadPdsx(const std::string& filePath,
                                      HistoryManager& outHistory);

    // Saves PatternStudio project container to .pds or .pdsx (atomic write + CRC32).
    static bool saveProject(const std::string& filePath,
                            const HistoryManager& history,
                            const std::string& nestingConfigJson = "",
                            std::string* outError = nullptr);

    // Auto-detects PDSX0001 container or plain UTF-8 JSON inside .pds/.pdsx files.
    // Proprietary/binary files (such as native Optitex .pds) return ok=false,
    // isUnsupportedBinary=true without modifying outHistory.
    static ProjectLoadResult loadProjectAuto(const std::string& filePath,
                                             HistoryManager& outHistory);
};

} // namespace pds::history
