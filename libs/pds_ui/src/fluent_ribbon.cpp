#include "pds_ui/fluent_ribbon.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/ui_animations.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QAbstractButton>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace pds::ui {

using pds::guide::RichTooltipManager;
using pds::tools::ToolId;

FluentRibbon::FluentRibbon(QWidget* parent) : QWidget(parent) {
    setObjectName("FluentRibbon");
    setAttribute(Qt::WA_StyledBackground, true);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ONE Single Unified Title + QAT + Inline 9-Tab Bar + Window Controls
    root->addWidget(buildUnifiedTitleBar());

    stack_ = new QStackedWidget(this);
    stack_->setObjectName("RibbonStrip");
    stack_->setAttribute(Qt::WA_StyledBackground, true);
    stack_->setFixedHeight(84);
    stack_->setMaximumHeight(84);
    root->addWidget(stack_);

    // 1. 开始
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());
        hl->addWidget(makeGroup(QStringLiteral("文件"), {
            makeLargeActionBtn(QStringLiteral("新建"), "new_doc", "file_new", "file_new"),
            makeLargeActionBtn(QStringLiteral("导入DXF"), "import_dxf", "file_import_dxf", "file_import_dxf"),
            makeLargeActionBtn(QStringLiteral("打开"), "open_file", "file_open", "file_open"),
            makeLargeActionBtn(QStringLiteral("保存"), "save", "file_save", "file_save"),
            makeLargeActionBtn(QStringLiteral("另存为"), "save_as", "file_save_as", "file_save_as"),
            makeLargeActionBtn(QStringLiteral("示例"), "sample", "file_sample", "file_sample_menu")
        }));
        hl->addWidget(makeSeparator());
        undoBtn_ = makeLargeActionBtn(QStringLiteral("撤销"), "undo", "edit_undo", "edit_undo");
        redoBtn_ = makeLargeActionBtn(QStringLiteral("重做"), "redo", "edit_redo", "edit_redo");
        hl->addWidget(makeGroup(QStringLiteral("编辑"), {
            undoBtn_, redoBtn_,
            makeLargeActionBtn(QStringLiteral("复制"), "copy", "edit_copy", "edit_copy"),
            makeLargeActionBtn(QStringLiteral("粘贴"), "paste", "edit_paste", "edit_paste"),
            makeLargeToolBtn(QStringLiteral("删除"), "delete", "delete_entity", ToolId::DeleteEntity, false)
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("选择与视图"), {
            makeLargeToolBtn(QStringLiteral("选择"), "select", "select", ToolId::Select),
            makeLargeToolBtn(QStringLiteral("移动点"), "move_point", "move_point", ToolId::MovePoint),
            makeLargeToolBtn(QStringLiteral("框选多点"), "multi_move", "multi_move", ToolId::MultiMove),
            makeLargeActionBtn(QStringLiteral("全图"), "fit_all", "view_fit", "view_fit"),
            makeLargeActionBtn(QStringLiteral("按排工作区"), "arrange", "arrange_workspace", "arrange_workspace")
        }));
        hl->addStretch(1);
        registerTab(QStringLiteral("开始"), page);
    }

    // 2. 点与曲线
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());
        hl->addWidget(makeGroup(QStringLiteral("轮廓点编辑"), {
            makeLargeToolBtn(QStringLiteral("线上加点"), "add_point", "add_point", ToolId::AddPoint),
            makeLargeToolBtn(QStringLiteral("弧线切换"), "toggle_curve", "toggle_curve", ToolId::ToggleCurve),
            makeLargeToolBtn(QStringLiteral("弧形"), "arc", "arc_tool", ToolId::ArcTool),
            makeLargeToolBtn(QStringLiteral("圆角"), "round_corner", "round_corner", ToolId::RoundCorner),
            makeLargeToolBtn(QStringLiteral("切角"), "chamfer", "chamfer_corner", ToolId::ChamferCorner),
            makeLargeActionBtn(QStringLiteral("清多余点"), "cleanup", "cleanup_points", "cleanup_points")
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("精确变形移动"), {
            makeLargeToolBtn(QStringLiteral("比例移动"), "move_prop", "move_proportional", ToolId::MoveProportional),
            makeLargeToolBtn(QStringLiteral("平行移动"), "move_parallel", "move_parallel", ToolId::MoveParallel),
            makeLargeToolBtn(QStringLiteral("沿线滑动"), "slide_point", "slide_point", ToolId::SlidePoint),
            makeLargeToolBtn(QStringLiteral("子段移动"), "subsegment", "subsegment_move", ToolId::SubsegmentMove),
            makeLargeToolBtn(QStringLiteral("对齐点"), "align_points", "align_points", ToolId::AlignPoints),
            makeLargeToolBtn(QStringLiteral("沿线对齐"), "align_line", "align_by_line", ToolId::AlignByLine)
        }));
        hl->addStretch(1);
        registerTab(QStringLiteral("点与曲线"), page);
    }

    // 3. 缝份与工艺
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());
        auto* showSeamBtn = makeLargeActionBtn(QStringLiteral("显隐缝份"), "show_seam", "toggle_seam", "toggle_seam", true);
        showSeamBtn->setChecked(true);
        hl->addWidget(makeGroup(QStringLiteral("外轮廓与内部缝份"), {
            makeLargeToolBtn(QStringLiteral("加改缝份"), "seam", "seam_allowance", ToolId::SeamAllowance),
            makeLargeActionBtn(QStringLiteral("基本缝份"), "seam", "basic_seam_dlg", "basic_seam_dlg"),
            makeLargeActionBtn(QStringLiteral("13种缝角"), "seam_corner", "seam_corner", "seam_corner_dlg"),
            makeLargeToolBtn(QStringLiteral("匹配缝份"), "match_seam", "match_seam", ToolId::MatchSeam),
            makeLargeToolBtn(QStringLiteral("移除缝份"), "remove_seam", "remove_seam", ToolId::RemoveSeam, false),
            makeLargeActionBtn(QStringLiteral("F5内外缝"), "toggle_sew_cut", "toggle_sew_cut_f5", "toggle_sew_cut_f5"),
            makeLargeActionBtn(QStringLiteral("内部F5"), "internal_seam", "toggle_internal_seam_f5", "toggle_internal_seam_f5"),
            makeLargeActionBtn(QStringLiteral("交换净毛"), "swap_sew_cut", "swap_sew_cut", "swap_sew_cut"),
            showSeamBtn
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("刀口与钻孔"), {
            makeLargeToolBtn(QStringLiteral("加刀口"), "notch", "add_notch", ToolId::AddNotch),
            makeLargeToolBtn(QStringLiteral("点上刀口"), "notch_point", "add_notch_on_point", ToolId::AddNotchOnPoint),
            makeLargeToolBtn(QStringLiteral("均布刀口"), "notch_along", "notch_along_seg", ToolId::NotchAlongSeg),
            makeLargeActionBtn(QStringLiteral("剪口设置"), "notch", "notch_settings", "notch_settings"),
            makeLargeToolBtn(QStringLiteral("钻孔钮位"), "drill", "drill_hole", ToolId::DrillHole),
            makeLargeToolBtn(QStringLiteral("均布钮位"), "button_along", "button_along_seg", ToolId::ButtonAlongSeg)
        }));
        hl->addStretch(1);
        registerTab(QStringLiteral("缝份与工艺"), page);
    }

    // 4. 裁片与省道
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());
        hl->addWidget(makeGroup(QStringLiteral("内部线与图形"), {
            makeLargeToolBtn(QStringLiteral("内部线"), "internal_line", "internal_line", ToolId::InternalLine),
            makeLargeToolBtn(QStringLiteral("平行内部"), "parallel_internal", "parallel_internal", ToolId::ParallelInternal),
            makeLargeToolBtn(QStringLiteral("延伸内部"), "extend_internal", "extend_internal", ToolId::ExtendInternal),
            makeLargeToolBtn(QStringLiteral("修剪内部"), "trim_internal", "trim_internal", ToolId::TrimInternal),
            makeLargeToolBtn(QStringLiteral("内部圆"), "internal_circle", "internal_circle", ToolId::InternalCircle),
            makeLargeToolBtn(QStringLiteral("内部文字"), "text", "text_tool", ToolId::TextTool),
            makeLargeToolBtn(QStringLiteral("转缝份"), "internal_seam", "convert_internal_to_seam", ToolId::ConvertInternalToSeam)
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("死褶与生褶"), {
            makeLargeToolBtn(QStringLiteral("省道"), "dart", "dart_tool", ToolId::DartTool),
            makeLargeToolBtn(QStringLiteral("枢轴转省"), "dart_pivot", "dart_pivot", ToolId::DartPivot),
            makeLargeActionBtn(QStringLiteral("省道参数"), "dart_multi", "dart_multi", "dart_param_dlg"),
            makeLargeToolBtn(QStringLiteral("生褶/工褶"), "pleat", "create_pleat", ToolId::CreatePleat),
            makeLargeToolBtn(QStringLiteral("开/闭褶"), "pleat_toggle", "pleat_toggle", ToolId::PleatToggle),
            makeLargeToolBtn(QStringLiteral("加容位"), "fullness", "add_fullness", ToolId::AddFullness)
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("建立与裁剪"), {
            makeLargeToolBtn(QStringLiteral("剪开"), "cut", "cut_piece", ToolId::CutPiece),
            makeLargeToolBtn(QStringLiteral("沿线剪开"), "cut_internal", "cut_by_internal", ToolId::CutByInternal),
            makeLargeToolBtn(QStringLiteral("合并"), "join", "join_pieces", ToolId::JoinPieces),
            makeLargeToolBtn(QStringLiteral("描绘建片"), "trace_piece", "trace_piece", ToolId::TracePiece),
            makeLargeToolBtn(QStringLiteral("对折"), "fold_piece", "fold_piece", ToolId::FoldPiece),
            makeLargeActionBtn(QStringLiteral("矩形片"), "rect_piece", "new_rect_piece", "new_rect_piece"),
            makeLargeActionBtn(QStringLiteral("原型建片"), "polygon_piece", "new_polygon_piece", "new_polygon_piece")
        }));
        hl->addStretch(1);
        registerTab(QStringLiteral("裁片与省道"), page);
    }

    // 5. 旋转与对称
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());
        hl->addWidget(makeGroup(QStringLiteral("旋转与翻转"), {
            makeLargeToolBtn(QStringLiteral("旋转"), "rotate", "rotate_piece", ToolId::RotatePiece),
            makeLargeActionBtn(QStringLiteral("逆旋15°"), "undo", "rotate_piece", "rotate_ccw_step"),
            makeLargeActionBtn(QStringLiteral("顺旋15°"), "redo", "rotate_piece", "rotate_cw_step"),
            makeLargeActionBtn(QStringLiteral("水平翻转"), "flip_h", "flip_h", "flip_h"),
            makeLargeActionBtn(QStringLiteral("垂直翻转"), "flip_v", "flip_v", "flip_v"),
            makeLargeActionBtn(QStringLiteral("缩水缩放"), "scale_piece", "scale_piece", "scale_piece_dlg"),
            makeLargeActionBtn(QStringLiteral("锁定裁片"), "lock_piece", "toggle_lock_piece", "toggle_lock_piece"),
            makeLargeActionBtn(QStringLiteral("复原位置"), "restore_pos", "restore_piece_pos", "restore_piece_pos")
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("对称半片"), {
            makeLargeToolBtn(QStringLiteral("对称半片"), "half_fold", "half_fold", ToolId::HalfFold),
            makeLargeToolBtn(QStringLiteral("展开全片"), "unfold", "half_unfold", ToolId::HalfUnfold),
            makeLargeToolBtn(QStringLiteral("关闭半片"), "half_fold", "half_close", ToolId::HalfClose),
            makeLargeToolBtn(QStringLiteral("镜像内部"), "flip_h", "mirror_internals", ToolId::MirrorInternals)
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("基线"), {
            makeLargeToolBtn(QStringLiteral("布纹线"), "grainline", "grainline", ToolId::Grainline),
            makeLargeActionBtn(QStringLiteral("布纹摆正"), "align_grain", "align_grain", "align_grain"),
            makeLargeActionBtn(QStringLiteral("布纹归中"), "reset_grain", "reset_grain", "reset_grain"),
            makeLargeActionBtn(QStringLiteral("垂直基线"), "vertical_grain", "vertical_grainline", "vertical_grainline")
        }));
        hl->addStretch(1);
        registerTab(QStringLiteral("旋转与对称"), page);
    }

    // 6. 测量与比对
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());
        hl->addWidget(makeGroup(QStringLiteral("尺寸测量与POM"), {
            makeLargeToolBtn(QStringLiteral("距离测量"), "measure", "measure_distance", ToolId::MeasureDistance),
            makeLargeToolBtn(QStringLiteral("精确段长"), "segment_length", "segment_length", ToolId::SegmentLength),
            makeLargeToolBtn(QStringLiteral("长度比对"), "compare", "compare_segments", ToolId::CompareSegments),
            makeLargeActionBtn(QStringLiteral("POM测点"), "pom_table", "panel_pom", "panel_pom"),
            makeLargeActionBtn(QStringLiteral("显示边长"), "lengths", "toggle_lengths", "toggle_lengths", true)
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("缝合步行"), {
            makeLargeToolBtn(QStringLiteral("拼合走边"), "walk", "walk_piece", ToolId::WalkPiece),
            makeLargeToolBtn(QStringLiteral("多段步行"), "walk_segments", "walk_segments", ToolId::WalkSegments),
            makeLargeActionBtn(QStringLiteral("步行选项"), "walk_dir", "walk_options_ctrl_w", "walk_options_ctrl_w"),
            makeLargeActionBtn(QStringLiteral("走边眼刀"), "notch", "walk_notch_f12", "walk_notch_f12")
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("约束与比对"), {
            makeLargeToolBtn(QStringLiteral("等长约束"), "equal_segments", "equal_segments", ToolId::EqualSegments),
            makeLargeToolBtn(QStringLiteral("点连接"), "point_connection", "point_connection", ToolId::PointConnection),
            makeLargeActionBtn(QStringLiteral("约束面板"), "constraint_panel", "panel_constraints", "panel_constraints"),
            makeLargeToolBtn(QStringLiteral("痕迹线"), "track_line", "track_line", ToolId::TrackLineTool),
            makeLargeActionBtn(QStringLiteral("原版对比"), "diff", "toggle_diff", "toggle_diff", true)
        }));
        hl->addStretch(1);
        registerTab(QStringLiteral("测量与比对"), page);
    }

    // 7. 排版与导出
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());
        hl->addWidget(makeGroup(QStringLiteral("多面料排料与批处理"), {
            makeLargeActionBtn(QStringLiteral("自动排料"), "nesting", "open_nesting", "open_nesting"),
            makeLargeActionBtn(QStringLiteral("批处理.btf"), "batch_run", "open_batch_runner", "open_batch_runner")
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("工业矢量与工艺单导出"), {
            makeLargeActionBtn(QStringLiteral("导出DXF"), "export_dxf", "export_dxf", "export_dxf"),
            makeLargeActionBtn(QStringLiteral("导出PLT"), "export_plt", "export_plt", "export_plt"),
            makeLargeActionBtn(QStringLiteral("导出SVG"), "export_svg", "export_svg", "export_svg"),
            makeLargeActionBtn(QStringLiteral("导出PDF"), "export_pdf", "export_pdf", "export_pdf"),
            makeLargeActionBtn(QStringLiteral("工艺单PDF"), "export_pdf", "export_pdf", "export_techpack_pdf"),
            makeLargeActionBtn(QStringLiteral("导出CSV"), "export_csv", "export_csv", "export_csv")
        }));
        hl->addStretch(1);
        registerTab(QStringLiteral("排版与导出"), page);
    }

    // 8. 视图与设置
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());

        auto* catiaBtn = new QToolButton(page);
        catiaBtn->setText(QStringLiteral("CATIA工具条"));
        catiaBtn->setIcon(FluentTheme::makeSvgIcon("toolbar_layout", "#E6EAF0", 20));
        catiaBtn->setIconSize(QSize(20, 20));
        catiaBtn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        catiaBtn->setProperty("ribbonBtn", true);
        catiaBtn->setPopupMode(QToolButton::InstantPopup);
        catiaBtn->setMinimumSize(78, 54);
        catiaMenu_ = new QMenu(catiaBtn);
        catiaBtn->setMenu(catiaMenu_);
        RichTooltipManager::instance().attach(catiaBtn, "catia_reset_layout");
        iconRefs_.push_back({catiaBtn, "toolbar_layout", 20, false});

        hl->addWidget(makeGroup(QStringLiteral("CATIA 环绕工具条"), {
            catiaBtn,
            makeLargeActionBtn(QStringLiteral("恢复布局"), "toolbar_layout", "catia_reset_layout", "catia_reset_layout")
        }));
        hl->addWidget(makeSeparator());

        auto* cursorHintBtn = makeLargeActionBtn(QStringLiteral("鼠标旁说明"), "cursor_hint", "cursor_hint_toggle", "cursor_hint_toggle", true);
        cursorHintBtn->setChecked(true);
        hl->addWidget(makeGroup(QStringLiteral("交互与设置"), {
            cursorHintBtn,
            makeLargeActionBtn(QStringLiteral("首选项(\\)"), "preferences", "open_preferences", "open_preferences"),
            makeLargeActionBtn(QStringLiteral("视图F10"), "view_filter_f10", "panel_view_f10", "panel_view_f10"),
            makeLargeActionBtn(QStringLiteral("裁片总表"), "piece_table", "panel_piece_table", "panel_piece_table"),
            makeLargeActionBtn(QStringLiteral("面料颜色"), "palette", "fabric_color_mgr", "fabric_color_mgr"),
            makeLargeActionBtn(QStringLiteral("线型线宽"), "line_style", "line_style_settings", "line_style_settings")
        }));
        hl->addWidget(makeSeparator());

        auto* darkBtn = makeLargeActionBtn(QStringLiteral("护眼深色"), "theme_dark", "theme_dark", "theme_dark", true);
        auto* lightBtn = makeLargeActionBtn(QStringLiteral("浅色主题"), "theme_light", "theme_light", "theme_light", true);
        auto* switchClassicBtn = makeLargeActionBtn(QStringLiteral("经典PDS"), "ui_classic", "ui_switch_classic", "switch_ui_classic");
        darkBtn->setChecked(true);
#ifdef Q_OS_MACOS
        auto* glassBtn = makeLargeActionBtn(QStringLiteral("磨砂增强"), "toolbar_layout", "theme_dark", "toggle_glass_clarity", true);
        glassBtn->setChecked(false);
        hl->addWidget(makeGroup(QStringLiteral("双 UI 与主题"), {switchClassicBtn, darkBtn, lightBtn, glassBtn}));
#else
        hl->addWidget(makeGroup(QStringLiteral("双 UI 与主题"), {switchClassicBtn, darkBtn, lightBtn}));
#endif
        hl->addStretch(1);
        registerTab(QStringLiteral("视图与设置"), page);
    }

    // 9. 新手帮助
    {
        QWidget* page = makeTabPage();
        auto* hl = qobject_cast<QHBoxLayout*>(page->layout());
        hl->addWidget(makeGroup(QStringLiteral("帮助与导览"), {
            makeLargeActionBtn(QStringLiteral("使用指南"), "help", "open_guide", "open_guide"),
            makeLargeActionBtn(QStringLiteral("5步导览"), "tour", "open_tour", "open_tour"),
            makeLargeActionBtn(QStringLiteral("快捷键表"), "keyboard", "open_shortcuts", "open_shortcuts")
        }));
        hl->addWidget(makeSeparator());
        hl->addWidget(makeGroup(QStringLiteral("内置示例样板"), {
            makeLargeActionBtn(QStringLiteral("女装原型"), "sample", "load_sample_0", "load_sample_0"),
            makeLargeActionBtn(QStringLiteral("男装衬衫"), "sample", "load_sample_1", "load_sample_1"),
            makeLargeActionBtn(QStringLiteral("A字半裙"), "sample", "load_sample_2", "load_sample_2")
        }));
        hl->addStretch(1);
        registerTab(QStringLiteral("新手帮助"), page);
    }

    setTabIndex(0);
    setActiveTool(ToolId::Select);
}

QWidget* FluentRibbon::buildUnifiedTitleBar() {
    headerBar_ = new QWidget(this);
    headerBar_->setObjectName("UnifiedTitleBar");
    headerBar_->setAttribute(Qt::WA_StyledBackground, true);
#ifdef Q_OS_MACOS
    headerBar_->setFixedHeight(38);
    auto* lay = new QHBoxLayout(headerBar_);
    // Reserve space for native macOS traffic lights (close/minimize/zoom)
    lay->setContentsMargins(78, 0, 10, 0);
#else
    headerBar_->setFixedHeight(36);
    auto* lay = new QHBoxLayout(headerBar_);
    lay->setContentsMargins(8, 0, 0, 0);
#endif
    lay->setSpacing(2);

    // Brand + Compact Document Title
    auto* logo = new QLabel(headerBar_);
    logo->setPixmap(FluentTheme::makeSvgIcon("brand", "#FFFFFF", 18).pixmap(18, 18));
    logo->setFixedSize(20, 20);
    lay->addWidget(logo);
    lay->addSpacing(4);

    docTitleLabel_ = new QLabel(QStringLiteral("PatternStudio"), headerBar_);
    docTitleLabel_->setObjectName("DocTitleLabel");
    docTitleLabel_->setMaximumWidth(185);
    lay->addWidget(docTitleLabel_);
    lay->addSpacing(6);

    // Compact QAT Buttons
    auto addQat = [&](const QString& icon, const QString& tipText, const QString& helpId, const QString& actId) -> QToolButton* {
        auto* b = new QToolButton(headerBar_);
        b->setIcon(FluentTheme::makeSvgIcon(icon, dark_ ? "#DCE3EC" : "#FFFFFF", 15));
        b->setIconSize(QSize(15, 15));
        b->setFixedSize(24, 24);
        b->setProperty("headerBtn", true);
        b->setAccessibleName(tipText);
        RichTooltipManager::instance().attach(b, helpId.toStdString());
        connect(b, &QToolButton::clicked, this, [this, actId]() { emit actionTriggered(actId); });
        lay->addWidget(b);
        iconRefs_.push_back({b, icon, 15, true});
        return b;
    };

    addQat("new_doc", QStringLiteral("新建"), "file_new", "file_new");
    addQat("open_file", QStringLiteral("打开"), "file_open", "file_open");
    addQat("save", QStringLiteral("保存"), "file_save", "file_save");
    qatUndoBtn_ = addQat("undo", QStringLiteral("撤销"), "edit_undo", "edit_undo");
    qatRedoBtn_ = addQat("redo", QStringLiteral("重做"), "edit_redo", "edit_redo");
    addQat("fit_all", QStringLiteral("全图"), "view_fit", "view_fit");

    // Subtle divider between QAT and inline Ribbon tabs
    auto* div = new QFrame(headerBar_);
    div->setObjectName("HeaderSep");
    div->setFixedSize(1, 18);
    lay->addSpacing(4);
    lay->addWidget(div);
    lay->addSpacing(4);

    // Inline 9-tab container
    tabInsertAnchor_ = new QWidget(headerBar_);
    tabInsertAnchor_->setStyleSheet("background:transparent;");
    tabInlineLayout_ = new QHBoxLayout(tabInsertAnchor_);
    tabInlineLayout_->setContentsMargins(0, 0, 0, 0);
    tabInlineLayout_->setSpacing(1);
    lay->addWidget(tabInsertAnchor_);

    // Draggable blank spacer (HTCAPTION)
    lay->addStretch(1);

    // Right-side prominent Dual-UI Switch button + Preferences (\) + quick actions + collapse chevron
    auto* switchClassicHdr = new QToolButton(headerBar_);
    switchClassicHdr->setText(QStringLiteral("切换经典 PDS"));
    switchClassicHdr->setIcon(FluentTheme::makeSvgIcon("ui_classic", dark_ ? "#E6EAF0" : "#FFFFFF", 14));
    switchClassicHdr->setIconSize(QSize(14, 14));
    switchClassicHdr->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    switchClassicHdr->setProperty("uiSwitchBtn", true);
    switchClassicHdr->setFixedHeight(24);
    RichTooltipManager::instance().attach(switchClassicHdr, "ui_switch_classic");
    connect(switchClassicHdr, &QToolButton::clicked, this, [this]() {
        emit actionTriggered(QStringLiteral("switch_ui_classic"));
    });
    lay->addWidget(switchClassicHdr);
    iconRefs_.push_back({switchClassicHdr, "ui_classic", 14, true});
    actionButtons_.insert(QStringLiteral("switch_ui_classic_hdr"), switchClassicHdr);
    lay->addSpacing(4);

    auto* quickPref = addQat("preferences", QStringLiteral("首选项 (\\)"), "open_preferences", "open_preferences");
    quickPref->setFixedSize(26, 24);
    auto* quickColors = addQat("palette", QStringLiteral("面料色"), "fabric_color_mgr", "fabric_color_mgr");
    quickColors->setFixedSize(26, 24);
    auto* quickNest = addQat("nesting", QStringLiteral("排料"), "open_nesting", "open_nesting");
    quickNest->setFixedSize(26, 24);
    auto* quickHelp = addQat("help", QStringLiteral("指南"), "open_guide", "open_guide");
    quickHelp->setFixedSize(26, 24);

    collapseBtn_ = new QToolButton(headerBar_);
    collapseBtn_->setIcon(FluentTheme::makeSvgIcon("collapse_up", dark_ ? "#DCE3EC" : "#FFFFFF", 14));
    collapseBtn_->setIconSize(QSize(14, 14));
    collapseBtn_->setFixedSize(26, 24);
    collapseBtn_->setProperty("headerBtn", true);
    RichTooltipManager::instance().attach(collapseBtn_, "ribbon_collapse");
    connect(collapseBtn_, &QToolButton::clicked, this, [this]() {
        setRibbonCollapsed(!collapsed_, true);
    });
    lay->addWidget(collapseBtn_);
    lay->addSpacing(4);

#ifndef Q_OS_MACOS
    // Custom Window Control Buttons (— □ ×)
    auto addWinCtrl = [&](const QString& icon, const QString& helpId, bool isClose) -> QToolButton* {
        auto* b = new QToolButton(headerBar_);
        b->setIcon(FluentTheme::makeSvgIcon(icon, dark_ ? "#DCE3EC" : "#FFFFFF", 13));
        b->setIconSize(QSize(13, 13));
        b->setFixedSize(40, 36);
        b->setProperty(isClose ? "winClose" : "winCtrl", true);
        RichTooltipManager::instance().attach(b, helpId.toStdString());
        lay->addWidget(b);
        iconRefs_.push_back({b, icon, 13, true});
        return b;
    };
    minBtn_ = addWinCtrl("win_min", "win_minimize", false);
    maxBtn_ = addWinCtrl("win_max", "win_maximize", false);
    closeBtn_ = addWinCtrl("win_close", "win_close", true);
    connect(minBtn_, &QToolButton::clicked, this, &FluentRibbon::windowMinimizeRequested);
    connect(maxBtn_, &QToolButton::clicked, this, &FluentRibbon::windowMaximizeToggleRequested);
    connect(closeBtn_, &QToolButton::clicked, this, &FluentRibbon::windowCloseRequested);
#endif

    return headerBar_;
}

void FluentRibbon::registerTab(const QString& title, QWidget* page) {
    const int idx = stack_->addWidget(page);
    auto* tb = new QToolButton(tabInsertAnchor_);
    tb->setText(title);
    tb->setCheckable(true);
    tb->setFixedHeight(36);
    tb->setProperty("ribbonTab", true);
    RichTooltipManager::instance().attach(tb, "ribbon_collapse");
    connect(tb, &QToolButton::clicked, this, [this, idx]() {
        if (collapsed_) {
            setRibbonCollapsed(false, true);
        }
        setTabIndex(idx);
    });
    tabInlineLayout_->addWidget(tb);
    tabButtons_.push_back(tb);
}

void FluentRibbon::setDocumentTitle(const QString& title) {
    if (!docTitleLabel_) return;
    const QFontMetrics fm(docTitleLabel_->font());
    docTitleLabel_->setText(fm.elidedText(title, Qt::ElideRight, 178));
    docTitleLabel_->setToolTip(title);
}

void FluentRibbon::setMaximizedState(bool maximized) {
    maximized_ = maximized;
    if (maxBtn_) {
        maxBtn_->setIcon(FluentTheme::makeSvgIcon(
            maximized_ ? "win_restore" : "win_max",
            dark_ ? "#DCE3EC" : "#FFFFFF", 13));
    }
}

bool FluentRibbon::isHeaderDraggableAt(const QPoint& globalPos) const {
    if (!headerBar_) return false;
    const QPoint local = headerBar_->mapFromGlobal(globalPos);
    if (!headerBar_->rect().contains(local)) return false;
    QWidget* child = headerBar_->childAt(local);
    while (child && child != headerBar_) {
        if (qobject_cast<QAbstractButton*>(child)) return false;
        child = child->parentWidget();
    }
    return true;
}

QWidget* FluentRibbon::makeTabPage() {
    auto* w = new QWidget(stack_);
    auto* hl = new QHBoxLayout(w);
    hl->setContentsMargins(8, 2, 8, 2);
    hl->setSpacing(3);
    return w;
}

QWidget* FluentRibbon::makeGroup(const QString& title, const std::vector<QWidget*>& widgets) {
    auto* grp = new QWidget(this);
    auto* vl = new QVBoxLayout(grp);
    vl->setContentsMargins(2, 0, 2, 0);
    vl->setSpacing(1);

    auto* row = new QHBoxLayout();
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    for (auto* w : widgets) row->addWidget(w);
    vl->addLayout(row, 1);

    auto* lbl = new QLabel(title, grp);
    lbl->setObjectName("RibbonGroupLabel");
    lbl->setAlignment(Qt::AlignCenter);
    vl->addWidget(lbl);
    return grp;
}

QWidget* FluentRibbon::makeSeparator() {
    auto* line = new QFrame(this);
    line->setObjectName("RibbonSep");
    line->setFrameShape(QFrame::VLine);
    return line;
}

QToolButton* FluentRibbon::makeLargeToolBtn(const QString& text, const QString& iconName,
                                            const QString& helpId, ToolId toolId, bool checkable) {
    auto* b = new QToolButton(this);
    b->setText(text);
    b->setIcon(FluentTheme::makeSvgIcon(iconName, dark_ ? "#E6EAF0" : "#323130", 20));
    b->setIconSize(QSize(20, 20));
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setProperty("ribbonBtn", true);
    b->setCheckable(checkable);
    b->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    const int textW = b->fontMetrics().horizontalAdvance(text) + 14;
    b->setMinimumSize(std::max(48, textW), 54);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    connect(b, &QToolButton::clicked, this, [this, toolId]() { emit toolSelected(toolId); });
    toolButtons_.insert(static_cast<int>(toolId), b);
    iconRefs_.push_back({b, iconName, 20, false});
    return b;
}

QToolButton* FluentRibbon::makeLargeActionBtn(const QString& text, const QString& iconName,
                                              const QString& helpId, const QString& actionId, bool checkable) {
    auto* b = new QToolButton(this);
    b->setText(text);
    b->setIcon(FluentTheme::makeSvgIcon(iconName, dark_ ? "#E6EAF0" : "#323130", 20));
    b->setIconSize(QSize(20, 20));
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setProperty("ribbonBtn", true);
    b->setCheckable(checkable);
    b->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    const int textW = b->fontMetrics().horizontalAdvance(text) + 14;
    b->setMinimumSize(std::max(48, textW), 54);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    connect(b, &QToolButton::clicked, this, [this, actionId]() { emit actionTriggered(actionId); });
    actionButtons_.insert(actionId, b);
    iconRefs_.push_back({b, iconName, 20, false});
    return b;
}

void FluentRibbon::setActiveTool(ToolId id) {
    const int target = static_cast<int>(id);
    for (auto it = toolButtons_.begin(); it != toolButtons_.end(); ++it) {
        if (it.value()->isCheckable()) {
            it.value()->blockSignals(true);
            it.value()->setChecked(it.key() == target);
            it.value()->blockSignals(false);
        }
    }
}

void FluentRibbon::setUndoRedoEnabled(bool canUndo, bool canRedo) {
    if (undoBtn_) undoBtn_->setEnabled(canUndo);
    if (redoBtn_) redoBtn_->setEnabled(canRedo);
    if (qatUndoBtn_) qatUndoBtn_->setEnabled(canUndo);
    if (qatRedoBtn_) qatRedoBtn_->setEnabled(canRedo);
}

void FluentRibbon::setToggleState(const QString& actionId, bool checked) {
    auto it = actionButtons_.find(actionId);
    if (it != actionButtons_.end() && it.value()->isCheckable()) {
        it.value()->blockSignals(true);
        it.value()->setChecked(checked);
        it.value()->blockSignals(false);
    }
}

void FluentRibbon::setTabIndex(int idx) {
    if (idx < 0 || idx >= stack_->count()) return;
    stack_->setCurrentIndex(idx);
    for (int i = 0; i < static_cast<int>(tabButtons_.size()); ++i) {
        tabButtons_[i]->blockSignals(true);
        tabButtons_[i]->setChecked(i == idx);
        tabButtons_[i]->blockSignals(false);
    }
}

void FluentRibbon::setRibbonCollapsed(bool collapsed, bool animate) {
    if (collapsed_ == collapsed && stack_->isVisible() == !collapsed) return;
    collapsed_ = collapsed;
    const int targetH = collapsed_ ? 0 : 84;
    if (animate) {
        const int fromH = stack_->isVisible() ? stack_->height() : 0;
        UiAnimationManager::animateMaxHeight(stack_, fromH, targetH, 160, [this]() {
            if (collapsed_) stack_->hide();
        });
    } else {
        stack_->setMaximumHeight(targetH);
        stack_->setVisible(!collapsed_);
    }
    if (collapseBtn_) {
        collapseBtn_->setIcon(FluentTheme::makeSvgIcon(
            collapsed_ ? "expand_down" : "collapse_up",
            dark_ ? "#DCE3EC" : "#FFFFFF", 14));
    }
    emit collapsedChanged(collapsed_);
}

void FluentRibbon::setDarkTheme(bool dark) {
    dark_ = dark;
    const QString fg = dark ? "#E6EAF0" : "#323130";
    const QString hFg = dark ? "#DCE3EC" : "#FFFFFF";
    for (auto& ref : iconRefs_) {
        if (!ref.btn) continue;
        ref.btn->setIcon(FluentTheme::makeSvgIcon(ref.iconName, ref.inHeader ? hFg : fg, ref.px));
    }
    setMaximizedState(maximized_);
    if (collapseBtn_) {
        collapseBtn_->setIcon(FluentTheme::makeSvgIcon(
            collapsed_ ? "expand_down" : "collapse_up", hFg, 14));
    }
}

} // namespace pds::ui
