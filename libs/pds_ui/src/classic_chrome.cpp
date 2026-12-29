#include "pds_ui/classic_chrome.hpp"
#include "pds_ui/pds_icons.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QAction>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QToolBar>
#include <QToolButton>
#include <QWidget>

namespace pds::ui {

using pds::guide::RichTooltipManager;
using pds::tools::ToolId;

namespace {

QString formatMenuText(const QString& text, const QString& shortcutHint) {
    if (shortcutHint.isEmpty()) return text;
    return QStringLiteral("%1\t%2").arg(text, shortcutHint);
}

} // namespace

// ============================================================================
// ClassicMenuBarBuilder
// ============================================================================
ClassicMenuBarBuilder::ClassicMenuBarBuilder(QMainWindow* mainWindow, QObject* parent)
    : QObject(parent ? parent : mainWindow), win_(mainWindow) {
    menuBar_ = new QMenuBar(win_);
    menuBar_->setObjectName("ClassicMenuBar");
#ifdef Q_OS_MACOS
    // Keep menu bar inside main window on macOS so dual-UI hot switch and automated
    // widget-tree audits / screenshots work identically across platforms.
    menuBar_->setNativeMenuBar(false);
#endif

    // ------------------------------------------------------------------------
    // 1. 文件(&F)
    // ------------------------------------------------------------------------
    auto* mFile = menuBar_->addMenu(QStringLiteral("文件(&F)"));
    addCmdAction(mFile, QStringLiteral("新建款式(&N)"), "new_doc", "file_new", "Ctrl+N");
    addCmdAction(mFile, QStringLiteral("打开工程(&O)..."), "open_file", "file_open", "Ctrl+O");
    addCmdAction(mFile, QStringLiteral("保存(&S)"), "save", "file_save", "Ctrl+S");
    addCmdAction(mFile, QStringLiteral("另存为(&A)..."), "save_as", "file_save_as", "Ctrl+Shift+S");
    mFile->addSeparator();

    auto* mSamples = mFile->addMenu(PdsIconRegistry::icon("sample", dark_, 16), QStringLiteral("内置示例样板(&M)"));
    addCmdAction(mSamples, QStringLiteral("女装标准原型样板"), "sample", "load_sample_0");
    addCmdAction(mSamples, QStringLiteral("男装经典衬衫样板"), "sample", "load_sample_1");
    addCmdAction(mSamples, QStringLiteral("A 字半身裙样板"), "sample", "load_sample_2");

    auto* mExchange = mFile->addMenu(PdsIconRegistry::icon("import_dxf", dark_, 16), QStringLiteral("数据转换与导出(&E)"));
    addCmdAction(mExchange, QStringLiteral("导入 DXF/AAMA 纸样(&I)..."), "import_dxf", "file_import_dxf");
    mExchange->addSeparator();
    addCmdAction(mExchange, QStringLiteral("导出 DXF/AAMA 纸样..."), "export_dxf", "export_dxf");
    addCmdAction(mExchange, QStringLiteral("导出 PLT/HPGL 绘图仪文件..."), "export_plt", "export_plt");
    addCmdAction(mExchange, QStringLiteral("导出纯矢量 SVG 纸样..."), "export_svg", "export_svg");
    addCmdAction(mExchange, QStringLiteral("导出 1:1 矢量 PDF 纸样..."), "export_pdf", "export_pdf");
    addCmdAction(mExchange, QStringLiteral("导出 A4 工艺单 PDF 报告..."), "export_pdf", "export_techpack_pdf");
    addCmdAction(mExchange, QStringLiteral("导出 BOM / POM 工艺单 CSV..."), "export_csv", "export_csv");
    mExchange->addSeparator();
    addCmdAction(mExchange, QStringLiteral("DXF 24 层图层映射表(&T)..."), "layer_table", "layer_table_settings");

    addCmdAction(mFile, QStringLiteral("批处理脚本 (.btf) 执行器(&B)..."), "batch_run", "open_batch_runner");
    mFile->addSeparator();
    addCmdAction(mFile, QStringLiteral("退出 PatternStudio(&X)"), "delete", "file_quit", "Alt+F4");

    // ------------------------------------------------------------------------
    // 2. 编辑(&E)
    // ------------------------------------------------------------------------
    auto* mEdit = menuBar_->addMenu(QStringLiteral("编辑(&E)"));
    addCmdAction(mEdit, QStringLiteral("撤销(&U)"), "undo", "edit_undo", "Ctrl+Z");
    addCmdAction(mEdit, QStringLiteral("重做(&R)"), "redo", "edit_redo", "Ctrl+Y");
    mEdit->addSeparator();
    addCmdAction(mEdit, QStringLiteral("复制裁片(&C)"), "copy", "edit_copy", "Ctrl+C");
    addCmdAction(mEdit, QStringLiteral("粘贴裁片(&V)"), "paste", "edit_paste", "Ctrl+V");
    addCmdAction(mEdit, QStringLiteral("删除所选对象(&D)"), "delete", "delete_selection", "Del");
    mEdit->addSeparator();
    addCmdAction(mEdit, QStringLiteral("全选工作区裁片(&A)"), "select", "edit_select_all", "Ctrl+A");
    addCmdAction(mEdit, QStringLiteral("反选裁片(&I)"), "select", "edit_invert_selection");
    mEdit->addSeparator();
    addCmdAction(mEdit, QStringLiteral("版本历史与原版对比(&H)"), "diff", "toggle_diff", "", true);
    addCmdAction(mEdit, QStringLiteral("全局首选项与快捷键(&P)..."), "preferences", "open_preferences", "\\");

    // ------------------------------------------------------------------------
    // 3. 纸样(&P)
    // ------------------------------------------------------------------------
    auto* mPiece = menuBar_->addMenu(QStringLiteral("纸样(&P)"));
    addCmdAction(mPiece, QStringLiteral("裁片属性(&I)..."), "layers", "piece_props", "Ctrl+I");
    addCmdAction(mPiece, QStringLiteral("总体裁片总表 BOM(&G)..."), "piece_table", "panel_piece_table", "6");
    addCmdAction(mPiece, QStringLiteral("锁定 / 解锁纸样(&L)"), "lock_piece", "toggle_lock_piece", "F3");
    mPiece->addSeparator();

    auto* mNewProto = mPiece->addMenu(PdsIconRegistry::icon("rect_piece", dark_, 16), QStringLiteral("新建参数化原型(&N)"));
    addCmdAction(mNewProto, QStringLiteral("新建矩形裁片..."), "rect_piece", "new_rect_piece");
    addCmdAction(mNewProto, QStringLiteral("新建圆形裁片..."), "circle_piece", "new_circle_piece");
    addCmdAction(mNewProto, QStringLiteral("新建多边形裁片..."), "polygon_piece", "new_polygon_piece");
    addCmdAction(mNewProto, QStringLiteral("新建扇形裁片..."), "sector_piece", "new_sector_piece");
    addCmdAction(mNewProto, QStringLiteral("新建弧形腰带裁片..."), "arc_piece", "new_arc_piece");
    addCmdAction(mNewProto, QStringLiteral("新建螺旋形裁片..."), "spiral_piece", "new_spiral_piece");
    addCmdAction(mNewProto, QStringLiteral("生成插角片 (Gusset)..."), "gusset", "gusset_tool");

    auto* mUpdateLib = mPiece->addMenu(PdsIconRegistry::icon("library_sync", dark_, 16), QStringLiteral("更新纸样（双缓冲库）(&U)"));
    addCmdAction(mUpdateLib, QStringLiteral("以工作区替换纸样库"), "library_replace", "lib_replace");
    addCmdAction(mUpdateLib, QStringLiteral("刷新纸样库（保留工作区）"), "library_refresh", "lib_refresh");
    addCmdAction(mUpdateLib, QStringLiteral("从纸样库还原工作区"), "library_revert", "lib_revert");
    addCmdAction(mUpdateLib, QStringLiteral("另存为新纸样"), "library_save_new", "lib_save_new");
    addCmdAction(mUpdateLib, QStringLiteral("与纸样库分离 (独立副本)"), "library_separate", "lib_separate", "F9");
    addCmdAction(mUpdateLib, QStringLiteral("从工作区移出至纸样库"), "library_swap", "lib_remove_workspace");
    mUpdateLib->addSeparator();
    addCmdAction(mUpdateLib, QStringLiteral("全部纸样调入工作区"), "library_sync", "lib_move_all_in");

    auto* mWalk = mPiece->addMenu(PdsIconRegistry::icon("walk", dark_, 16), QStringLiteral("步行拼合检查(&W)"));
    addToolAction(mWalk, QStringLiteral("单段步行拼合模式"), "walk", ToolId::WalkPiece, "W");
    addToolAction(mWalk, QStringLiteral("多段连续步行拼合"), "walk_segments", ToolId::WalkSegments, "Alt+Shift+W");
    addCmdAction(mWalk, QStringLiteral("步行选项与状态..."), "walk_dir", "walk_options_ctrl_w", "Ctrl+W");
    mWalk->addSeparator();
    addCmdAction(mWalk, QStringLiteral("切换步行方向"), "walk_dir", "walk_direction", "F11");
    addCmdAction(mWalk, QStringLiteral("双边打对位剪口"), "notch", "walk_notch_f12", "F12");
    addCmdAction(mWalk, QStringLiteral("仅固定片打剪口"), "notch", "walk_notch_stat", "Ctrl+F12");
    addCmdAction(mWalk, QStringLiteral("仅移动片打剪口"), "notch", "walk_notch_walk", "Shift+F12");

    auto* mModify = mPiece->addMenu(PdsIconRegistry::icon("rotate", dark_, 16), QStringLiteral("修改与清理(&M)"));
    addToolAction(mModify, QStringLiteral("旋转裁片"), "rotate", ToolId::RotatePiece, "R");
    addCmdAction(mModify, QStringLiteral("逆时针微旋 15°"), "undo", "rotate_ccw_step");
    addCmdAction(mModify, QStringLiteral("顺时针微旋 15°"), "redo", "rotate_cw_step");
    addCmdAction(mModify, QStringLiteral("水平翻转"), "flip_h", "flip_h");
    addCmdAction(mModify, QStringLiteral("垂直翻转"), "flip_v", "flip_v");
    mModify->addSeparator();
    addCmdAction(mModify, QStringLiteral("缩水率 / 比例缩放..."), "scale_piece", "scale_piece_dlg");
    addCmdAction(mModify, QStringLiteral("复原裁片原始位置"), "restore_pos", "restore_piece_pos", "Ctrl+Alt+R");
    mModify->addSeparator();
    addCmdAction(mModify, QStringLiteral("清除多余轮廓点"), "cleanup", "cleanup_points", "Ctrl+Q");
    addCmdAction(mModify, QStringLiteral("加入光滑曲线支持点"), "add_point", "add_spline_points", "Shift+Q");
    addCmdAction(mModify, QStringLiteral("优化内部裁剪次序"), "cut_order", "optimize_cut_order");
    addCmdAction(mModify, QStringLiteral("裁片重名与空名校验"), "verify_names", "verify_piece_names");

    auto* mGrain = mPiece->addMenu(PdsIconRegistry::icon("grainline", dark_, 16), QStringLiteral("布纹基线(&B)"));
    addToolAction(mGrain, QStringLiteral("绘制 / 重设布纹线"), "grainline", ToolId::Grainline, "/");
    addCmdAction(mGrain, QStringLiteral("按布纹线摆正裁片"), "align_grain", "align_grain");
    addCmdAction(mGrain, QStringLiteral("布纹线自动归中"), "reset_grain", "reset_grain");
    addCmdAction(mGrain, QStringLiteral("设为垂直布纹基线"), "vertical_grain", "vertical_grainline");

    auto* mHalf = mPiece->addMenu(PdsIconRegistry::icon("half_fold", dark_, 16), QStringLiteral("对称半片(&H)"));
    addToolAction(mHalf, QStringLiteral("设定对称半片"), "half_fold", ToolId::HalfFold, "H");
    addToolAction(mHalf, QStringLiteral("展开对称全片"), "unfold", ToolId::HalfUnfold, "Shift+H");
    addCmdAction(mHalf, QStringLiteral("关闭对称半片"), "half_fold", "half_close", "Ctrl+H");
    addToolAction(mHalf, QStringLiteral("镜像同步内部线"), "flip_h", ToolId::MirrorInternals);

    auto* mWs = mPiece->addMenu(PdsIconRegistry::icon("arrange", dark_, 16), QStringLiteral("工作区排布与空间(&K)"));
    addCmdAction(mWs, QStringLiteral("自动按排工作区"), "arrange", "arrange_workspace", "Ctrl+K");
    addCmdAction(mWs, QStringLiteral("分散工作区裁片"), "spread_pieces", "spread_pieces");
    addCmdAction(mWs, QStringLiteral("聚拢工作区裁片"), "gather_pieces", "gather_pieces");
    mWs->addSeparator();
    addCmdAction(mWs, QStringLiteral("保存当前固定位置书签"), "save_placement", "save_placement");
    addCmdAction(mWs, QStringLiteral("恢复固定位置书签"), "restore_pos", "restore_placement");
    mWs->addSeparator();
    addCmdAction(mWs, QStringLiteral("可见 / 隐藏空间管理器..."), "layers", "open_space_manager");

    // ------------------------------------------------------------------------
    // 4. 设计(&N)
    // ------------------------------------------------------------------------
    auto* mDesign = menuBar_->addMenu(QStringLiteral("设计(&N)"));

    auto* mSelectSub = mDesign->addMenu(PdsIconRegistry::icon("select", dark_, 16), QStringLiteral("选择工具(&S)"));
    addToolAction(mSelectSub, QStringLiteral("常规选择工具"), "select", ToolId::Select, "Z");
    addToolAction(mSelectSub, QStringLiteral("选择线段工具"), "select_seg", ToolId::SelectSegment);
    addToolAction(mSelectSub, QStringLiteral("选择内部元素"), "select_internal", ToolId::SelectInternal, "Shift+I");

    auto* mPts = mDesign->addMenu(PdsIconRegistry::icon("add_point", dark_, 16), QStringLiteral("轮廓点与曲线(&P)"));
    addToolAction(mPts, QStringLiteral("线上加点"), "add_point", ToolId::AddPoint, "O");
    addToolAction(mPts, QStringLiteral("弧线 / 尖角切换"), "toggle_curve", ToolId::ToggleCurve, "Shift+O");
    addToolAction(mPts, QStringLiteral("三点绘弧形"), "arc", ToolId::ArcTool, "A");
    addToolAction(mPts, QStringLiteral("转角圆角化"), "round_corner", ToolId::RoundCorner, "Ctrl+R");
    addToolAction(mPts, QStringLiteral("切角倒角 (Chamfer)"), "chamfer", ToolId::ChamferCorner);
    addToolAction(mPts, QStringLiteral("精确修改线段长度"), "segment_length", ToolId::SegmentLength);
    addToolAction(mPts, QStringLiteral("水平 / 垂直对齐点"), "align_points", ToolId::AlignPoints, "G");
    addToolAction(mPts, QStringLiteral("沿参考线对齐点"), "align_line", ToolId::AlignByLine, "Shift+G");

    auto* mMove = mDesign->addMenu(PdsIconRegistry::icon("move_point", dark_, 16), QStringLiteral("点与线段变形移动(&M)"));
    addToolAction(mMove, QStringLiteral("移动单点"), "move_point", ToolId::MovePoint, "M");
    addToolAction(mMove, QStringLiteral("框选移动多点"), "multi_move", ToolId::MultiMove, "Q");
    addToolAction(mMove, QStringLiteral("比例变形移动"), "move_prop", ToolId::MoveProportional, "Ctrl+M");
    addToolAction(mMove, QStringLiteral("平行移动线段"), "move_parallel", ToolId::MoveParallel, "Ctrl+Shift+M");
    addToolAction(mMove, QStringLiteral("沿轮廓线滑动点"), "slide_point", ToolId::SlidePoint, "Shift+M");
    addToolAction(mMove, QStringLiteral("子段平移 / 旋转"), "subsegment", ToolId::SubsegmentMove);

    auto* mInt = mDesign->addMenu(PdsIconRegistry::icon("internal_line", dark_, 16), QStringLiteral("内部图形与线条(&I)"));
    addToolAction(mInt, QStringLiteral("绘制内部草图线"), "internal_line", ToolId::InternalLine, "D");
    addToolAction(mInt, QStringLiteral("创建平行内部线"), "parallel_internal", ToolId::ParallelInternal, "P");
    addToolAction(mInt, QStringLiteral("延伸内部线至边界"), "extend_internal", ToolId::ExtendInternal, "E");
    addToolAction(mInt, QStringLiteral("修剪超出边界内部线"), "trim_internal", ToolId::TrimInternal, "Shift+E");
    addToolAction(mInt, QStringLiteral("绘制内部圆 / 挖孔"), "internal_circle", ToolId::InternalCircle, "Ctrl+Alt+C");

    auto* mConstraint = mDesign->addMenu(PdsIconRegistry::icon("equal_segments", dark_, 16), QStringLiteral("参数化跨片约束(&C)"));
    addToolAction(mConstraint, QStringLiteral("建立相等线段约束"), "equal_segments", ToolId::EqualSegments, "Alt+E");
    addToolAction(mConstraint, QStringLiteral("建立跨片点连接约束"), "point_connection", ToolId::PointConnection, "Alt+C");
    mConstraint->addSeparator();
    addCmdAction(mConstraint, QStringLiteral("立即全局求解全部约束"), "constraint_panel", "solve_constraints");
    addCmdAction(mConstraint, QStringLiteral("打开约束管理面板"), "constraint_panel", "panel_constraints");

    auto* mBuild = mDesign->addMenu(PdsIconRegistry::icon("cut", dark_, 16), QStringLiteral("建片、剪开与对折(&B)"));
    addToolAction(mBuild, QStringLiteral("描绘封闭边界建片"), "trace_piece", ToolId::TracePiece, "Ctrl+B");
    addToolAction(mBuild, QStringLiteral("多边形构片工具"), "build_piece", ToolId::BuildPiece, "B");
    addToolAction(mBuild, QStringLiteral("两点连线剪开裁片"), "cut", ToolId::CutPiece, "C");
    addToolAction(mBuild, QStringLiteral("沿内部线剪开裁片"), "cut_internal", ToolId::CutByInternal, "Ctrl+Shift+C");
    addToolAction(mBuild, QStringLiteral("拼合 / 合并裁片"), "join", ToolId::JoinPieces, "J");
    addToolAction(mBuild, QStringLiteral("沿折线对折纸样"), "fold_piece", ToolId::FoldPiece, "Alt+F");

    // ------------------------------------------------------------------------
    // 5. 工具(&T)
    // ------------------------------------------------------------------------
    auto* mTools = menuBar_->addMenu(QStringLiteral("工具(&T)"));

    auto* mSeam = mTools->addMenu(PdsIconRegistry::icon("seam", dark_, 16), QStringLiteral("缝份与 13 种工业缝角(&S)"));
    addToolAction(mSeam, QStringLiteral("交互加改线段缝份"), "seam", ToolId::SeamAllowance, "S");
    addCmdAction(mSeam, QStringLiteral("设定基本缝份..."), "seam", "basic_seam_dlg");
    addCmdAction(mSeam, QStringLiteral("13 种工业缝角处理..."), "seam_corner", "seam_corner_dlg", "Alt+S");
    addToolAction(mSeam, QStringLiteral("匹配 / 复制缝份"), "match_seam", ToolId::MatchSeam);
    mSeam->addSeparator();
    addCmdAction(mSeam, QStringLiteral("切换净样 / 裁剪线主模式"), "toggle_sew_cut", "toggle_sew_cut_f5", "F5");
    addCmdAction(mSeam, QStringLiteral("内部图形内外缝份切换"), "internal_seam", "toggle_internal_seam_f5");
    addCmdAction(mSeam, QStringLiteral("交换净样与毛样轮廓"), "swap_sew_cut", "swap_sew_cut", "Shift+F5");
    addCmdAction(mSeam, QStringLiteral("全部裁片转为裁剪线"), "seam", "convert_all_cut_f5", "Ctrl+F5");
    mSeam->addSeparator();
    addToolAction(mSeam, QStringLiteral("内部闭合图形转缝份"), "internal_seam", ToolId::ConvertInternalToSeam);
    addCmdAction(mSeam, QStringLiteral("缝份转为内部参考线"), "internal_line", "seam_to_internal");
    addCmdAction(mSeam, QStringLiteral("重新计算全部缝份"), "seam", "recalc_all_seams", "F6");
    addToolAction(mSeam, QStringLiteral("移除裁片缝份"), "remove_seam", ToolId::RemoveSeam, "Shift+S");

    auto* mDart = mTools->addMenu(PdsIconRegistry::icon("dart", dark_, 16), QStringLiteral("省道与省帽 (死褶)(&D)"));
    addToolAction(mDart, QStringLiteral("交互式添加省道"), "dart", ToolId::DartTool, "Ctrl+Alt+D");
    addCmdAction(mDart, QStringLiteral("参数化省道 / 省帽设置..."), "dart", "dart_param_dlg");
    addToolAction(mDart, QStringLiteral("枢轴建省 / 刚体转省"), "dart_pivot", ToolId::DartPivot, "Shift+D");
    addToolAction(mDart, QStringLiteral("批量生成多个省道"), "dart_multi", ToolId::DartMulti);
    addToolAction(mDart, QStringLiteral("扇形展省 (FAN)"), "dart_fan", ToolId::DartFan);
    addToolAction(mDart, QStringLiteral("闭合 / 重开省道"), "dart", ToolId::CloseDart);

    auto* mPleat = mTools->addMenu(PdsIconRegistry::icon("pleat", dark_, 16), QStringLiteral("褶皱 (生褶) 与加容位(&L)"));
    addToolAction(mPleat, QStringLiteral("交互创建褶皱 (刀/工字/反/变量)"), "pleat", ToolId::CreatePleat, "L");
    addCmdAction(mPleat, QStringLiteral("参数化褶皱与褶帽..."), "pleat_box", "pleat_param_dlg");
    addToolAction(mPleat, QStringLiteral("添加生褶折痕线"), "pleat", ToolId::PleatLine, "Shift+L");
    addToolAction(mPleat, QStringLiteral("批量生成多褶皱"), "pleat_knife", ToolId::PleatMulti);
    addToolAction(mPleat, QStringLiteral("切换褶皱展开 / 闭合态"), "pleat_toggle", ToolId::PleatToggle, "Alt+L");
    mPleat->addSeparator();
    addToolAction(mPleat, QStringLiteral("交互切展加容位"), "fullness", ToolId::AddFullness);
    addCmdAction(mPleat, QStringLiteral("双端精确加容位设置..."), "fullness", "fullness_param_dlg");

    auto* mTech = mTools->addMenu(PdsIconRegistry::icon("notch", dark_, 16), QStringLiteral("刀口、钻孔与文字(&K)"));
    addToolAction(mTech, QStringLiteral("轮廓线上加刀口"), "notch", ToolId::AddNotch, "N");
    addToolAction(mTech, QStringLiteral("控制点上加刀口"), "notch_point", ToolId::AddNotchOnPoint, "Shift+N");
    addToolAction(mTech, QStringLiteral("沿线段均布刀口"), "notch_along", ToolId::NotchAlongSeg, "Ctrl+Shift+N");
    addCmdAction(mTech, QStringLiteral("默认剪口规格设置..."), "notch", "notch_settings");
    mTech->addSeparator();
    addToolAction(mTech, QStringLiteral("添加钻孔 / 钮位"), "drill", ToolId::DrillHole, "Ctrl+Alt+B");
    addToolAction(mTech, QStringLiteral("沿线段均布钮位"), "button_along", ToolId::ButtonAlongSeg);
    addToolAction(mTech, QStringLiteral("添加裁片内部文字"), "text", ToolId::TextTool, "T");

    auto* mMeasure = mTools->addMenu(PdsIconRegistry::icon("measure", dark_, 16), QStringLiteral("测量、比对与 POM(&M)"));
    addToolAction(mMeasure, QStringLiteral("两点距离 / 弧长测量"), "measure", ToolId::MeasureDistance, "Ctrl+D");
    addCmdAction(mMeasure, QStringLiteral("打开长度比对面板"), "compare", "panel_compare", "5");
    addCmdAction(mMeasure, QStringLiteral("打开单码 POM 测量尺寸表"), "pom_table", "panel_pom");
    mMeasure->addSeparator();
    addToolAction(mMeasure, QStringLiteral("保存当前轮廓为痕迹线"), "track_line", ToolId::TrackLineTool, "Alt+T");
    addCmdAction(mMeasure, QStringLiteral("清除选中裁片痕迹线"), "track_line", "clear_track_lines");
    addCmdAction(mMeasure, QStringLiteral("画布实时显示段长"), "lengths", "toggle_lengths", "F8", true);

    mTools->addSeparator();
    addCmdAction(mTools, QStringLiteral("多面料自动排料与排版(&A)..."), "nesting", "open_nesting");
    addCmdAction(mTools, QStringLiteral("全局首选项与快捷键设置(&P)..."), "preferences", "open_preferences", "\\");

    // ------------------------------------------------------------------------
    // 6. 视图(&V)
    // ------------------------------------------------------------------------
    auto* mView = menuBar_->addMenu(QStringLiteral("视图(&V)"));

    addCmdAction(mView, QStringLiteral("裁片预览缩略栏 (Piece Bar)"), "piece_bar", "panel_piece_bar", "1", true);
    addCmdAction(mView, QStringLiteral("左侧经典手风琴工具盒"), "toolbar_layout", "panel_toolbox", "3", true);
    addCmdAction(mView, QStringLiteral("比较线段长度面板"), "compare", "panel_compare", "5", true);
    addCmdAction(mView, QStringLiteral("全款裁片总表 (BOM)"), "piece_table", "panel_piece_table", "6", true);
    addCmdAction(mView, QStringLiteral("视图及选择特性矩阵"), "view_filter_f10", "panel_view_f10", "F10", true);
    addCmdAction(mView, QStringLiteral("单码 POM 测量尺寸表"), "pom_table", "panel_pom", "", true);
    addCmdAction(mView, QStringLiteral("参数化约束管理面板"), "constraint_panel", "panel_constraints", "", true);
    addCmdAction(mView, QStringLiteral("属性与版本历史面板"), "layers", "panel_inspector", "", true);
    mView->addSeparator();

    toolbarsMenu_ = mView->addMenu(PdsIconRegistry::icon("toolbar_layout", dark_, 16), QStringLiteral("经典工具栏 (9 组)(&T)"));
    mView->addSeparator();

    addCmdAction(mView, QStringLiteral("显示缝份轮廓"), "show_seam", "toggle_seam", "Ctrl+F6", true);
    addCmdAction(mView, QStringLiteral("显示段长标注"), "lengths", "toggle_lengths", "F8", true);
    addCmdAction(mView, QStringLiteral("原版对比虚影"), "diff", "toggle_diff", "", true);
    addCmdAction(mView, QStringLiteral("鼠标旁实时操作提示"), "cursor_hint", "cursor_hint_toggle", "", true);
    addCmdAction(mView, QStringLiteral("切换可见 / 隐藏空间"), "layers", "toggle_hidden_space", "", true);
    mView->addSeparator();

    addCmdAction(mView, QStringLiteral("线型与线宽设置..."), "line_style", "line_style_settings");
    addCmdAction(mView, QStringLiteral("面料配色管理..."), "palette", "fabric_color_mgr");
    mView->addSeparator();

    addCmdAction(mView, QStringLiteral("全图居中适配(&F)"), "fit_all", "view_fit", "Home");
    addCmdAction(mView, QStringLiteral("放大视图"), "fit_all", "view_zoom_in", "Ctrl++");
    addCmdAction(mView, QStringLiteral("缩小视图"), "fit_all", "view_zoom_out", "Ctrl+-");
    mView->addSeparator();

    addCmdAction(mView, QStringLiteral("切换至现代一体化 Ribbon UI"), "ui_modern", "switch_ui_modern");
    addCmdAction(mView, QStringLiteral("护眼深色主题"), "theme_dark", "theme_dark", "", true);
    addCmdAction(mView, QStringLiteral("清透浅色主题"), "theme_light", "theme_light", "", true);

    // ------------------------------------------------------------------------
    // 7. 说明(&H)
    // ------------------------------------------------------------------------
    auto* mHelp = menuBar_->addMenu(QStringLiteral("说明(&H)"));
    addCmdAction(mHelp, QStringLiteral("新手与工艺使用指南(&G)"), "help", "open_guide", "F1");
    addCmdAction(mHelp, QStringLiteral("5 步互动上手导览(&T)"), "tour", "open_tour");
    addCmdAction(mHelp, QStringLiteral("快捷键速查对照表(&K)"), "keyboard", "open_shortcuts");
    mHelp->addSeparator();
    addCmdAction(mHelp, QStringLiteral("关于 PatternStudio 2D CAD(&A)..."), "brand", "open_about");

    // Corner quick-access capsule on right end of Classic MenuBar: Theme toggle + Switch Modern UI
    auto* cornerWrap = new QWidget(menuBar_);
    cornerWrap->setObjectName("ClassicMenuCorner");
    auto* cl = new QHBoxLayout(cornerWrap);
    cl->setContentsMargins(4, 2, 6, 2);
    cl->setSpacing(6);

    cornerThemeBtn_ = new QToolButton(cornerWrap);
    cornerThemeBtn_->setObjectName("ClassicCornerThemeBtn");
    cornerThemeBtn_->setProperty("classicCornerBtn", true);
    cornerThemeBtn_->setIcon(PdsIconRegistry::icon("theme_dark", dark_, 16));
    cornerThemeBtn_->setIconSize(QSize(16, 16));
    cornerThemeBtn_->setFixedHeight(24);
    cornerThemeBtn_->setCursor(Qt::PointingHandCursor);
    RichTooltipManager::instance().attach(cornerThemeBtn_, "theme_dark");
    connect(cornerThemeBtn_, &QToolButton::clicked, this, [this]() {
        emit actionTriggered(dark_ ? QStringLiteral("theme_light") : QStringLiteral("theme_dark"));
    });
    cl->addWidget(cornerThemeBtn_);

    cornerSwitchBtn_ = new QToolButton(cornerWrap);
    cornerSwitchBtn_->setObjectName("ClassicCornerSwitchUiBtn");
    cornerSwitchBtn_->setProperty("uiSwitchBtn", true);
    cornerSwitchBtn_->setText(QStringLiteral("切换现代 UI"));
    cornerSwitchBtn_->setIcon(PdsIconRegistry::icon("ui_modern", dark_, 15));
    cornerSwitchBtn_->setIconSize(QSize(15, 15));
    cornerSwitchBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    cornerSwitchBtn_->setFixedHeight(24);
    cornerSwitchBtn_->setCursor(Qt::PointingHandCursor);
    RichTooltipManager::instance().attach(cornerSwitchBtn_, "switch_ui_modern");
    connect(cornerSwitchBtn_, &QToolButton::clicked, this, [this]() {
        emit actionTriggered(QStringLiteral("switch_ui_modern"));
    });
    cl->addWidget(cornerSwitchBtn_);

    menuBar_->setCornerWidget(cornerWrap, Qt::TopRightCorner);
}

QAction* ClassicMenuBarBuilder::addToolAction(QMenu* menu, const QString& text, const QString& iconId,
                                              ToolId id, const QString& shortcutHint) {
    auto* act = menu->addAction(PdsIconRegistry::icon(iconId, dark_, 16), formatMenuText(text, shortcutHint));
    connect(act, &QAction::triggered, this, [this, id]() { emit toolSelected(id); });
    toolActionMap_[static_cast<int>(id)] = act;
    iconActions_.push_back({act, iconId});
    return act;
}

QAction* ClassicMenuBarBuilder::addCmdAction(QMenu* menu, const QString& text, const QString& iconId,
                                             const QString& actionId, const QString& shortcutHint,
                                             bool checkable) {
    auto* act = menu->addAction(PdsIconRegistry::icon(iconId, dark_, 16), formatMenuText(text, shortcutHint));
    act->setCheckable(checkable);
    connect(act, &QAction::triggered, this, [this, actionId]() { emit actionTriggered(actionId); });
    actionMap_[actionId] = act;
    iconActions_.push_back({act, iconId});
    return act;
}

void ClassicMenuBarBuilder::setDarkTheme(bool dark) {
    dark_ = dark;
    for (const auto& ref : iconActions_) {
        if (ref.action) {
            ref.action->setIcon(PdsIconRegistry::icon(ref.iconId, dark_, 16));
        }
    }
    if (cornerThemeBtn_) {
        cornerThemeBtn_->setIcon(PdsIconRegistry::icon(dark_ ? "theme_light" : "theme_dark", dark_, 16));
    }
    if (cornerSwitchBtn_) {
        cornerSwitchBtn_->setIcon(PdsIconRegistry::icon("ui_modern", dark_, 15));
    }
}

void ClassicMenuBarBuilder::updateContextStates(const ClassicMenuContextState& st) {
    auto setEn = [this](const QString& id, bool en) {
        if (auto* a = actionMap_.value(id, nullptr)) a->setEnabled(en);
    };
    auto setChk = [this](const QString& id, bool chk) {
        if (auto* a = actionMap_.value(id, nullptr)) {
            a->blockSignals(true);
            a->setChecked(chk);
            a->blockSignals(false);
        }
    };

    setEn("edit_undo", st.canUndo);
    setEn("edit_redo", st.canRedo);
    setEn("edit_copy", st.hasPieceSelection);
    setEn("edit_paste", st.hasClipboard);
    setEn("delete_selection", st.hasPieceSelection || st.hasPointSelection || st.hasInternalSelection);

    setEn("piece_props", st.hasPieceSelection);
    setEn("toggle_lock_piece", st.hasPieceSelection);
    setEn("lib_replace", st.hasPieceSelection);
    setEn("lib_refresh", st.hasPieceSelection);
    setEn("lib_revert", st.hasPieceSelection);
    setEn("lib_save_new", st.hasPieceSelection);
    setEn("lib_separate", st.hasPieceSelection);
    setEn("lib_remove_workspace", st.hasPieceSelection);
    setEn("flip_h", st.hasPieceSelection);
    setEn("flip_v", st.hasPieceSelection);
    setEn("rotate_ccw_step", st.hasPieceSelection);
    setEn("rotate_cw_step", st.hasPieceSelection);
    setEn("scale_piece_dlg", st.hasDocumentPieces);
    setEn("cleanup_points", st.hasDocumentPieces);
    setEn("add_spline_points", st.hasPieceSelection);
    setEn("optimize_cut_order", st.hasPieceSelection);
    setEn("clear_track_lines", st.hasPieceSelection);
    setEn("align_grain", st.hasPieceSelection);
    setEn("reset_grain", st.hasPieceSelection);
    setEn("vertical_grainline", st.hasPieceSelection);
    setEn("walk_direction", st.walkActive);
    setEn("walk_notch_f12", st.walkActive);
    setEn("walk_notch_stat", st.walkActive);
    setEn("walk_notch_walk", st.walkActive);

    setChk("toggle_seam", st.showSeamAllowance);
    setChk("toggle_lengths", st.showSegmentLengths);
    setChk("toggle_diff", st.showOriginalDiff);
    setChk("cursor_hint_toggle", st.showCursorHint);
    setChk("toggle_hidden_space", st.viewingHiddenSpace);
    setChk("theme_dark", st.darkTheme);
    setChk("theme_light", !st.darkTheme);

    setChk("panel_piece_bar", st.pieceBarVisible);
    setChk("panel_toolbox", st.toolboxVisible);
    setChk("panel_compare", st.compareVisible);
    setChk("panel_piece_table", st.pieceTableVisible);
    setChk("panel_view_f10", st.viewF10Visible);
    setChk("panel_pom", st.pomVisible);
    setChk("panel_constraints", st.constraintsVisible);
    setChk("panel_inspector", st.inspectorVisible);
}

QAction* ClassicMenuBarBuilder::findAction(const QString& actionId) const {
    return actionMap_.value(actionId, nullptr);
}

int ClassicMenuBarBuilder::topLevelMenuCount() const {
    return menuBar_ ? menuBar_->actions().size() : 0;
}

// ============================================================================
// ClassicToolbarManager — 9 independently toggleable classic toolbars
// ============================================================================
ClassicToolbarManager::ClassicToolbarManager(QMainWindow* mainWindow, QObject* parent)
    : QObject(parent ? parent : mainWindow), win_(mainWindow) {

    // 1. 一般 (Row 1)
    {
        auto* b = createBar(0, QStringLiteral("一般"), "ClassicBar_General", "classic_tb_general",
                            Qt::TopToolBarArea, true, false);
        addActionBtn(b, "new_doc",     "file_new",         "file_new");
        addActionBtn(b, "open_file",   "file_open",        "file_open");
        addActionBtn(b, "save",        "file_save",        "file_save");
        b->addSeparator();
        addActionBtn(b, "import_dxf",  "file_import_dxf",  "file_import_dxf");
        addActionBtn(b, "export_dxf",  "export_dxf",       "export_dxf");
        addActionBtn(b, "export_pdf",  "export_pdf",       "export_pdf");
        addActionBtn(b, "export_svg",  "export_svg",       "export_svg");
        b->addSeparator();
        undoBtn_ = addActionBtn(b, "undo", "edit_undo", "edit_undo");
        redoBtn_ = addActionBtn(b, "redo", "edit_redo", "edit_redo");
        addActionBtn(b, "copy",        "edit_copy",        "edit_copy");
        addActionBtn(b, "paste",       "edit_paste",       "edit_paste");
        b->addSeparator();
        addActionBtn(b, "batch_run",   "open_batch_runner","open_batch_runner");
        addActionBtn(b, "preferences", "open_preferences", "open_preferences");
    }

    // 2. 图形 (Row 1)
    {
        auto* b = createBar(1, QStringLiteral("图形"), "ClassicBar_Geometry", "classic_tb_geometry",
                            Qt::TopToolBarArea, true, false);
        addToolBtn(b, "select",            "select",            ToolId::Select);
        addToolBtn(b, "select_seg",        "select_segment",    ToolId::SelectSegment);
        addToolBtn(b, "select_internal",   "select_internal",   ToolId::SelectInternal);
        b->addSeparator();
        addToolBtn(b, "internal_line",     "internal_line",     ToolId::InternalLine);
        addToolBtn(b, "parallel_internal", "parallel_internal", ToolId::ParallelInternal);
        addToolBtn(b, "extend_internal",   "extend_internal",   ToolId::ExtendInternal);
        addToolBtn(b, "trim_internal",     "trim_internal",     ToolId::TrimInternal);
        addToolBtn(b, "internal_circle",   "internal_circle",   ToolId::InternalCircle);
        addToolBtn(b, "arc",               "arc_tool",          ToolId::ArcTool);
    }

    // 3. 纸样 (Row 1)
    {
        auto* b = createBar(2, QStringLiteral("纸样"), "ClassicBar_Piece", "classic_tb_piece",
                            Qt::TopToolBarArea, true, false);
        addActionBtn(b, "rect_piece",    "new_rect_piece",    "new_rect_piece");
        addActionBtn(b, "circle_piece",  "new_circle_piece",  "new_circle_piece");
        addActionBtn(b, "polygon_piece", "new_polygon_piece", "new_polygon_piece");
        b->addSeparator();
        addToolBtn(b, "trace_piece",     "trace_piece",       ToolId::TracePiece);
        addToolBtn(b, "cut",             "cut_piece",         ToolId::CutPiece);
        addToolBtn(b, "cut_internal",    "cut_by_internal",   ToolId::CutByInternal);
        addToolBtn(b, "join",            "join_pieces",       ToolId::JoinPieces);
        addToolBtn(b, "fold_piece",      "fold_piece",        ToolId::FoldPiece);
        b->addSeparator();
        addActionBtn(b, "flip_h",        "flip_h",            "flip_h");
        addActionBtn(b, "flip_v",        "flip_v",            "flip_v");
        addActionBtn(b, "arrange",       "arrange_workspace", "arrange_workspace");
        addActionBtn(b, "nesting",       "open_nesting",      "open_nesting");
    }

    // 4. 插入 (Row 2)
    {
        auto* b = createBar(3, QStringLiteral("插入"), "ClassicBar_Insert", "classic_tb_insert",
                            Qt::TopToolBarArea, true, true);
        addToolBtn(b, "add_point",    "add_point",          ToolId::AddPoint);
        addToolBtn(b, "toggle_curve", "toggle_curve",       ToolId::ToggleCurve);
        addToolBtn(b, "round_corner", "round_corner",       ToolId::RoundCorner);
        addToolBtn(b, "chamfer",      "chamfer_corner",     ToolId::ChamferCorner);
        b->addSeparator();
        addToolBtn(b, "notch",        "add_notch",          ToolId::AddNotch);
        addToolBtn(b, "notch_point",  "add_notch_on_point", ToolId::AddNotchOnPoint);
        addToolBtn(b, "notch_along",  "notch_along_seg",    ToolId::NotchAlongSeg);
        addToolBtn(b, "drill",        "drill_hole",         ToolId::DrillHole);
        addToolBtn(b, "button_along", "button_along_seg",   ToolId::ButtonAlongSeg);
        addToolBtn(b, "text",         "text_tool",          ToolId::TextTool);
    }

    // 5. 编辑 (Row 2)
    {
        auto* b = createBar(4, QStringLiteral("编辑"), "ClassicBar_Edit", "classic_tb_edit",
                            Qt::TopToolBarArea, true, false);
        addToolBtn(b, "move_point",    "move_point",        ToolId::MovePoint);
        addToolBtn(b, "multi_move",    "multi_move",        ToolId::MultiMove);
        addToolBtn(b, "move_prop",     "move_proportional", ToolId::MoveProportional);
        addToolBtn(b, "move_parallel", "move_parallel",     ToolId::MoveParallel);
        addToolBtn(b, "slide_point",   "slide_point",       ToolId::SlidePoint);
        addToolBtn(b, "subsegment",    "subsegment_move",   ToolId::SubsegmentMove);
        addToolBtn(b, "align_points",  "align_points",      ToolId::AlignPoints);
        addActionBtn(b, "scale_piece", "scale_piece",       "scale_piece_dlg");
        addToolBtn(b, "delete",        "delete_entity",     ToolId::DeleteEntity);
    }

    // 6. 省道与褶皱 (Row 2)
    {
        auto* b = createBar(5, QStringLiteral("省道与褶皱"), "ClassicBar_DartPleat", "classic_tb_dart_pleat",
                            Qt::TopToolBarArea, true, false);
        addToolBtn(b, "dart",         "dart_tool",       ToolId::DartTool);
        addToolBtn(b, "dart_pivot",   "dart_pivot",      ToolId::DartPivot);
        addToolBtn(b, "dart_multi",   "dart_multi",      ToolId::DartMulti);
        addToolBtn(b, "dart_fan",     "dart_fan",        ToolId::DartFan);
        addToolBtn(b, "dart",         "close_dart",      ToolId::CloseDart);
        b->addSeparator();
        addToolBtn(b, "pleat",        "create_pleat",    ToolId::CreatePleat);
        addToolBtn(b, "pleat_knife",  "pleat_multi",     ToolId::PleatMulti);
        addToolBtn(b, "pleat_toggle", "pleat_toggle",    ToolId::PleatToggle);
        addToolBtn(b, "fullness",     "add_fullness",    ToolId::AddFullness);
    }

    // 7. 基本轮廓 (Toggleable, hidden by default to keep top 2-row rhythm clean)
    {
        auto* b = createBar(6, QStringLiteral("基本轮廓"), "ClassicBar_Contour", "classic_tb_contour",
                            Qt::TopToolBarArea, false, false);
        addToolBtn(b, "half_fold",      "half_fold",          ToolId::HalfFold);
        addToolBtn(b, "unfold",         "half_unfold",        ToolId::HalfUnfold);
        addActionBtn(b, "half_fold",    "half_close",         "half_close");
        addToolBtn(b, "flip_h",         "mirror_internals",   ToolId::MirrorInternals);
        b->addSeparator();
        addToolBtn(b, "grainline",      "grainline",          ToolId::Grainline);
        addActionBtn(b, "align_grain",  "align_grain",        "align_grain");
        addActionBtn(b, "reset_grain",  "reset_grain",        "reset_grain");
        addActionBtn(b, "vertical_grain","vertical_grainline","vertical_grainline");
        addActionBtn(b, "lock_piece",   "toggle_lock_piece",  "toggle_lock_piece");
    }

    // 8. 视图 (Row 1 right side — includes prominent Switch Modern UI pill button)
    {
        auto* b = createBar(7, QStringLiteral("视图"), "ClassicBar_View", "classic_tb_view",
                            Qt::TopToolBarArea, true, false);
        addActionBtn(b, "fit_all",          "view_fit",          "view_fit");
        addActionBtn(b, "piece_bar",        "panel_piece_bar",   "panel_piece_bar",   true);
        addActionBtn(b, "toolbar_layout",   "panel_toolbox",     "panel_toolbox",     true);
        addActionBtn(b, "compare",          "panel_compare",     "panel_compare",     true);
        addActionBtn(b, "piece_table",      "panel_piece_table", "panel_piece_table", true);
        addActionBtn(b, "view_filter_f10",  "panel_view_f10",    "panel_view_f10",    true);
        addActionBtn(b, "pom_table",        "panel_pom",         "panel_pom",         true);
        addActionBtn(b, "constraint_panel", "panel_constraints", "panel_constraints", true);
        b->addSeparator();
        switchModernBtn_ = addActionBtn(b, "ui_modern", "switch_ui_modern", "switch_ui_modern",
                                        false, QStringLiteral("切换现代 UI"));
        switchModernBtn_->setProperty("uiSwitchBtn", true);
        switchModernBtn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    }

    // 9. 工艺与测量 (Row 2 right side)
    {
        auto* b = createBar(8, QStringLiteral("工艺与测量"), "ClassicBar_CraftMeasure", "classic_tb_craft_measure",
                            Qt::TopToolBarArea, true, false);
        addToolBtn(b, "seam",             "seam_allowance",    ToolId::SeamAllowance);
        addActionBtn(b, "seam_corner",    "seam_corner",       "seam_corner_dlg");
        addActionBtn(b, "toggle_sew_cut", "toggle_sew_cut_f5", "toggle_sew_cut_f5");
        addToolBtn(b, "match_seam",       "match_seam",        ToolId::MatchSeam);
        addToolBtn(b, "remove_seam",      "remove_seam",       ToolId::RemoveSeam);
        b->addSeparator();
        addToolBtn(b, "measure",          "measure_distance",  ToolId::MeasureDistance);
        addToolBtn(b, "segment_length",   "segment_length",    ToolId::SegmentLength);
        addToolBtn(b, "walk",             "walk_piece",        ToolId::WalkPiece);
        addToolBtn(b, "walk_segments",    "walk_segments",     ToolId::WalkSegments);
        addToolBtn(b, "track_line",       "track_line",        ToolId::TrackLineTool);
        b->addSeparator();
        addToolBtn(b, "equal_segments",   "equal_segments",    ToolId::EqualSegments);
        addToolBtn(b, "point_connection", "point_connection",  ToolId::PointConnection);
    }

    setActiveTool(ToolId::Select);
}

QToolBar* ClassicToolbarManager::toolbar(int index) const {
    if (index < 0 || index >= static_cast<int>(toolbars_.size())) return nullptr;
    return toolbars_[static_cast<size_t>(index)];
}

QToolBar* ClassicToolbarManager::createBar(int index, const QString& title, const QString& objName,
                                           const QString& helpId, Qt::ToolBarArea defaultArea,
                                           bool initiallyVisible, bool breakBefore) {
    Q_UNUSED(index);
    if (breakBefore) {
        win_->addToolBarBreak(defaultArea);
    }
    auto* bar = new QToolBar(title, win_);
    bar->setObjectName(objName);
    bar->setProperty("classicBar", true);
    bar->setAllowedAreas(Qt::AllToolBarAreas);
    bar->setMovable(true);
    bar->setFloatable(true);
    bar->setIconSize(QSize(18, 18));
    bar->setToolTip(title);
    bar->setProperty("pdsHelpId", helpId);
    bar->setVisible(initiallyVisible);
    win_->addToolBar(defaultArea, bar);

    toolbars_.push_back(bar);
    defaultAreas_.push_back(defaultArea);
    defaultVisible_.push_back(initiallyVisible);
    userVisible_.push_back(initiallyVisible);
    breakBefore_.push_back(breakBefore);
    titles_.push_back(title);
    return bar;
}

QToolButton* ClassicToolbarManager::addToolBtn(QToolBar* bar, const QString& iconId,
                                               const QString& helpId, ToolId id) {
    auto* b = new QToolButton(bar);
    b->setIcon(PdsIconRegistry::icon(iconId, dark_, 18));
    b->setIconSize(QSize(18, 18));
    b->setCheckable(true);
    b->setAutoRaise(true);
    b->setProperty("classicBtn", true);
    b->setCursor(Qt::PointingHandCursor);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    connect(b, &QToolButton::clicked, this, [this, id]() { emit toolSelected(id); });
    bar->addWidget(b);
    buttons_.push_back({b, iconId, static_cast<int>(id), QString()});
    toolBtnMap_[static_cast<int>(id)].push_back(b);
    return b;
}

QToolButton* ClassicToolbarManager::addActionBtn(QToolBar* bar, const QString& iconId,
                                                 const QString& helpId, const QString& actionId,
                                                 bool checkable, const QString& textLabel) {
    auto* b = new QToolButton(bar);
    b->setIcon(PdsIconRegistry::icon(iconId, dark_, 18));
    b->setIconSize(QSize(18, 18));
    b->setCheckable(checkable);
    b->setAutoRaise(true);
    if (!textLabel.isEmpty()) {
        b->setText(textLabel);
    }
    b->setProperty("classicBtn", true);
    b->setCursor(Qt::PointingHandCursor);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    connect(b, &QToolButton::clicked, this, [this, actionId]() { emit actionTriggered(actionId); });
    bar->addWidget(b);
    buttons_.push_back({b, iconId, -1, actionId});
    actionBtnMap_[actionId].push_back(b);
    return b;
}

void ClassicToolbarManager::setActiveTool(ToolId id) {
    const int target = static_cast<int>(id);
    for (auto it = toolBtnMap_.begin(); it != toolBtnMap_.end(); ++it) {
        const bool active = (it.key() == target);
        for (auto* b : it.value()) {
            b->blockSignals(true);
            b->setChecked(active);
            b->blockSignals(false);
        }
    }
}

void ClassicToolbarManager::setDarkTheme(bool dark) {
    dark_ = dark;
    for (const auto& ref : buttons_) {
        if (ref.btn) {
            ref.btn->setIcon(PdsIconRegistry::icon(ref.iconId, dark_, 18));
        }
    }
}

void ClassicToolbarManager::setUndoRedoEnabled(bool canUndo, bool canRedo) {
    if (undoBtn_) undoBtn_->setEnabled(canUndo);
    if (redoBtn_) redoBtn_->setEnabled(canRedo);
}

void ClassicToolbarManager::setActionChecked(const QString& actionId, bool checked) {
    const auto list = actionBtnMap_.value(actionId);
    for (auto* b : list) {
        if (!b || !b->isCheckable()) continue;
        b->blockSignals(true);
        b->setChecked(checked);
        b->blockSignals(false);
    }
}

void ClassicToolbarManager::setClassicModeVisible(bool visible) {
    if (classicModeVisible_ == visible) {
        // Still enforce visibility in case a toolbar changed externally
        for (size_t i = 0; i < toolbars_.size(); ++i) {
            toolbars_[i]->setVisible(visible && userVisible_[i]);
        }
        return;
    }
    if (!visible) {
        // Snapshot individual visibility before hiding for Modern UI
        for (size_t i = 0; i < toolbars_.size(); ++i) {
            userVisible_[i] = !toolbars_[i]->isHidden();
            toolbars_[i]->setVisible(false);
        }
    } else {
        for (size_t i = 0; i < toolbars_.size(); ++i) {
            toolbars_[i]->setVisible(userVisible_[i]);
        }
    }
    classicModeVisible_ = visible;
}

void ClassicToolbarManager::populateVisibilityMenu(QMenu* menu) {
    if (!menu) return;
    menu->clear();
    std::vector<std::pair<QAction*, size_t>> pairs;
    pairs.reserve(toolbars_.size());
    for (size_t i = 0; i < toolbars_.size(); ++i) {
        auto* act = menu->addAction(titles_[static_cast<int>(i)]);
        act->setCheckable(true);
        act->setChecked(classicModeVisible_ ? !toolbars_[i]->isHidden() : userVisible_[i]);
        connect(act, &QAction::toggled, this, [this, i](bool on) {
            userVisible_[i] = on;
            if (classicModeVisible_) {
                toolbars_[i]->setVisible(on);
            }
        });
        pairs.push_back({act, i});
    }
    connect(menu, &QMenu::aboutToShow, menu, [this, pairs]() {
        for (const auto& [act, idx] : pairs) {
            if (!act || idx >= toolbars_.size()) continue;
            act->blockSignals(true);
            act->setChecked(classicModeVisible_ ? !toolbars_[idx]->isHidden() : userVisible_[idx]);
            act->blockSignals(false);
        }
    });
    menu->addSeparator();
    auto* showAllAct = menu->addAction(QStringLiteral("全部显示 9 组工具栏"));
    connect(showAllAct, &QAction::triggered, this, [this]() {
        for (size_t i = 0; i < toolbars_.size(); ++i) {
            userVisible_[i] = true;
            if (classicModeVisible_) toolbars_[i]->setVisible(true);
        }
    });
    auto* rstAct = menu->addAction(QStringLiteral("恢复经典默认工具栏布局"));
    connect(rstAct, &QAction::triggered, this, &ClassicToolbarManager::resetLayout);
}

void ClassicToolbarManager::resetLayout() {
    for (size_t i = 0; i < toolbars_.size(); ++i) {
        win_->removeToolBar(toolbars_[i]);
    }
    for (size_t i = 0; i < toolbars_.size(); ++i) {
        if (breakBefore_[i]) {
            win_->addToolBarBreak(defaultAreas_[i]);
        }
        win_->addToolBar(defaultAreas_[i], toolbars_[i]);
        userVisible_[i] = defaultVisible_[i];
        toolbars_[i]->setVisible(classicModeVisible_ && userVisible_[i]);
    }
}

void ClassicToolbarManager::saveLayout() {
    QSettings s(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
    for (size_t i = 0; i < toolbars_.size(); ++i) {
        const bool vis = classicModeVisible_ ? !toolbars_[i]->isHidden() : userVisible_[i];
        s.setValue(QStringLiteral("ClassicUI/ToolbarVisible/%1").arg(toolbars_[i]->objectName()), vis);
    }
}

void ClassicToolbarManager::restoreLayout() {
    QSettings s(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
    for (size_t i = 0; i < toolbars_.size(); ++i) {
        const QString key = QStringLiteral("ClassicUI/ToolbarVisible/%1").arg(toolbars_[i]->objectName());
        userVisible_[i] = s.value(key, static_cast<bool>(defaultVisible_[i])).toBool();
        toolbars_[i]->setVisible(classicModeVisible_ && userVisible_[i]);
    }
}

} // namespace pds::ui
