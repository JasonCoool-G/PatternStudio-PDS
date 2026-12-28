#pragma once

#include "pds_ui/main_window.hpp"
#include <string>
#include <vector>

struct StageResult {
    int stage = 0;
    std::string name;
    bool passed = false;
    std::string detail;
};

struct BusinessWorkflowReport {
    int passedCount = 0;
    int totalCount = 14;
    std::vector<StageResult> stages;
};

// Runs all 14 real-world garment pattern adjustment stages against live ToolManager,
// pds_geo, pds_history, pds_io, pds_nesting, and MainWindow UI toolbox.
BusinessWorkflowReport runBusinessWorkflowSuite(pds::ui::MainWindow* mainWin = nullptr);
