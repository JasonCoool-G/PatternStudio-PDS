#include "pds_tools/tool_ids.hpp"

namespace pds::tools {

const std::vector<ToolDescriptor>& allToolDescriptors() {
    static const std::vector<ToolDescriptor> kTools = {
        // 0..47: Strictly preserved backward-compatible keys and enum indices
        {ToolId::Select,                "select",                   "选择工具",         "Select Tool",                 "Z",            "单击选择图元；空白处向右框选(包含)或向左框选(交叉)；拖动已选点/裁片可移动", false, "选择", "select",            "Z"},
        {ToolId::MovePoint,             "move_point",               "移动点",           "Move Point",                  "M",            "拖动单个轮廓点，或同时拖动所有已选中的点；可在底部输入精确 ΔX/ΔY",           false, "移动", "move_point",        "M"},
        {ToolId::MultiMove,             "multi_move",               "框选多点移动",     "Multi Move",                  "Q",            "在空白处拉框多选控制点(Shift加选/Ctrl减选)，再拖动任一点同步移动",           false, "移动", "multi_move",        "Q"},
        {ToolId::MoveProportional,      "move_proportional",        "比例移动",         "Move Proportional",           "Ctrl+M",       "拖动轮廓点或线段，相邻点按距离比例平滑过渡",                                 false, "移动", "move_prop",         "Ctrl+M"},
        {ToolId::MoveParallel,          "move_parallel",            "平行移动边",       "Move Parallel",               "Ctrl+Shift+M", "沿线段法向整体平移该边；可在底部输入精确偏移(mm)",                           false, "移动", "move_parallel",     "Ctrl+Shift+M"},
        {ToolId::SlidePoint,            "slide_point",              "沿线滑动点",       "Slide Point",                 "Shift+M",      "沿裁片外轮廓切向滑动点位置而不改变边方向",                                   false, "移动", "slide_point",       "Shift+M"},
        {ToolId::AddPoint,              "add_point",                "线上加点",         "Add Point on Contour",        "O",            "在裁片轮廓线段上单击添加新的角点/控制点",                                    false, "点线", "add_point",         "O"},
        {ToolId::ToggleCurve,           "toggle_curve",             "弧线/尖角切换",    "Toggle Curve Point",          "Shift+O",      "单击点切换弧线光滑属性，或对当前已选点批量切换",                             true,  "点线", "toggle_curve",      "Shift+O"},
        {ToolId::ArcTool,               "arc_tool",                 "弧形工具",         "Arc Tool",                    "A",            "依次单击同一裁片的两个点生成圆弧，可在底部输入拱高(mm)",                     false, "点线", "arc",               "A"},
        {ToolId::RoundCorner,           "round_corner",             "圆角倒角",         "Round Corner",                "Ctrl+R",       "单击尖角点或对已选点做切线圆角倒角(可设半径)",                               false, "点线", "round_corner",      "Ctrl+R"},
        {ToolId::DeleteEntity,          "delete_entity",            "删除图元",         "Delete Entity",               "Del",          "单击或按 Del 删除选中的点、刀口、钻孔、内部线、文字或整片",                  true,  "编辑", "delete",            "Del"},
        {ToolId::SeamAllowance,         "seam_allowance",           "加改缝份",         "Seam Allowance",              "S",            "单击裁片或线段设置缝份宽度(mm)，默认10mm",                                   false, "缝份", "seam",              "S"},
        {ToolId::RemoveSeam,            "remove_seam",              "移除缝份",         "Remove Seam",                 "Shift+S",      "单击或对当前选中裁片一键清零缝份",                                           true,  "缝份", "remove_seam",       "Shift+S"},
        {ToolId::SwapSewCut,            "swap_sew_cut",             "交换净/毛几何",    "Swap Sew / Cut Geometry",     "Shift+F5",     "互换实际净样缝线与毛样剪线几何轮廓，缝线剪线位置保持不动",                   true,  "缝份", "swap_sew_cut",      "Shift+F5"},
        {ToolId::AddNotch,              "add_notch",                "添加刀口",         "Add Notch",                   "N",            "在轮廓线段上单击添加对位刀口(V型/平口/T型/凹口)",                            false, "刀口", "notch",             "N"},
        {ToolId::AddNotchOnPoint,       "add_notch_on_point",       "点上加刀口",       "Add Notch on Point",          "Shift+N",      "在轮廓顶点位置精准添加刀口",                                                 false, "刀口", "notch_point",       "Shift+N"},
        {ToolId::DrillHole,             "drill_hole",               "钻孔/钮位",        "Drill / Button Hole",         "Ctrl+Alt+B",   "在裁片内部单击放置钻孔或扣眼定位点",                                         false, "钻孔", "drill",             "Ctrl+Alt+B"},
        {ToolId::InternalLine,          "internal_line",            "绘制内部线",       "Draw Internal Line",          "D",            "连续单击放置内部线节点，右键或回车完成绘制",                                 false, "图形", "internal_line",     "D"},
        {ToolId::ParallelInternal,      "parallel_internal",        "平行内部线",       "Parallel Internal",           "P",            "单击裁片轮廓边向内偏移生成平行内部参考线",                                   false, "图形", "parallel_internal", "P"},
        {ToolId::ExtendInternal,        "extend_internal",          "延伸内部线",       "Extend Internal",             "E",            "单击内部线将其两端延伸至裁片外轮廓边界",                                     false, "图形", "extend_internal",   "E"},
        {ToolId::InternalCircle,        "internal_circle",          "内部圆/挖孔",      "Internal Circle",             "Ctrl+Alt+C",   "在裁片内单击生成闭合圆形内部线/挖孔",                                        false, "图形", "internal_circle",   "Ctrl+Alt+C"},
        {ToolId::DartTool,              "dart_tool",                "省道/转省",        "Dart / Rotate Dart",          "Ctrl+Alt+D",   "单击轮廓边创建省道；先单击已有省道再点目标边可转移省道",                     false, "省道", "dart",              "Ctrl+Alt+D"},
        {ToolId::TextTool,              "text_tool",                "内部文字标注",     "Text Annotation",             "T",            "在裁片内部单击添加工艺备注文字",                                             false, "图形", "text",              "T"},
        {ToolId::CutPiece,              "cut_piece",                "两点剪开裁片",     "Cut Piece by Line",           "C",            "在裁片上先后单击两点拉出剪开线，一分为二",                                   false, "建片", "cut",               "C"},
        {ToolId::CutByInternal,         "cut_by_internal",          "沿内部线剪开",     "Cut by Internal",             "Ctrl+Shift+C", "单击裁片内的参考线，沿该线将裁片剪成两片",                                   false, "建片", "cut_internal",      "Ctrl+Shift+C"},
        {ToolId::JoinPieces,            "join_pieces",              "合并裁片",         "Join Pieces",                 "J",            "依次单击两片待拼合边(或先选2条边后按J)合并为一整片",                         false, "建片", "join",              "J"},
        {ToolId::HalfFold,              "half_fold",                "设为对称半片",     "Set Half / Fold",             "H",            "单击中心对称边，将该裁片标记为对折半片",                                     false, "建片", "half_fold",         "H"},
        {ToolId::HalfUnfold,            "half_unfold",              "展开对称全片",     "Unfold Half Piece",           "Shift+H",      "沿对称轴镜像展开为完整左右对称裁片",                                         true,  "建片", "unfold",            "Shift+H"},
        {ToolId::BuildPiece,            "build_piece",              "内部提取建新片",   "Build Piece from Internal",   "B",            "单击闭合内部形状提取生成独立新裁片",                                         false, "建片", "build_piece",       "B"},
        {ToolId::RotatePiece,           "rotate_piece",             "旋转裁片",         "Rotate Piece",                "R",            "拖动裁片自由旋转，或在底部输入旋转角度(°)",                                  false, "修改", "rotate",            "R"},
        {ToolId::AlignPoints,           "align_points",             "对齐控制点",       "Align Points",                "G",            "单击参考点，将所有已选点水平对齐(按住Shift则垂直对齐)",                      false, "点线", "align_points",      "G"},
        {ToolId::Grainline,             "grainline",                "设置布纹线",       "Set Grainline",               "/",            "在裁片内按住拖动画出新的布纹方向线",                                         false, "基线", "grainline",         "/"},
        {ToolId::MeasureDistance,       "measure_distance",         "距离测量",         "Measure Distance",            "Ctrl+D",       "拖动或点击两点实时测量直线距离、ΔX、ΔY与角度",                               false, "测量", "measure",           "Ctrl+D"},
        {ToolId::CompareSegments,       "compare_segments",         "线段长度比对",     "Compare Segments",            "5",            "依次选择两条轮廓边，精确计算长度差与吃势%",                                  false, "测量", "compare",           "5"},
        {ToolId::WalkPiece,             "walk_piece",               "拼合走边校验",     "Walk Piece",                  "W",            "选择点或剪口给移动纸样步行；Ctrl+W 步行选项 / F11 换向 / F12 打眼刀 / Esc 复位", false, "步行", "walk",              "W"},
        {ToolId::CreatePleat,           "create_pleat",             "生褶/工字褶",      "Create Pleat",                "L",            "单击轮廓边插入生褶/工字褶并自动展开褶量",                                    false, "褶皱", "pleat",             "L"},
        {ToolId::PleatLine,             "pleat_line",               "生褶线",           "Pleat Line",                  "Shift+L",      "单击轮廓边在裁片内部创建褶位参考线",                                         false, "褶皱", "pleat",             "Shift+L"},
        {ToolId::AddFullness,           "add_fullness",             "剪开加容位",       "Add Fullness",                "",             "先后单击两点确定剪开线，自动切开并扇形展开容位",                             false, "褶皱", "fullness",          ""},
        {ToolId::CloseDart,             "close_dart",               "关闭死褶",         "Close Dart",                  "",             "单击已有死褶/省道并将其闭合收省",                                            true,  "省道", "dart",              ""},
        {ToolId::HalfClose,             "half_close",               "关闭半片",         "Close Half Piece",            "Ctrl+H",       "单击对称轴边将展开全片重新折叠回对称半片",                                   true,  "建片", "half_fold",         "Ctrl+H"},
        {ToolId::NewRectPiece,          "new_rect_piece",           "新建矩形裁片",     "New Rectangle Piece",         "",             "按宽高、面料与缝份快速创建新矩形裁片",                                       true,  "建片", "rect_piece",        ""},
        {ToolId::NewCirclePiece,        "new_circle_piece",         "新建圆形裁片",     "New Circle Piece",            "",             "按半径、面料与缝份快速创建新圆形裁片",                                       true,  "建片", "circle_piece",      ""},
        {ToolId::CleanupPoints,         "cleanup_points",           "清除多余点",       "Cleanup Points",              "Ctrl+Q",       "自动移除共线冗余控制点并保持裁片几何不变",                                   true,  "点线", "cleanup",           "Ctrl+Q"},
        {ToolId::ConvertInternalToSeam, "convert_internal_to_seam", "内部转缝份",       "Convert Internal to Seam",    "",             "单击内部闭合/折线轮廓并将其转换为缝份边界",                                  false, "缝份", "internal_seam",     ""},
        {ToolId::ArrangeWorkspace,      "arrange_workspace",        "按排工作区",       "Arrange Workspace",           "Ctrl+K",       "自动将画布全部裁片整齐平铺排列（零重叠）",                                   true,  "工作区", "arrange",         "Ctrl+K"},
        {ToolId::RestorePiecePos,       "restore_piece_pos",        "复原之前位置",     "Restore Piece Position",      "Ctrl+Alt+R",   "将选中裁片复位到初始导入底板的坐标与角度",                                   true,  "工作区", "restore_pos",     "Ctrl+Alt+R"},
        {ToolId::VerticalGrainline,     "vertical_grainline",       "垂直基线",         "Vertical Grainline",          "",             "一键将选中裁片的布纹线设为垂直居中方向",                                     true,  "基线", "vertical_grain",    ""},
        {ToolId::MirrorInternals,       "mirror_internals",         "沿选边镜像内部",   "Mirror Internals",            "",             "单击对称轴边将裁片内部线/钻孔镜像复制到另一侧",                              false, "图形", "flip_h",            ""},

        // 48..75: Tier 2 full 2D core industrial CAD tools (strictly per contract 3.5.1)
        {ToolId::SeamCornerTool,        "seam_corner",              "工业缝角处理",     "Seam Corner Tool",            "Alt+S",        "单击轮廓顶点设置13种工业缝角(尖角/阶梯/平切/折边/镜像/信封等)，Shift循环切换", false, "缝份", "seam_corner",       "Alt+S"},
        {ToolId::MatchSeam,             "match_seam",               "匹配/复制缝份",    "Match / Copy Seam",           "",             "先单击源轮廓边(或源裁片)，再单击目标边(或目标裁片)精确复制匹配缝份",         false, "缝份", "match_seam",        ""},
        {ToolId::DartPivot,             "dart_pivot",               "枢轴建省/转省",    "Dart by Pivot / Rotate",      "Shift+D",      "单击省尖枢轴(或已有省道)，再单击目标轮廓边按刚体旋转建省或转移省道",         false, "省道", "dart_pivot",        "Shift+D"},
        {ToolId::DartMulti,             "dart_multi",               "批量多省道",       "Multiple Darts",              "",             "单击轮廓边按数量/省宽/省深等距批量生成多条带省帽省道",                       false, "省道", "dart_multi",        ""},
        {ToolId::DartFan,               "dart_fan",                 "扇形展省(FAN)",    "Fan Spread Darts",            "",             "先单击铰链点，再依次单击多条剪开目标点，右键/回车完成扇形展省",              false, "省道", "dart_fan",          ""},
        {ToolId::PleatMulti,            "pleat_multi",              "批量多褶皱",       "Multiple Pleats",             "",             "单击轮廓边按数量、褶深与间距批量生成刀褶/工字褶/反褶/变量褶",                false, "褶皱", "pleat_knife",       ""},
        {ToolId::PleatToggle,           "pleat_toggle",             "开/闭褶切换",      "Toggle Pleat Open/Closed",    "Alt+L",        "单击褶皱或裁片一键切换展开态(含褶帽)与闭合预览态",                           true,  "褶皱", "pleat_toggle",      "Alt+L"},
        {ToolId::NotchAlongSeg,         "notch_along_seg",          "沿线均布刀口",     "Notches Along Segment",       "Ctrl+Shift+N", "单击轮廓边按数量与两端边距自动等距均布对位刀口",                             false, "刀口", "notch_along",       "Ctrl+Shift+N"},
        {ToolId::ButtonAlongSeg,        "button_along_seg",         "沿线均布钮位",     "Buttons Along Segment",       "",             "单击轮廓边按数量、内缩距与边距自动均布钮位钻孔",                             false, "钻孔", "button_along",      ""},
        {ToolId::TracePiece,            "trace_piece",              "描绘边界建片",     "Trace Segments Piece",        "Ctrl+B",       "依次单击多条相连轮廓边围成闭合区域，右键/回车描绘提取独立新裁片",            false, "建片", "trace_piece",       "Ctrl+B"},
        {ToolId::FoldPiece,             "fold_piece",               "纸样对折",         "Fold Piece Along Line",       "Alt+F",        "在裁片上单击两点拉出折线，按指定侧将纸样沿线对折生成对称片",                 false, "建片", "fold_piece",        "Alt+F"},
        {ToolId::TrimInternal,          "trim_internal",            "修剪内部线",       "Trim Internal Line",          "Shift+E",      "单击内部线自动修剪超出外轮廓的多余部分；Shift+单击可连接两条开放内部线",     false, "图形", "trim_internal",     "Shift+E"},
        {ToolId::ScalePiece,            "scale_piece",              "缩水率/比例缩放",  "Scale / Shrinkage Piece",     "",             "单击裁片或在底部输入经纬向缩放百分比(X%, Y%)执行缩水率缩放并保刀口钻孔",     false, "修改", "scale_piece",       ""},
        {ToolId::WalkSegments,          "walk_segments",            "多段连续步行",     "Walk Multiple Segments",      "Alt+Shift+W",  "依次选择移动片多段边(右键确认)，再选固定片多段边并沿线连续步行拼合",         false, "步行", "walk_segments",     "Alt+Shift+W"},
        {ToolId::EqualSegments,         "equal_segments",           "相等线段约束",     "Equal Segments Constraint",   "Alt+E",        "依次单击两条或多条跨片/同片线段建立相等线段长度约束并实时求解",              false, "约束", "equal_segments",    "Alt+E"},
        {ToolId::PointConnection,       "point_connection",         "跨片点连接约束",   "Point Connection Constraint", "Alt+C",        "依次单击两片裁片的轮廓顶点建立跨片点连接约束并自动求解对齐",                 false, "约束", "point_connection",  "Alt+C"},
        {ToolId::SegmentLength,         "segment_length",           "精确修改段长",     "Set Segment Length",          "",             "单击轮廓边选中并在底部输入目标长度(mm)回车精确调整段长",                     false, "测量", "segment_length",    ""},
        {ToolId::TrackLineTool,         "track_line",               "痕迹线对比",       "Track Line Comparison",       "Alt+T",        "单击裁片保存当前轮廓痕迹线虚影供修改前后对比；Shift+单击清空痕迹线",         true,  "测量", "track_line",        "Alt+T"},
        {ToolId::ChamferCorner,         "chamfer_corner",           "切角倒角",         "Chamfer Corner",              "",             "单击尖角顶点或在底部输入切角距离(mm)生成平直斜切倒角",                       false, "点线", "chamfer",           ""},
        {ToolId::SubsegmentMove,        "subsegment_move",          "子段平移/旋转",    "Move / Rotate Subsegment",    "",             "依次单击子段起止点，拖动平移该子段轮廓(按住Shift则绕中点旋转)",              false, "移动", "subsegment",        ""},
        {ToolId::NewPolygonPiece,       "new_polygon_piece",        "新建多边形裁片",   "New Polygon Piece",           "",             "单击画布按边数与外接圆半径快速创建正多边形裁片",                             true,  "建片", "polygon_piece",     ""},
        {ToolId::NewSectorPiece,        "new_sector_piece",         "新建扇形裁片",     "New Sector Piece",            "",             "单击画布按内外半径与圆心角创建扇形/伞裙/荷叶边裁片",                         true,  "建片", "sector_piece",      ""},
        {ToolId::NewArcPiece,           "new_arc_piece",            "新建弧形裁片",     "New Arc Piece",               "",             "单击画布按带宽与上下弧长创建弧形腰头/领座裁片",                              true,  "建片", "arc_piece",         ""},
        {ToolId::NewSpiralPiece,        "new_spiral_piece",         "新建螺旋形裁片",   "New Spiral Piece",            "",             "单击画布按圈数、内径与带宽创建螺旋荷叶边裁片",                               true,  "建片", "spiral_piece",      ""},
        {ToolId::GussetTool,            "gusset_tool",              "插角片生成",       "Create Gusset Piece",         "",             "单击画布按宽、长与顶部拱高生成菱形/插角片(袖底/裤裆插片)",                   true,  "建片", "gusset",            ""},
        {ToolId::AlignByLine,           "align_by_line",            "沿参考线对齐",     "Align Points by Line",        "Shift+G",      "先选控制点，再单击两点定义参考直线，将所选点正交投影对齐到该线",             false, "点线", "align_line",        "Shift+G"},
        {ToolId::SelectSegment,         "select_segment",           "选择线段工具",     "Select Segment Tool",         "",             "专用轮廓线段拾取与框选工具(Shift加选 / Ctrl减选)",                           false, "选择", "select_seg",        ""},
        {ToolId::SelectInternal,        "select_internal",          "选择内部工具",     "Select Internal Tool",        "Shift+I",      "专用内部线/省道/刀口/钻孔/文字拾取与框选工具(Shift加选 / Ctrl减选)",         false, "选择", "select_internal",   "Shift+I"}
    };
    return kTools;
}

const ToolDescriptor* findToolDescriptor(ToolId id) {
    const auto& list = allToolDescriptors();
    const int idx = static_cast<int>(id);
    if (idx >= 0 && idx < static_cast<int>(list.size()) && list[static_cast<size_t>(idx)].id == id) {
        return &list[static_cast<size_t>(idx)];
    }
    for (const auto& t : list) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

const ToolDescriptor& toolInfo(ToolId id) {
    if (const auto* d = findToolDescriptor(id)) {
        return *d;
    }
    return allToolDescriptors().front();
}

const ToolDescriptor* findToolByKey(const std::string& key) {
    for (const auto& t : allToolDescriptors()) {
        if (key == t.key) return &t;
    }
    return nullptr;
}

} // namespace pds::tools
