#pragma once

#include "pds_nesting/nesting_export.hpp"
#include "pds_nesting/nesting_types.hpp"
#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace pds::nesting {

using ProgressCallback = std::function<void(int percent, const std::string& status)>;

class PDS_NESTING_API NestingEngine {
public:
    static std::vector<std::string> listFabricTypes(const pds::geo::PatternDocument& doc);

    static FabricNestResult nestFabric(const pds::geo::PatternDocument& doc,
                                       const FabricNestConfig& config,
                                       std::atomic<bool>* cancelFlag = nullptr,
                                       const ProgressCallback& progress = nullptr);

    static std::vector<FabricNestResult> nestAllFabrics(const pds::geo::PatternDocument& doc,
                                                        const std::vector<FabricNestConfig>& configs,
                                                        std::atomic<bool>* cancelFlag = nullptr,
                                                        const ProgressCallback& progress = nullptr);

    // Built-in geometric verifier: returns count of overlapping placed piece pairs (0 = perfect!)
    static int countOverlaps(const FabricNestResult& result);
    static bool allWithinWidth(const FabricNestResult& result, double tolMm = 0.5);
};

} // namespace pds::nesting
