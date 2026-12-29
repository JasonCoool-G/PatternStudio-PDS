#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/geo_types.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace pds::geo {

enum class CornerType : int {
    Miter = 0,
    Step = 1,
    Square = 2,
    NotchExtend = 3
};

enum class NotchType : int {
    Slit = 0,    // I 型切口
    VNotch = 1,  // V 型
    TNotch = 2,  // T 型
    Castle = 3,  // BOX 方形/城墙口
    UNotch = 4,  // U 型
    LNotch = 5   // L 型
};

enum class GrainConstraint : int {
    Lock0 = 0,         // 单向顺毛 (0°)
    Allow0And180 = 1,  // 双向可倒顺 (0° / 180°)
    Allow90 = 2        // 任意90° (0° / 90° / 180° / 270°)
};

enum class InternalKind : int {
    InternalLine = 0,
    Dart = 1,
    PleatLine = 2,
    Cutout = 3,
    Reference = 4
};

struct ContourPoint {
    EntityId id = kInvalidId;
    Vec2 pos;
    bool isCurve = false;          // 弧线光滑点 vs 尖角端点
    bool isGradeMark = false;      // 仅保留 AAMA 标记（不做放码）
    double seamAllowance = 10.0;   // 本点至下一点线段的缝份宽度(mm)
    CornerType cornerType = CornerType::Miter;
};

struct Notch {
    EntityId id = kInvalidId;
    int segmentIndex = 0;          // 所在轮廓段索引
    double t = 0.5;                // 沿该段的参数 [0,1]
    NotchType type = NotchType::Slit;
    double depthMm = 4.0;
    double widthMm = 3.0;
    double angleDeg = 0.0;
};

struct DrillHole {
    EntityId id = kInvalidId;
    Vec2 pos;
    double radiusMm = 1.5;
    std::string label;
};

struct InternalShape {
    EntityId id = kInvalidId;
    std::vector<ContourPoint> points;
    bool closed = false;
    InternalKind kind = InternalKind::InternalLine;
    std::string name;
    // Round 6: internal closed-shape seam allowance & inner/outer F5 toggle
    double seamAllowance = 0.0;
    bool seamVisible = false;
    bool isCutLinePrimary = false;
    std::vector<Vec2> cachedSeamOutline;
};

struct Grainline {
    Vec2 start{-50.0, 0.0};
    Vec2 end{50.0, 0.0};
    GrainConstraint constraint = GrainConstraint::Allow0And180;
    bool visible = true;
};

struct TextAnnotation {
    EntityId id = kInvalidId;
    Vec2 pos;
    std::string text;
    double fontSizeMm = 12.0;
    double angleDeg = 0.0;
};

struct Piece {
    EntityId id = kInvalidId;
    std::string name = "未命名裁片";
    std::string code;
    std::string fabricType = "主布";
    int quantityPerSet = 1;
    bool isPairMirrored = false;
    bool isHalfFolded = false;
    int halfAxisSegIndex = -1;
    bool seamVisible = true;
    bool isCutLinePrimary = false;
    bool locked = false;
    bool visible = true;
    std::vector<ContourPoint> boundary;
    std::vector<Vec2> cachedSeamOutline;
    std::vector<Notch> notches;
    std::vector<DrillHole> drillHoles;
    std::vector<InternalShape> internals;
    Grainline grainline;
    std::vector<TextAnnotation> texts;
    Transform2D transform;
};

struct Guideline {
    EntityId id = kInvalidId;
    bool vertical = true;
    double coordMm = 0.0;
};

struct PatternDocument {
    std::string styleName = "新款式";
    std::string designer;
    UnitMode unit = UnitMode::Mm;
    std::vector<Piece> pieces;
    std::vector<Guideline> guidelines;
    std::unordered_map<std::string, std::string> fabricColors; // fabricType -> "#RRGGBB"
    uint64_t nextId = 1;

    EntityId allocId() { return nextId++; }
    PDS_GEO_API Piece* findPiece(EntityId id);
    PDS_GEO_API const Piece* findPiece(EntityId id) const;
    PDS_GEO_API int findPieceIndex(EntityId id) const;
};

// Piece utilities
PDS_GEO_API void computeSegmentBezier(const std::vector<ContourPoint>& pts, size_t segIdx, bool closed, Vec2& outC1, Vec2& outC2);
PDS_GEO_API std::vector<Vec2> rawBoundaryPoints(const Piece& piece);
PDS_GEO_API std::vector<Vec2> tessellateBoundary(const std::vector<ContourPoint>& pts, bool closed = true, double chordTolMm = 0.5);
PDS_GEO_API std::vector<Vec2> pieceWorldCutPolygon(const Piece& piece, double chordTolMm = 0.5);
PDS_GEO_API std::vector<Vec2> pieceWorldSewPolygon(const Piece& piece, double chordTolMm = 0.5);
PDS_GEO_API BBox pieceLocalBBox(const Piece& piece);
PDS_GEO_API BBox pieceWorldBBox(const Piece& piece);
PDS_GEO_API BBox documentWorldBBox(const PatternDocument& doc);
PDS_GEO_API void ensureCCWWinding(Piece& piece);
PDS_GEO_API Vec2 notchAnchorLocal(const Piece& piece, const Notch& notch, Vec2* outInwardNormal = nullptr);
PDS_GEO_API std::vector<std::vector<Vec2>> notchLocalPolylines(const Piece& piece, const Notch& notch, bool projectToSeam = false);
PDS_GEO_API void ensureValidIds(PatternDocument& doc);
PDS_GEO_API double segmentArcLength(const Piece& piece, int segIdx);
PDS_GEO_API double pieceTotalPerimeter(const Piece& piece);
PDS_GEO_API double pieceNetAreaMm2(const Piece& piece);
PDS_GEO_API Piece makeRectanglePiece(uint64_t& nextId, const std::string& name, double widthMm, double heightMm, const std::string& fabric = "主布", double seamMm = 10.0);
PDS_GEO_API Piece makeCirclePiece(uint64_t& nextId, const std::string& name, double radiusMm, const std::string& fabric = "主布", double seamMm = 10.0, int segments = 32);

} // namespace pds::geo
