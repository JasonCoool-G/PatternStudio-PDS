#pragma once

#include "pds_batch/batch_export.hpp"
#include "pds_history/history_manager.hpp"
#include <atomic>
#include <string>
#include <vector>

namespace pds::batch {

struct BatchLineLog {
    int lineNo = 0;
    std::string command;
    bool ok = true;
    std::string message;
};

struct BatchRunResult {
    bool ok = false;
    bool stopped = false;
    int currentLine = 0;
    int totalLines = 0;
    std::vector<BatchLineLog> logs;
};

class PDS_BATCH_API BatchEngine {
public:
    bool loadScriptFile(const std::string& path, std::string* err = nullptr);
    void loadScriptText(const std::string& text, const std::string& baseDir = "");

    BatchRunResult runAll(pds::history::HistoryManager& history,
                          std::atomic<bool>* stopFlag = nullptr);

    BatchRunResult continueRun(pds::history::HistoryManager& history,
                               bool skipFailedLine = false,
                               std::atomic<bool>* stopFlag = nullptr);

    // Syntax & argument validation without executing mutations or file writes
    BatchRunResult dryRun() const;

    void reset();
    const BatchRunResult& lastResult() const { return result_; }
    std::string formatLogReport() const;
    std::string formatJsonReport() const;

    const std::string& baseDir() const { return baseDir_; }
    int totalLines() const { return static_cast<int>(lines_.size()); }

private:
    struct ScriptLine {
        int lineNo = 0;
        std::string rawText;
    };

    std::vector<ScriptLine> lines_;
    std::string baseDir_;
    BatchRunResult result_;

    BatchRunResult executeFrom(size_t startIdx,
                               pds::history::HistoryManager& history,
                               std::atomic<bool>* stopFlag);

    bool executeLine(const ScriptLine& line,
                     pds::history::HistoryManager& history,
                     std::atomic<bool>* stopFlag,
                     std::string& outCmd,
                     std::string& outMsg) const;

    bool validateLine(const ScriptLine& line,
                      std::string& outCmd,
                      std::string& outMsg) const;

    std::string resolvePath(const std::string& rawPath) const;
};

} // namespace pds::batch
