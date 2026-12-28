#pragma once

#include "pds_history/history_export.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_history/project_serializer.hpp"
#include <string>

namespace pds::history {

class PDS_HISTORY_API AutosaveGuard {
public:
    explicit AutosaveGuard(const std::string& recoveryFilePath = "");

    std::string recoveryPath() const { return recoveryPath_; }
    bool hasRecoveryFile() const;
    bool saveSnapshot(const HistoryManager& history, const std::string& nestingConfigJson = "");
    ProjectLoadResult recover(HistoryManager& outHistory) const;
    void clearRecovery();

    void notifyStep(const HistoryManager& history);
    void resetCounter() { stepsSinceSave_ = 0; }

private:
    std::string recoveryPath_;
    int stepsSinceSave_ = 0;
};

} // namespace pds::history
