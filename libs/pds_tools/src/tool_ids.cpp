#include "pds_tools/tool_ids.hpp"

namespace pds::tools {

const std::vector<ToolDescriptor>& allToolDescriptors() {
    static const std::vector<ToolDescriptor> kTools = {
        {ToolId::Select,           "select",             "选择工具",       "Select Tool",             "Z",            "单击选择图元；空白处向右框选(包含)或向左框选(交叉)；拖动已选点/裁片可移动", false},
        {ToolId::MovePoint,        "move_point",         "移动点",         "Move Point",              "M",            "拖动单个轮廓点，或同时拖动所有已选中的点；可在底部输入精确 ΔX/ΔY", false},
        {ToolId::MultiMove,        "multi_move",         "框选多点移动",   "Multi Move",              "Q",            "在空白处拉框多选控制点(Shift加选/Ctrl减选)，再拖动任一点同步移动", false},
        {ToolId::MoveProportional, "move_proportional",  "比例移动",       "Move Proportional",       "Ctrl+M",       "拖动轮廓点或线段，相邻点按距离比例平滑过渡", false},
        {ToolId::MoveParallel,     "move_parallel",      "平行移动边",     "Move Parallel",           "Ctrl+Shift+M", "沿线段法向整体平移该边；可在底部输入精确偏移(mm)", false},
        {ToolId::SlidePoint,       "slide_point",        "沿线滑动点",     "Slide Point",             "Shift+M",      "沿裁片外轮廓切向滑动点位置而不改变边方向", false},
        {ToolId::AddPoint,         "add_point",          "线上加点",       "Add Point on Contour",    "O",            "在裁片轮廓线段上单击添加新的角点/控制点", false},
        {ToolId::ToggleCurve,      "toggle_curve",       "弧线/尖角切换",  "Toggle Curve Point",      "Shift+O",      "单击点切换弧线光滑属性，或对当前已选点批量切换", true},
        {ToolId::ArcTool,          "arc_tool",           "弧形工具",       "Arc Tool",                "A",            "依次单击同一裁片的两个点生成圆弧，可在底部输入拱高(mm)", false},
        {ToolId::RoundCorner,      "round_corner",       "圆角倒角",       "Round Corner",            "Ctrl+R",       "单击尖角点或对已选点做切线圆角倒角(可设半径)", false},
        {ToolId::DeleteEntity,     "delete_entity",      "删除图元",       "Delete Entity",           "Del",          "单击或按 Del 删除选中的点、刀口、钻孔、内部线、文字或整片", true},
        {ToolId::SeamAllowance,    "seam_allowance",     "加改缝份",       "Seam Allowance",          "S",            "单击裁片或线段设置缝份宽度(mm)，默认10mm", false},
        {ToolId::RemoveSeam,       "remove_seam",        "移除缝份",       "Remove Seam",             "Shift+S",      "单击或对当前选中裁片一键清零缝份", true},
        {ToolId::SwapSewCut,       "swap_sew_cut",       "交换净/毛几何",  "Swap Sew / Cut Geometry", "Shift+F5",     "互换实际净样缝线与毛样剪线几何轮廓，缝线剪线位置保持不动", true},
        {ToolId::AddNotch,         "add_notch",          "添加刀口",       "Add Notch",               "N",            "在轮廓线段上单击添加对位刀口(V型/平口/T型/凹口)", false},
        {ToolId::AddNotchOnPoint,  "add_notch_on_point", "点上加刀口",     "Add Notch on Point",      "Shift+N",      "在轮廓顶点位置精准添加刀口", false},
        {ToolId::DrillHole,        "drill_hole",         "钻孔/钮位",      "Drill / Button Hole",     "Ctrl+Alt+B",   "在裁片内部单击放置钻孔或扣眼定位点", false},
        {ToolId::InternalLine,     "internal_line",      "绘制内部线",     "Draw Internal Line",      "D",            "连续单击放置内部线节点，右键或回车完成绘制", false},
        {ToolId::ParallelInternal, "parallel_internal",  "平行内部线",     "Parallel Internal",       "P",            "单击裁片轮廓边向内偏移生成平行内部参考线", false},
        {ToolId::ExtendInternal,   "extend_internal",    "延伸内部线",     "Extend Internal",         "E",            "单击内部线将其两端延伸至裁片外轮廓边界", false},
        {ToolId::InternalCircle,   "internal_circle",    "内部圆/挖孔",    "Internal Circle",         "Ctrl+Alt+C",   "在裁片内单击生成闭合圆形内部线/挖孔", false},
        {ToolId::DartTool,         "dart_tool",          "省道/转省",      "Dart / Rotate Dart",      "Ctrl+Alt+D",   "单击轮廓边创建省道；先单击已有省道再点目标边可转移省道", false},
        {ToolId::TextTool,         "text_tool",          "内部文字标注",   "Text Annotation",         "T",            "在裁片内部单击添加工艺备注文字", false},
        {ToolId::CutPiece,         "cut_piece",          "两点剪开裁片",   "Cut Piece by Line",       "C",            "在裁片上先后单击两点拉出剪开线，一分为二", false},
        {ToolId::CutByInternal,    "cut_by_internal",    "沿内部线剪开",   "Cut by Internal",         "Ctrl+Shift+C", "单击裁片内的参考线，沿该线将裁片剪成两片", false},
        {ToolId::JoinPieces,       "join_pieces",        "合并裁片",       "Join Pieces",             "J",            "依次单击两片待拼合边(或先选2条边后按J)合并为一整片", false},
        {ToolId::HalfFold,         "half_fold",          "设为对称半片",   "Set Half / Fold",         "H",            "单击中心对称边，将该裁片标记为对折半片", false},
        {ToolId::HalfUnfold,       "half_unfold",        "展开对称全片",   "Unfold Half Piece",       "Shift+H",      "沿对称轴镜像展开为完整左右对称裁片", true},
        {ToolId::BuildPiece,       "build_piece",        "内部提取建新片", "Build Piece from Internal","B",           "单击闭合内部形状提取生成独立新裁片", false},
        {ToolId::RotatePiece,      "rotate_piece",       "旋转裁片",       "Rotate Piece",            "R",            "拖动裁片自由旋转，或在底部输入旋转角度(°)", false},
        {ToolId::AlignPoints,      "align_points",       "对齐控制点",     "Align Points",            "G",            "单击参考点，将所有已选点水平对齐(按住Shift则垂直对齐)", false},
        {ToolId::Grainline,        "grainline",          "设置布纹线",     "Set Grainline",           "/",            "在裁片内按住拖动画出新的布纹方向线", false},
        {ToolId::MeasureDistance,  "measure_distance",   "距离测量",       "Measure Distance",        "Ctrl+D",       "拖动或点击两点实时测量直线距离、ΔX、ΔY与角度", false},
        {ToolId::CompareSegments,  "compare_segments",   "线段长度比对",   "Compare Segments",        "5",            "依次选择两条轮廓边，精确计算长度差与吃势%", false},
        {ToolId::WalkPiece,             "walk_piece",               "拼合走边校验",   "Walk Piece",               "W",          "选择点或剪口给移动纸样步行；Ctrl+W 步行选项 / F11 换向 / F12 打眼刀 / Esc 复位", false},
        {ToolId::CreatePleat,           "create_pleat",             "生褶/工字褶",    "Create Pleat",             "L",          "单击轮廓边插入生褶/工字褶并自动展开褶量", false},
        {ToolId::PleatLine,             "pleat_line",               "生褶线",         "Pleat Line",               "Shift+L",    "单击轮廓边在裁片内部创建褶位参考线", false},
        {ToolId::AddFullness,           "add_fullness",             "剪开加容位",     "Add Fullness",             "",           "先后单击两点确定剪开线，自动切开并扇形展开容位", false},
        {ToolId::CloseDart,             "close_dart",               "关闭死褶",       "Close Dart",               "",           "单击已有死褶/省道并将其闭合收省", true},
        {ToolId::HalfClose,             "half_close",               "关闭半片",       "Close Half Piece",         "Ctrl+H",     "单击对称轴边将展开全片重新折叠回对称半片", true},
        {ToolId::NewRectPiece,          "new_rect_piece",           "新建矩形裁片",   "New Rectangle Piece",      "",           "按宽高、面料与缝份快速创建新矩形裁片", true},
        {ToolId::NewCirclePiece,        "new_circle_piece",         "新建圆形裁片",   "New Circle Piece",         "",           "按半径、面料与缝份快速创建新圆形裁片", true},
        {ToolId::CleanupPoints,         "cleanup_points",           "清除多余点",     "Cleanup Points",           "Ctrl+Q",     "自动移除共线冗余控制点并保持裁片几何不变", true},
        {ToolId::ConvertInternalToSeam, "convert_internal_to_seam", "内部转缝份",     "Convert Internal to Seam", "",           "单击内部闭合/折线轮廓并将其转换为缝份边界", false},
        {ToolId::ArrangeWorkspace,      "arrange_workspace",        "按排工作区",     "Arrange Workspace",        "Ctrl+K",     "自动将画布全部裁片整齐平铺排列（零重叠）", true},
        {ToolId::RestorePiecePos,       "restore_piece_pos",        "复原之前位置",   "Restore Piece Position",   "Ctrl+Alt+R", "将选中裁片复位到初始导入底板的坐标与角度", true},
        {ToolId::VerticalGrainline,     "vertical_grainline",       "垂直基线",       "Vertical Grainline",       "",           "一键将选中裁片的布纹线设为垂直居中方向", true},
        {ToolId::MirrorInternals,       "mirror_internals",         "沿选边镜像内部", "Mirror Internals",         "",           "单击对称轴边将裁片内部线/钻孔镜像复制到另一侧", false},
    };
    return kTools;
}

const ToolDescriptor* findToolDescriptor(ToolId id) {
    for (const auto& t : allToolDescriptors()) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

const ToolDescriptor* findToolByKey(const std::string& key) {
    for (const auto& t : allToolDescriptors()) {
        if (key == t.key) return &t;
    }
    return nullptr;
}

} // namespace pds::tools
