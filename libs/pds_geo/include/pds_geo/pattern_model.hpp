#pragma once

#include "pds_geo/geo_export.hpp"
#include "pds_geo/geo_types.hpp"
#include "pds_geo/geo_tier2_types.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace pds::geo {

enum class CornerType : int {
    Miter = 0,         // 尖角延长相交（默认）
    Step = 1,          // 阶梯角（不等缝份直角过渡）
    Square = 2,        // 平切方角（Bevel/Square）
    NotchExtend = 3,   // 延长带刀口
    DoubleMiter = 4,   // 双斜切角（钝化长尖角）
    FoldedHem = 5,     // 折边反射角（下摆/袖口折边反折贴合侧缝）
    MirrorCorner = 6,  // 镜像角（对称沿邻边镜像）
    CutSeamAngle = 7,  // 裁剪缝角（按设定角剪齐）
    Slanted = 8,       // 斜切过渡角（不等宽斜坡连接）
    TurnedBack = 9,    // 回折止口角（门襟/开衩回折）
    Envelope = 10,     // 信封包角（45° 折叠包边角）
    MitredNotch = 11,  // 尖角+角尖V剪口标记
    ChamferBevel = 12  // 定长倒角平切
};

enum class DartFoldDir : int {
    TowardsLeg1 = 0,   // 向第一腿折倒（顺时针侧）
    TowardsLeg2 = 1,   // 向第二腿折倒（逆时针侧）
    CenterBalanced = 2 // 中分居中省帽
};

struct DartSpec {
    EntityId id = kInvalidId;
    std::string name;
    Vec2 apexLocal;               // 省尖坐标
    EntityId leg1PointId = kInvalidId; // 外轮廓第一省口点
    EntityId leg2PointId = kInvalidId; // 外轮廓第二省口点
    EntityId capPointId = kInvalidId;  // 省帽折角顶点（若轮廓已生成省帽）
    EntityId internalId = kInvalidId;  // 关联内部折线/省线 ID
    EntityId drillId = kInvalidId;     // 省尖止口钻孔 ID
    DartFoldDir foldDir = DartFoldDir::TowardsLeg1;
    double widthMm = 24.0;
    double depthMm = 90.0;
    bool isClosed = false;        // 是否处于临时收省闭合态
    bool hasCap = true;           // 是否已生成真实省帽轮廓
};

enum class PleatKind : int {
    Knife = 0,        // 刀褶（单向褶）
    Box = 1,          // 工字褶（对外双折）
    InvertedBox = 2,  // 反工字褶/暗褶（对内双折）
    Variable = 3      // 变量褶（上下开口褶深不同）
};

struct PleatSpec {
    EntityId id = kInvalidId;
    std::string name;
    PleatKind kind = PleatKind::Knife;
    int anchorSegIdx = 0;         // 主开口边索引
    double anchorT = 0.5;         // 沿边参数
    Vec2 topAnchorLocal;          // 上口中心
    Vec2 bottomAnchorLocal;       // 下口中心
    double topDepthMm = 20.0;     // 上口单折深（变量褶上口）
    double bottomDepthMm = 20.0;  // 下口单折深（变量褶下口，普通褶等于 topDepthMm）
    bool foldRight = true;        // 刀褶倒向
    bool isOpen = true;           // true=展开态(含褶量与褶帽), false=闭合预览态
    std::vector<EntityId> capPointIds;    // 轮廓上的褶帽顶点 ID
    std::vector<EntityId> internalIds;    // 关联折痕线/关闭标记内部线 ID
    std::vector<EntityId> notchIds;       // 关联褶位刀口 ID
};

struct TrackLineSnapshot {
    EntityId id = kInvalidId;
    std::string label;
    std::vector<Vec2> localPolyline;
    bool closed = true;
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

    // Tier 2 工艺拓扑与双缓冲字段（均有安全默认值）
    std::vector<DartSpec> darts;
    std::vector<PleatSpec> pleats;
    std::vector<TrackLineSnapshot> trackLines;
    bool inWorkspace = true;                 // M24: 是否当前显示在 2D 工作区
    EntityId librarySourceId = kInvalidId;   // M24: 关联纸样库母片 ID（0=已分离/独立）
    double seamCornerParamMm = 0.0;          // 折边/倒角辅助参数
    std::string notes;                       // 裁片工艺备注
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

    // M05 跨片约束
    std::vector<EqualSegmentConstraint> equalConstraints;
    std::vector<PointConnectionConstraint> pointConnections;
    // M24 纸样库与固定位置书签
    std::vector<Piece> libraryPieces;
    std::vector<WorkspacePlacementBookmark> savedPlacements;
    // M27 长度比对分组与单码 POM 测量表
    std::vector<CompareLengthGroup> compareGroups;
    std::vector<PomMeasurementItem> pomItems;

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
