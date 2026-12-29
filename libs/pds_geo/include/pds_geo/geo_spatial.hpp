#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace pds::geo {

enum FilterFlag : uint32_t {
    FilterNone           = 0,
    FilterPoint          = 1u << 0,   // 所有点 (外轮廓+内部点)
    FilterCurvePoint     = 1u << 1,   // 控制点 (弧线点 isCurve=true)
    FilterCornerPoint    = 1u << 2,   // 非控制点 (尖角点 isCurve=false)
    FilterSegment        = 1u << 3,   // 外轮廓线段
    FilterInternal       = 1u << 4,   // 内部线段 (非闭合内部线)
    FilterNotch          = 1u << 5,   // 刀口
    FilterDrillHole      = 1u << 6,   // 钻孔
    FilterDart           = 1u << 7,   // 省道
    FilterGrainline      = 1u << 8,   // 布纹线
    FilterText           = 1u << 9,   // 文字
    FilterPiece          = 1u << 10,  // 裁片
    FilterInternalPoint  = 1u << 11,  // 内部控制点/内部图形顶点
    FilterInternalClosed = 1u << 12,  // 内部闭合图形 (孔洞/袋框)
    FilterAll            = 0x1FFFu
};

enum class HitKind : int {
    None = 0,
    Point,
    Segment,
    Internal,
    Notch,
    DrillHole,
    Dart,
    Grainline,
    Text,
    Piece
};

struct HitRef {
    HitKind kind = HitKind::None;
    EntityId pieceId = kInvalidId;
    EntityId entityId = kInvalidId;
    int index = -1;     // segment index or point index
    double dist = 1e30;
    Vec2 posWorld;
};

struct MarqueeResult {
    std::vector<EntityId> pieceIds;
    std::vector<std::pair<EntityId, EntityId>> points;    // (pieceId, pointId)
    std::vector<std::pair<EntityId, int>> segments;       // (pieceId, segIdx)
    std::vector<std::pair<EntityId, EntityId>> internals; // (pieceId, internalId)
    std::vector<std::pair<EntityId, EntityId>> notches;   // (pieceId, notchId)
    std::vector<std::pair<EntityId, EntityId>> drills;    // (pieceId, holeId)
    std::vector<std::pair<EntityId, EntityId>> texts;     // (pieceId, textId)
};

class PDS_GEO_API SpatialIndex {
public:
    SpatialIndex() = default;
    explicit SpatialIndex(double cellSizeMm);

    void rebuild(const PatternDocument& doc, bool hiddenSpace = false);
    void clear();
    bool isHiddenSpace() const { return hiddenSpace_; }

    HitRef hitTest(const PatternDocument& doc, Vec2 worldPos, double radiusMm, uint32_t filterMask) const;
    MarqueeResult marqueeSelect(const PatternDocument& doc, const BBox& rect, bool crossingMode, uint32_t filterMask) const;

    size_t indexedPieceCount() const { return pieceBoxes_.size(); }
    size_t indexedPointCount() const { return totalPoints_; }

private:
    struct CellKey {
        int64_t cx = 0;
        int64_t cy = 0;
        bool operator==(const CellKey& o) const { return cx == o.cx && cy == o.cy; }
    };
    struct CellKeyHash {
        size_t operator()(const CellKey& k) const noexcept {
            uint64_t h = static_cast<uint64_t>(k.cx) * 0x9e3779b97f4a7c15ULL;
            h ^= static_cast<uint64_t>(k.cy) * 0xbf58476d1ce4e5b9ULL + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            return static_cast<size_t>(h);
        }
    };

    double cellSize_ = 120.0;
    bool hiddenSpace_ = false;
    size_t totalPoints_ = 0;
    std::vector<std::pair<EntityId, BBox>> pieceBoxes_;
    std::unordered_map<CellKey, std::vector<size_t>, CellKeyHash> grid_;

    void insertBBox(size_t pieceVecIdx, const BBox& box);
    std::vector<size_t> queryCandidates(const BBox& rect) const;
    static bool pointPassesFilter(const ContourPoint& pt, uint32_t filterMask);
};

} // namespace pds::geo
