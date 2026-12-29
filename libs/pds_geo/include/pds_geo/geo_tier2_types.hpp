#pragma once

#include "pds_geo/geo_types.hpp"
#include <string>
#include <vector>

namespace pds::geo {

struct SegmentTarget {
    EntityId pieceId = kInvalidId;
    int segIdx = -1;
    bool reverse = false;
};

struct EqualSegmentConstraint {
    EntityId id = kInvalidId;
    std::string name;
    std::vector<SegmentTarget> targets; // >= 2 条跨片或同片线段
    double toleranceMm = 0.25;
    bool enabled = true;
};

struct PointConnectionConstraint {
    EntityId id = kInvalidId;
    std::string name;
    EntityId pieceA = kInvalidId;
    EntityId pointA = kInvalidId;
    EntityId pieceB = kInvalidId;
    EntityId pointB = kInvalidId;
    bool maintainTangent = false;
    bool enabled = true;
};

struct PiecePoseRecord {
    EntityId pieceId = kInvalidId;
    Transform2D transform;
};

struct WorkspacePlacementBookmark {
    EntityId id = kInvalidId;
    std::string name = "默认位置";
    std::vector<PiecePoseRecord> poses;
};

struct CompareLengthGroup {
    EntityId id = kInvalidId;
    std::string name = "比对组 1";
    std::vector<SegmentTarget> plusSegments;
    std::vector<SegmentTarget> minusSegments;
    bool useSewLine = true;
};

enum class PomKind : int {
    PointToPoint = 0, // 两点直线距
    SegmentChain = 1, // 一组或多组线段弧长和
    PiecePerimeter = 2,
    PieceArea = 3
};

struct PomMeasurementItem {
    EntityId id = kInvalidId;
    std::string code;          // 如 "POM-01"
    std::string nameZh;        // 如 "胸围 1/2"
    std::string nameEn;        // 如 "Half Chest"
    PomKind kind = PomKind::SegmentChain;
    std::vector<SegmentTarget> segments;
    EntityId pieceA = kInvalidId;
    EntityId pointA = kInvalidId;
    EntityId pieceB = kInvalidId;
    EntityId pointB = kInvalidId;
    double targetMm = 0.0;     // 工艺标准目标值（面积时为 cm²）
    double toleranceMm = 3.0;  // 允许公差（±mm）
    double measuredMm = 0.0;   // 最近计算实测值
    std::string notes;
};

} // namespace pds::geo
