#pragma once

#include "pds_history/history_export.hpp"
#include "pds_history/history_types.hpp"
#include "pds_geo/pattern_model.hpp"
#include <functional>
#include <string>
#include <vector>

namespace pds::history {

class PDS_HISTORY_API HistoryManager {
public:
    HistoryManager();

    void reset(const pds::geo::PatternDocument& initialDoc, const std::string& initialSummary = "导入初始底板");

    const pds::geo::PatternDocument& document() const { return currentDoc_; }
    pds::geo::PatternDocument& mutableDocument() { return currentDoc_; }
    const pds::geo::PatternDocument& baseSnapshot() const { return baseSnapshot_; }

    const std::vector<HistoryEntry>& entries() const { return entries_; }
    const std::vector<HistoryBranch>& archivedBranches() const { return archivedBranches_; }
    size_t cursor() const { return cursor_; }
    bool isDirty() const { return dirty_; }
    void clearDirty() { dirty_ = false; }

    bool canUndo() const { return cursor_ > 0; }
    bool canRedo() const { return cursor_ < entries_.size(); }

    // Execute a mutation and record a compact delta entry.
    // Returns true if mutator reported change.
    bool executeMutation(const std::string& toolId,
                         const std::string& summaryZh,
                         const std::vector<pds::geo::EntityId>& affectedPieceIds,
                         const std::function<bool(pds::geo::PatternDocument&)>& mutator);

    // Execute a full-document structural mutation (import/delete piece/cut/join).
    bool executeFullMutation(const std::string& toolId,
                             const std::string& summaryZh,
                             const std::function<bool(pds::geo::PatternDocument&)>& mutator);

    // Coalesce high-frequency drag operations into a single history step.
    void beginCoalesce(const std::string& mergeKey, const std::string& toolId,
                       const std::string& summaryZh,
                       const std::vector<pds::geo::EntityId>& affectedPieceIds);
    void updateCoalesced(const std::function<void(pds::geo::PatternDocument&)>& mutator);
    void endCoalesce(bool commit);

    bool undo();
    bool redo();
    bool jumpTo(size_t targetCursor);

    // Compare baseSnapshot vs currentDoc_
    std::vector<PieceDiff> computeOriginalDiff() const;
    double maxOriginalDeviationMm() const;

    // Serialization helpers (used by ProjectSerializer)
    std::string exportStateJson(const std::string& nestingConfigJson = "") const;
    bool importStateJson(const std::string& json, std::string* outNestingConfigJson = nullptr, std::string* outError = nullptr);

    static std::string serializeDocumentJson(const pds::geo::PatternDocument& doc);
    static bool deserializeDocumentJson(const std::string& json, pds::geo::PatternDocument& outDoc, std::string* outError = nullptr);

private:
    pds::geo::PatternDocument baseSnapshot_;
    pds::geo::PatternDocument currentDoc_;
    std::vector<HistoryEntry> entries_;
    std::vector<HistoryBranch> archivedBranches_;
    size_t cursor_ = 0;
    uint64_t nextSeqId_ = 1;
    bool dirty_ = false;

    bool coalescing_ = false;
    std::string coalesceKey_;
    std::string coalesceToolId_;
    std::string coalesceSummary_;
    std::vector<pds::geo::EntityId> coalesceIds_;
    std::string coalesceBeforeJson_;

    void applyEntryForward(const HistoryEntry& e);
    void applyEntryBackward(const HistoryEntry& e);
    void archiveFutureIfBranched();
};

} // namespace pds::history
