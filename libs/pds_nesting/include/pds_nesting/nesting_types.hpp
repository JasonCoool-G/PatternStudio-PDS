#pragma once

#include "pds_nesting/nesting_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <string>
#include <vector>

namespace pds::nesting {

enum class NestingMode : int {
    FixedSets = 0,       // 指定套数（如 1~10+ 套）
    FitWithinLength = 1  // 按面料幅宽和可用长度自动计算最大完整套数
};

struct FabricNestConfig {
    std::string fabricType = "主布";
    double fabricWidthMm = 1500.0;   // 面料幅宽 (mm)
    double maxLengthMm = 3000.0;     // 可用长度限制 (mm)，仅 FitWithinLength 模式强约束
    double marginMm = 10.0;          // 边留白 (mm)
    double pieceGapMm = 5.0;         // 裁片间距 (mm)
    int requestedSets = 1;           // 指定套数
    NestingMode mode = NestingMode::FixedSets;
};

struct PlacedPiece {
    pds::geo::EntityId sourcePieceId = pds::geo::kInvalidId;
    std::string pieceName;
    std::string fabricType;
    int setIndex = 1;                // 1-based 套号
    int copyIndex = 1;               // 同套内第几件
    bool mirrored = false;           // 左右成对镜像件
    double angleDeg = 0.0;           // 旋转角度
    pds::geo::Vec2 translation;      // 世界平移
    pds::geo::Transform2D transform; // 完整变换（用于投影内部线/刀口/布纹线）
    std::vector<pds::geo::Vec2> worldCutPolygon;
    std::vector<pds::geo::Vec2> worldSewPolygon;
    pds::geo::BBox bbox;
};

struct FabricNestResult {
    std::string fabricType;
    int placedSets = 0;
    double fabricWidthMm = 1500.0;
    double usedLengthMm = 0.0;
    double maxLengthMm = 3000.0;
    double remainingLengthMm = 0.0;
    double totalPieceAreaMm2 = 0.0;
    double utilizationPercent = 0.0;
    std::vector<PlacedPiece> placements;
    bool success = false;
    bool cancelled = false;
    std::string message;
};

} // namespace pds::nesting
