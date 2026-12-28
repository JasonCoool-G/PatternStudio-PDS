#pragma once

#include "pds_tools/tools_export.hpp"
#include <string>
#include <vector>

namespace pds::tools {

enum class ToolId : int {
    Select = 0,          // Z / End
    MovePoint,           // M
    MultiMove,           // Q
    MoveProportional,    // Ctrl+M
    MoveParallel,        // Ctrl+Shift+M
    SlidePoint,          // Shift+M
    AddPoint,            // O
    ToggleCurve,         // Shift+O
    ArcTool,             // A
    RoundCorner,         // Ctrl+R
    DeleteEntity,        // Backspace / Del
    SeamAllowance,       // S
    RemoveSeam,          // Shift+S
    SwapSewCut,          // F5
    AddNotch,            // N
    AddNotchOnPoint,     // Shift+N
    DrillHole,           // Ctrl+Alt+B
    InternalLine,        // D
    ParallelInternal,    // P
    ExtendInternal,      // E
    InternalCircle,      // Ctrl+Alt+C
    DartTool,            // Ctrl+Alt+D
    TextTool,            // T
    CutPiece,            // C
    CutByInternal,       // Ctrl+Shift+C
    JoinPieces,          // J
    HalfFold,            // H
    HalfUnfold,          // Shift+H
    BuildPiece,          // B
    RotatePiece,         // R
    AlignPoints,         // G
    Grainline,           // /
    MeasureDistance,     // Ctrl+D
    CompareSegments,     // 5
    WalkPiece,           // W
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
    MirrorInternals        // 镜像内部
};

struct ToolDescriptor {
    ToolId id;
    const char* key;           // e.g. "select", "move_point"
    const char* nameZh;
    const char* nameEn;        // Optitex PDS original name
    const char* shortcut;      // e.g. "Z", "Ctrl+Shift+M"
    const char* hintZh;        // Status bar live hint
    bool isOneShotAction;      // true if executes immediately on selection/shortcut
};

PDS_TOOLS_API const std::vector<ToolDescriptor>& allToolDescriptors();
PDS_TOOLS_API const ToolDescriptor* findToolDescriptor(ToolId id);
PDS_TOOLS_API const ToolDescriptor* findToolByKey(const std::string& key);

} // namespace pds::tools
