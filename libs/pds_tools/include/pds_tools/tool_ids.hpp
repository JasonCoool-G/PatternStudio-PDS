#pragma once

#include "pds_tools/tools_export.hpp"
#include <string>
#include <vector>

namespace pds::tools {

enum class ToolId : int {
    // 0..47: Strictly preserved backward-compatible tool IDs
    Select = 0,            // Z / End
    MovePoint,             // M
    MultiMove,             // Q
    MoveProportional,      // Ctrl+M
    MoveParallel,          // Ctrl+Shift+M
    SlidePoint,            // Shift+M
    AddPoint,              // O
    ToggleCurve,           // Shift+O
    ArcTool,               // A
    RoundCorner,           // Ctrl+R
    DeleteEntity,          // Backspace / Del
    SeamAllowance,         // S
    RemoveSeam,            // Shift+S
    SwapSewCut,            // Shift+F5
    AddNotch,              // N
    AddNotchOnPoint,       // Shift+N
    DrillHole,             // Ctrl+Alt+B
    InternalLine,          // D
    ParallelInternal,      // P
    ExtendInternal,        // E
    InternalCircle,        // Ctrl+Alt+C
    DartTool,              // Ctrl+Alt+D
    TextTool,              // T
    CutPiece,              // C
    CutByInternal,         // Ctrl+Shift+C
    JoinPieces,            // J
    HalfFold,              // H
    HalfUnfold,            // Shift+H
    BuildPiece,            // B
    RotatePiece,           // R
    AlignPoints,           // G
    Grainline,             // /
    MeasureDistance,       // Ctrl+D
    CompareSegments,       // 5
    WalkPiece,             // W
    // Round 5 complete 12-category Optitex PDS 19 toolbox parity
    CreatePleat,           // L
    PleatLine,             // Shift+L
    AddFullness,           // 加容位
    CloseDart,             // 关闭死褶
    HalfClose,             // Ctrl+H
    NewRectPiece,          // 新建矩形裁片
    NewCirclePiece,        // 新建圆形裁片
    CleanupPoints,         // Ctrl+Q
    ConvertInternalToSeam, // 内部转缝份
    ArrangeWorkspace,      // Ctrl+K
    RestorePiecePos,       // Ctrl+Alt+R
    VerticalGrainline,     // 垂直基线
    MirrorInternals,       // 镜像内部

    // 48..75: Tier 2 full 2D core industrial CAD tools (strictly per contract 3.5.1)
    SeamCornerTool = 48,   // Alt+S
    MatchSeam = 49,        // 匹配/复制缝份
    DartPivot = 50,        // Shift+D
    DartMulti = 51,        // 批量多省道
    DartFan = 52,          // 扇形展省(FAN)
    PleatMulti = 53,       // 批量多褶皱
    PleatToggle = 54,      // Alt+L
    NotchAlongSeg = 55,    // Ctrl+Shift+N
    ButtonAlongSeg = 56,   // 沿线均布钮位
    TracePiece = 57,       // Ctrl+B
    FoldPiece = 58,        // Alt+F
    TrimInternal = 59,     // Shift+E
    ScalePiece = 60,       // 缩水率/比例缩放
    WalkSegments = 61,     // Alt+Shift+W
    EqualSegments = 62,    // Alt+E
    PointConnection = 63,  // Alt+C
    SegmentLength = 64,    // 精确修改段长
    TrackLineTool = 65,    // Alt+T
    ChamferCorner = 66,    // 切角倒角
    SubsegmentMove = 67,   // 子段平移/旋转
    NewPolygonPiece = 68,  // 新建多边形裁片
    NewSectorPiece = 69,   // 新建扇形裁片
    NewArcPiece = 70,      // 新建弧形裁片
    NewSpiralPiece = 71,   // 新建螺旋形裁片
    GussetTool = 72,       // 插角片生成
    AlignByLine = 73,      // Shift+G
    SelectSegment = 74,    // 选择线段工具
    SelectInternal = 75    // Shift+I
};

inline constexpr int kToolCount = 76;

struct ToolDescriptor {
    ToolId id;
    const char* key;           // e.g. "select", "move_point"
    const char* nameZh;
    const char* nameEn;        // Optitex PDS original name
    const char* shortcut;      // Optitex native shortcut, e.g. "Z", "Ctrl+Shift+M"
    const char* hintZh;        // Status bar live hint
    bool isOneShotAction;      // true if executes immediately on selection/shortcut
    const char* categoryZh;    // Category label in Chinese, e.g. "选择", "缝份", "省道"
    const char* iconId;        // PdsIconRegistry icon ID
    const char* modernShortcut;// PatternStudioHabit shortcut
};

PDS_TOOLS_API const std::vector<ToolDescriptor>& allToolDescriptors();
PDS_TOOLS_API const ToolDescriptor* findToolDescriptor(ToolId id);
PDS_TOOLS_API const ToolDescriptor& toolInfo(ToolId id);
PDS_TOOLS_API const ToolDescriptor* findToolByKey(const std::string& key);

} // namespace pds::tools
