#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>
#include <vector>

namespace pds::geo {

struct CompareGroupEvaluation {
    EntityId groupId = kInvalidId;
    std::string name;
    double totalPlusMm = 0.0;
    double totalMinusMm = 0.0;
    double diffMm = 0.0;          // totalPlus - totalMinus
    double easeRatio = 1.0;       // totalPlus / totalMinus
    double easePercent = 0.0;     // (diff / totalMinus) * 100
};

struct FabricAreaSummary {
    std::string fabricType;
    int pieceCount = 0;
    int totalPiecesPerSet = 0;
    double netAreaM2 = 0.0;
    double cutAreaM2 = 0.0;
    double totalPerimeterM = 0.0;
};

PDS_GEO_API double measureSegmentChainLength(const PatternDocument& doc,
                                             const std::vector<SegmentTarget>& segs,
                                             bool useSewLine = true);
PDS_GEO_API CompareGroupEvaluation evaluateCompareGroup(const PatternDocument& doc,
                                                        const CompareLengthGroup& group);
PDS_GEO_API double evaluatePomItem(const PatternDocument& doc, const PomMeasurementItem& item);
PDS_GEO_API void recomputeAllPomItems(PatternDocument& doc);
PDS_GEO_API std::vector<FabricAreaSummary> computeFabricAreaSummaries(const PatternDocument& doc);

} // namespace pds::geo
