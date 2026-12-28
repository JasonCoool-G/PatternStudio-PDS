#include "pds_ui/catia_toolbars.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QAction>
#include <QMainWindow>
#include <QMenu>
#include <QSettings>
#include <QToolBar>
#include <QToolButton>

namespace pds::ui {

using pds::guide::RichTooltipManager;
using pds::tools::ToolId;

CatiaToolbarManager::CatiaToolbarManager(QMainWindow* mainWindow)
    : QObject(mainWindow), win_(mainWindow) {
    // 1. 我的喜爱工具 (Top)
    {
        auto* b = createBar(0, QStringLiteral("我的喜爱工具"), "CatiaBar_Favorites", "catia_tb_0", Qt::TopToolBarArea, true);
        addToolBtn(b, "select",         "select",              ToolId::Select);
        addToolBtn(b, "move_point",     "move_point",          ToolId::MovePoint);
        addToolBtn(b, "multi_move",     "multi_move",          ToolId::MultiMove);
        addToolBtn(b, "seam",           "seam_allowance",      ToolId::SeamAllowance);
        addActionBtn(b, "toggle_sew_cut", "toggle_sew_cut_f5", "toggle_sew_cut_f5");
        addToolBtn(b, "notch",          "add_notch",           ToolId::AddNotch);
        addToolBtn(b, "walk",           "walk_piece",          ToolId::WalkPiece);
        addActionBtn(b, "walk_dir",     "walk_options_ctrl_w", "walk_options_ctrl_w");
    }
    // 2. 一般工具 (Toggleable, hidden initially for clean perimeter)
    {
        auto* b = createBar(1, QStringLiteral("一般工具"), "CatiaBar_General", "catia_tb_1", Qt::TopToolBarArea, false);
        addActionBtn(b, "undo",         "edit_undo",         "edit_undo");
        addActionBtn(b, "redo",         "edit_redo",         "edit_redo");
        addActionBtn(b, "copy",         "edit_copy",         "edit_copy");
        addActionBtn(b, "paste",        "edit_paste",        "edit_paste");
        addToolBtn(b, "delete",         "delete_entity",     ToolId::DeleteEntity);
        addToolBtn(b, "text",           "text_tool",         ToolId::TextTool);
        addToolBtn(b, "measure",        "measure_distance",  ToolId::MeasureDistance);
        addToolBtn(b, "compare",        "compare_segments",  ToolId::CompareSegments);
        addActionBtn(b, "arrange",      "arrange_workspace", "arrange_workspace");
    }
    // 3. 输入 (Toggleable, hidden initially for clean perimeter)
    {
        auto* b = createBar(2, QStringLiteral("输入"), "CatiaBar_Input", "catia_tb_2", Qt::TopToolBarArea, false);
        addActionBtn(b, "import_dxf",   "file_import_dxf",          "file_import_dxf");
        addToolBtn(b, "seam",           "convert_internal_to_seam", ToolId::ConvertInternalToSeam);
        addActionBtn(b, "swap_sew_cut", "swap_sew_cut",             "swap_sew_cut");
    }
    // 4. 点-剪口-钮位 (Right)
    {
        auto* b = createBar(3, QStringLiteral("点-剪口-钮位"), "CatiaBar_Points", "catia_tb_3", Qt::RightToolBarArea, true);
        addToolBtn(b, "add_point",      "add_point",          ToolId::AddPoint);
        addToolBtn(b, "toggle_curve",   "toggle_curve",       ToolId::ToggleCurve);
        addToolBtn(b, "round_corner",   "round_corner",       ToolId::RoundCorner);
        addToolBtn(b, "notch",          "add_notch",          ToolId::AddNotch);
        addToolBtn(b, "notch_point",    "add_notch_on_point", ToolId::AddNotchOnPoint);
        addToolBtn(b, "drill",          "drill_hole",         ToolId::DrillHole);
        addActionBtn(b, "cleanup",      "cleanup_points",     "cleanup_points");
    }
    // 5. 移动 (Right)
    {
        auto* b = createBar(4, QStringLiteral("移动"), "CatiaBar_Move", "catia_tb_4", Qt::RightToolBarArea, true);
        addToolBtn(b, "move_point",     "move_point",        ToolId::MovePoint);
        addToolBtn(b, "slide_point",    "slide_point",       ToolId::SlidePoint);
        addToolBtn(b, "move_prop",      "move_proportional", ToolId::MoveProportional);
        addToolBtn(b, "move_parallel",  "move_parallel",     ToolId::MoveParallel);
        addToolBtn(b, "align_points",   "align_points",      ToolId::AlignPoints);
    }
    // 6. 旋转 (Right)
    {
        auto* b = createBar(5, QStringLiteral("旋转"), "CatiaBar_Rotate", "catia_tb_5", Qt::RightToolBarArea, true);
        addToolBtn(b, "rotate",         "rotate_piece",      ToolId::RotatePiece);
        addActionBtn(b, "flip_v",       "flip_v",            "flip_v");
        addActionBtn(b, "flip_h",       "flip_h",            "flip_h");
        addActionBtn(b, "align_grain",  "align_grain",       "align_grain");
        addActionBtn(b, "restore_pos",  "restore_piece_pos", "restore_piece_pos");
    }
    // 7. 建立及裁剪 (Top)
    {
        auto* b = createBar(6, QStringLiteral("建立及裁剪"), "CatiaBar_BuildCut", "catia_tb_6", Qt::TopToolBarArea, true);
        addToolBtn(b, "join",           "join_pieces",       ToolId::JoinPieces);
        addToolBtn(b, "cut",            "cut_piece",         ToolId::CutPiece);
        addToolBtn(b, "cut_internal",   "cut_by_internal",   ToolId::CutByInternal);
        addToolBtn(b, "build_piece",    "build_piece",       ToolId::BuildPiece);
        addActionBtn(b, "rect_piece",   "new_rect_piece",    "new_rect_piece");
        addActionBtn(b, "circle_piece", "new_circle_piece",  "new_circle_piece");
    }
    // 8. 图形 (Right)
    {
        auto* b = createBar(7, QStringLiteral("图形"), "CatiaBar_Geometry", "catia_tb_7", Qt::RightToolBarArea, true);
        addToolBtn(b, "internal_line",     "internal_line",     ToolId::InternalLine);
        addToolBtn(b, "arc",               "arc_tool",          ToolId::ArcTool);
        addToolBtn(b, "internal_circle",   "internal_circle",   ToolId::InternalCircle);
        addToolBtn(b, "parallel_internal", "parallel_internal", ToolId::ParallelInternal);
        addToolBtn(b, "extend_internal",   "extend_internal",   ToolId::ExtendInternal);
    }
    // 9. 缝份 (Bottom)
    {
        auto* b = createBar(8, QStringLiteral("缝份"), "CatiaBar_Seam", "catia_tb_8", Qt::BottomToolBarArea, true);
        addToolBtn(b, "seam",             "seam_allowance",          ToolId::SeamAllowance);
        addActionBtn(b, "internal_seam",  "toggle_internal_seam_f5", "toggle_internal_seam_f5");
        addToolBtn(b, "remove_seam",      "remove_seam",             ToolId::RemoveSeam);
        addActionBtn(b, "toggle_sew_cut", "toggle_sew_cut_f5",       "toggle_sew_cut_f5");
        addActionBtn(b, "swap_sew_cut",   "swap_sew_cut",            "swap_sew_cut");
        addActionBtn(b, "show_seam",      "toggle_seam",             "toggle_seam");
    }
    // 10. 死褶及生褶 (Bottom)
    {
        auto* b = createBar(9, QStringLiteral("死褶及生褶"), "CatiaBar_DartPleat", "catia_tb_9", Qt::BottomToolBarArea, true);
        addToolBtn(b, "dart",       "dart_tool",    ToolId::DartTool);
        addToolBtn(b, "dart",       "close_dart",   ToolId::CloseDart);
        addToolBtn(b, "pleat",      "create_pleat", ToolId::CreatePleat);
        addToolBtn(b, "pleat",      "pleat_line",   ToolId::PleatLine);
        addToolBtn(b, "fullness",   "add_fullness", ToolId::AddFullness);
    }
    // 11. 对称半片 (Bottom)
    {
        auto* b = createBar(10, QStringLiteral("对称半片"), "CatiaBar_Symmetry", "catia_tb_10", Qt::BottomToolBarArea, true);
        addToolBtn(b, "half_fold",  "half_fold",        ToolId::HalfFold);
        addToolBtn(b, "unfold",     "half_unfold",      ToolId::HalfUnfold);
        addToolBtn(b, "half_fold",  "half_close",       ToolId::HalfClose);
        addToolBtn(b, "flip_h",     "mirror_internals", ToolId::MirrorInternals);
    }
    // 12. 基线 (Bottom)
    {
        auto* b = createBar(11, QStringLiteral("基线"), "CatiaBar_Grainline", "catia_tb_11", Qt::BottomToolBarArea, true);
        addActionBtn(b, "reset_grain",    "reset_grain",        "reset_grain");
        addToolBtn(b, "grainline",        "grainline",          ToolId::Grainline);
        addActionBtn(b, "align_grain",    "align_grain",        "align_grain");
        addActionBtn(b, "vertical_grain", "vertical_grainline", "vertical_grainline");
    }

    setActiveTool(ToolId::Select);
}

QToolBar* CatiaToolbarManager::createBar(int idx, const QString& title, const QString& objName,
                                         const QString& helpId, Qt::ToolBarArea defaultArea, bool initiallyVisible) {
    Q_UNUSED(idx);
    auto* bar = new QToolBar(title, win_);
    bar->setObjectName(objName);
    bar->setProperty("catiaBar", true);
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
    titles_.push_back(title);
    return bar;
}

void CatiaToolbarManager::addToolBtn(QToolBar* bar, const QString& icon, const QString& helpId, ToolId id) {
    auto* b = new QToolButton(bar);
    b->setIcon(FluentTheme::makeSvgIcon(icon, dark_ ? "#E6EAF0" : "#323130", 18));
    b->setIconSize(QSize(18, 18));
    b->setCheckable(true);
    b->setProperty("catiaBtn", true);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    connect(b, &QToolButton::clicked, this, [this, id]() { emit toolSelected(id); });
    bar->addWidget(b);
    buttons_.push_back({b, icon, static_cast<int>(id), QString()});
    toolBtnMap_[static_cast<int>(id)].push_back(b);
}

void CatiaToolbarManager::addActionBtn(QToolBar* bar, const QString& icon, const QString& helpId, const QString& actId) {
    auto* b = new QToolButton(bar);
    b->setIcon(FluentTheme::makeSvgIcon(icon, dark_ ? "#E6EAF0" : "#323130", 18));
    b->setIconSize(QSize(18, 18));
    b->setProperty("catiaBtn", true);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    connect(b, &QToolButton::clicked, this, [this, actId]() { emit actionTriggered(actId); });
    bar->addWidget(b);
    buttons_.push_back({b, icon, -1, actId});
}

void CatiaToolbarManager::setActiveTool(ToolId id) {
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

void CatiaToolbarManager::setDarkTheme(bool dark) {
    dark_ = dark;
    const QString col = dark ? "#E6EAF0" : "#323130";
    for (auto& e : buttons_) {
        e.btn->setIcon(FluentTheme::makeSvgIcon(e.iconName, col, 18));
    }
}

void CatiaToolbarManager::resetLayout() {
    for (size_t i = 0; i < toolbars_.size(); ++i) {
        auto* bar = toolbars_[i];
        win_->removeToolBar(bar);
        win_->addToolBar(defaultAreas_[i], bar);
        bar->setVisible(defaultVisible_[i]);
    }
}

void CatiaToolbarManager::saveLayout() {
    QSettings s("PatternStudio", "PDS");
    s.setValue("catia/windowState", win_->saveState(1));
}

void CatiaToolbarManager::restoreLayout() {
    QSettings s("PatternStudio", "PDS");
    const QByteArray st = s.value("catia/windowState").toByteArray();
    if (!st.isEmpty()) {
        win_->restoreState(st, 1);
    }
}

void CatiaToolbarManager::populateVisibilityMenu(QMenu* menu) {
    if (!menu) return;
    menu->clear();
    std::vector<std::pair<QAction*, QToolBar*>> pairs;
    pairs.reserve(toolbars_.size());
    for (size_t i = 0; i < toolbars_.size(); ++i) {
        auto* bar = toolbars_[i];
        auto* act = menu->addAction(titles_[static_cast<int>(i)]);
        act->setCheckable(true);
        act->setChecked(!bar->isHidden());
        connect(act, &QAction::toggled, bar, &QToolBar::setVisible);
        pairs.push_back({act, bar});
    }
    connect(menu, &QMenu::aboutToShow, menu, [pairs]() {
        for (const auto& [act, bar] : pairs) {
            if (!act || !bar) continue;
            act->blockSignals(true);
            act->setChecked(!bar->isHidden());
            act->blockSignals(false);
        }
    });
    menu->addSeparator();
    auto* rst = menu->addAction(QStringLiteral("恢复默认环绕布局"));
    connect(rst, &QAction::triggered, this, &CatiaToolbarManager::resetLayout);
}

} // namespace pds::ui
