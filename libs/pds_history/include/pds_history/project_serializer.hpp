#pragma once

#include "pds_history/history_export.hpp"
#include "pds_history/history_manager.hpp"
#include <string>

namespace pds::history {

struct ProjectLoadResult {
    bool ok = false;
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
};

} // namespace pds::history
