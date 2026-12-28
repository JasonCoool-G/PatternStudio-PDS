#pragma once

#include "pds_tools/tools_export.hpp"
#include "pds_geo/geo_spatial.hpp"
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace pds::tools {

enum class FilterPreset : int {
    All = 0,
    PointsOnly = 1,
    InternalsOnly = 2,
    PiecesOnly = 3,
    // Round 6 granular filter presets
    CurvePointsOnly = 4,     // 控制点 (弧线点 isCurve=true)
    CornerPointsOnly = 5,    // 非控制点 (尖角点 isCurve=false)
    InternalPointsOnly = 6,  // 内部控制点
    InternalLinesOnly = 7,   // 内部线段
    InternalClosedOnly = 8   // 内部闭合图形
};

class PDS_TOOLS_API SelectionFilter {
public:
    SelectionFilter();

    uint32_t mask() const { return mask_; }
    void setMask(uint32_t m) { mask_ = m; }
    bool isEnabled(pds::geo::FilterFlag flag) const { return (mask_ & flag) != 0; }
    void setEnabled(pds::geo::FilterFlag flag, bool on);
    void toggle(pds::geo::FilterFlag flag);
    void applyPreset(FilterPreset preset);

private:
    uint32_t mask_ = pds::geo::FilterAll;
};

struct SegmentRef {
    pds::geo::EntityId pieceId = pds::geo::kInvalidId;
    int segIdx = -1;
    bool operator<(const SegmentRef& o) const {
        if (pieceId != o.pieceId) return pieceId < o.pieceId;
        return segIdx < o.segIdx;
    }
};

struct PointRef {
    pds::geo::EntityId pieceId = pds::geo::kInvalidId;
    pds::geo::EntityId pointId = pds::geo::kInvalidId;
    bool operator<(const PointRef& o) const {
        if (pieceId != o.pieceId) return pieceId < o.pieceId;
        return pointId < o.pointId;
    }
};

struct PDS_TOOLS_API SelectionState {
    std::set<pds::geo::EntityId> pieceIds;
    std::set<PointRef> points;
    std::set<SegmentRef> segments;
    std::set<std::pair<pds::geo::EntityId, pds::geo::EntityId>> notches;
    std::set<std::pair<pds::geo::EntityId, pds::geo::EntityId>> drills;
    std::set<std::pair<pds::geo::EntityId, pds::geo::EntityId>> internals;
    std::set<std::pair<pds::geo::EntityId, pds::geo::EntityId>> texts;

    void clear();
    bool empty() const;
    size_t totalCount() const;
    std::vector<pds::geo::EntityId> pointIdsForPiece(pds::geo::EntityId pieceId) const;
    void applyHit(const pds::geo::HitRef& hit, bool shiftAdd, bool ctrlSub);
    void applyMarquee(const pds::geo::MarqueeResult& mq, bool shiftAdd, bool ctrlSub);
};

} // namespace pds::tools
