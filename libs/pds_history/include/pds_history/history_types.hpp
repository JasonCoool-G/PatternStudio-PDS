#pragma once

#include "pds_history/history_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pds::history {

struct HistoryEntry {
    uint64_t seqId = 0;
    std::string timestampIso;
    std::string toolId;
    std::string summaryZh;
    std::vector<pds::geo::EntityId> affectedPieceIds;
    // Compact delta: serialized JSON array of affected pieces before & after,
    // or full document snapshot JSON when doc metadata/structure changed broadly.
    bool isFullSnapshot = false;
    std::string beforeJson;
    std::string afterJson;
    std::vector<pds::geo::EntityId> removedBeforeIds;
    std::vector<pds::geo::EntityId> addedAfterIds;
};

struct HistoryBranch {
    std::string branchName;
    std::string timestampIso;
    size_t forkedFromCursor = 0;
    std::vector<HistoryEntry> entries;
};

struct PieceDiff {
    pds::geo::EntityId pieceId = pds::geo::kInvalidId;
    std::string pieceName;
    std::vector<pds::geo::Vec2> originalWorldPoly;
    std::vector<pds::geo::Vec2> currentWorldPoly;
    double maxDisplacementMm = 0.0;
    bool isNew = false;
    bool isDeleted = false;
};

struct NestingPresetData {
    std::string rawJson;
};

} // namespace pds::history
