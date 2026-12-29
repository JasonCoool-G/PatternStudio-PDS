#include "pds_ui/classic_docks.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/pds_icons.hpp"
#include "pds_geo/geo_constraints.hpp"
#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_workspace.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStyle>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace pds::ui {

using pds::geo::CompareLengthGroup;
using pds::geo::EntityId;
using pds::geo::FilterFlag;
using pds::geo::PomKind;
using pds::geo::PomMeasurementItem;
using pds::geo::SegmentTarget;
using pds::guide::RichTooltipManager;
using pds::tools::ToolId;

namespace {

double pieceCutAreaMm2(const pds::geo::Piece& pc) {
    if (pc.cachedSeamOutline.size() >= 3) {
        double a = 0.0;
        const size_t n = pc.cachedSeamOutline.size();
        for (size_t i = 0; i < n; ++i) {
            const auto& p1 = pc.cachedSeamOutline[i];
            const auto& p2 = pc.cachedSeamOutline[(i + 1) % n];
            a += p1.x * p2.y - p2.x * p1.y;
        }
        return std::abs(a) * 0.5;
    }
    return pds::geo::pieceNetAreaMm2(pc);
}

QToolButton* makePanelActionBtn(const QString& text, const QString& iconId, const QString& helpId,
                                bool dark, QWidget* parent) {
    auto* b = new QToolButton(parent);
    b->setText(text);
    if (!iconId.isEmpty()) {
        b->setIcon(PdsIconRegistry::icon(iconId, dark, 15));
        b->setIconSize(QSize(15, 15));
        b->setToolButtonStyle(text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    }
    b->setAutoRaise(false);
    b->setProperty("dockActionBtn", true);
    b->setCursor(Qt::PointingHandCursor);
    b->setFixedHeight(26);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    return b;
}

void attachTooltipsToImplicitButtons(QWidget* root, const std::string& helpId) {
    if (!root) return;
    for (auto* btn : root->findChildren<QAbstractButton*>()) {
        if (!btn) continue;
        if (btn->property("pdsHelpId").toString().trimmed().isEmpty() &&
            btn->toolTip().trimmed().isEmpty()) {
            RichTooltipManager::instance().attach(btn, helpId);
        }
    }
}

} // namespace

// ============================================================================
// FlyoutToolButton
// ============================================================================
FlyoutToolButton::FlyoutToolButton(const std::vector<FlyoutToolItem>& items,
                                   bool darkTheme,
                                   QWidget* parent)
    : QToolButton(parent), items_(items), dark_(darkTheme) {
    setProperty("toolboxItemBtn", true);
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setIconSize(QSize(17, 17));
    setFixedHeight(28);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);

    holdTimer_.setSingleShot(true);
    holdTimer_.setInterval(260);
    connect(&holdTimer_, &QTimer::timeout, this, [this]() {
        if (items_.size() > 1) {
            longPressTriggered_ = true;
            showFlyoutPopup();
        }
    });

    applyActiveItemVisuals();
}

void FlyoutToolButton::setActiveIndex(int idx) {
    if (idx < 0 || idx >= static_cast<int>(items_.size())) return;
    activeIdx_ = idx;
    applyActiveItemVisuals();
}

bool FlyoutToolButton::selectToolIfPresent(int toolId) {
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (items_[static_cast<size_t>(i)].toolId == toolId) {
            setActiveIndex(i);
            blockSignals(true);
            setChecked(true);
            blockSignals(false);
            return true;
        }
    }
    if (isCheckable()) {
        blockSignals(true);
        setChecked(false);
        blockSignals(false);
    }
    return false;
}

bool FlyoutToolButton::matchesSearch(const QString& query) const {
    if (query.isEmpty()) return true;
    for (const auto& it : items_) {
        if (it.label.contains(query, Qt::CaseInsensitive) ||
            it.shortcut.contains(query, Qt::CaseInsensitive) ||
            it.helpId.contains(query, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

void FlyoutToolButton::setDarkTheme(bool dark) {
    dark_ = dark;
    applyActiveItemVisuals();
    update();
}

void FlyoutToolButton::applyActiveItemVisuals() {
    if (items_.empty()) return;
    const auto& cur = items_[static_cast<size_t>(std::clamp(activeIdx_, 0, static_cast<int>(items_.size()) - 1))];
    setText(cur.label);
    setIcon(PdsIconRegistry::icon(cur.iconId, dark_, 17));
    setCheckable(cur.toolId >= 0);
    RichTooltipManager::instance().attach(this, cur.helpId.toStdString());
}

void FlyoutToolButton::triggerActiveItem() {
    if (items_.empty()) return;
    const auto& cur = items_[static_cast<size_t>(activeIdx_)];
    if (cur.toolId >= 0) {
        emit toolSelected(static_cast<ToolId>(cur.toolId));
    } else if (!cur.actionId.isEmpty()) {
        emit actionTriggered(cur.actionId);
    }
}

void FlyoutToolButton::paintEvent(QPaintEvent* event) {
    QToolButton::paintEvent(event);
    if (items_.size() <= 1) return;

    // Crisp bottom-right flyout indicator triangle
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal x = width() - 4.0;
    const qreal y = height() - 4.0;
    QPolygonF tri;
    tri << QPointF(x, y) << QPointF(x - 6.0, y) << QPointF(x, y - 6.0);
    p.setPen(Qt::NoPen);
    p.setBrush(isChecked()
        ? QColor("#3AA0FF")
        : (dark_ ? QColor("#8D9BAE") : QColor("#64748B")));
    p.drawPolygon(tri);
}

void FlyoutToolButton::mousePressEvent(QMouseEvent* event) {
    longPressTriggered_ = false;
    if (items_.size() > 1) {
        if (event->button() == Qt::RightButton) {
            showFlyoutPopup();
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton) {
            // Direct click in bottom-right 14x14 triangle hotspot opens flyout immediately
            if (event->position().x() >= width() - 15 && event->position().y() >= height() - 15) {
                showFlyoutPopup();
                event->accept();
                return;
            }
            holdTimer_.start();
        }
    }
    QToolButton::mousePressEvent(event);
}

void FlyoutToolButton::mouseReleaseEvent(QMouseEvent* event) {
    holdTimer_.stop();
    if (longPressTriggered_) {
        longPressTriggered_ = false;
        setDown(false);
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
        setDown(false);
        triggerActiveItem();
        event->accept();
        return;
    }
    QToolButton::mouseReleaseEvent(event);
}

void FlyoutToolButton::showFlyoutPopup() {
    if (items_.size() <= 1) return;
    if (popup_) {
        popup_->close();
        popup_->deleteLater();
        popup_ = nullptr;
    }

    popup_ = new QFrame(this, Qt::Popup | Qt::FramelessWindowHint);
    popup_->setObjectName("FlyoutPopupFrame");
    popup_->setStyleSheet(dark_
        ? QStringLiteral(
            "#FlyoutPopupFrame { background-color: #212731; border: 1px solid #4A5A70; border-radius: 8px; }"
            "QToolButton { background: transparent; border: 1px solid transparent; border-radius: 6px;"
            "  color: #E6EAF0; padding: 4px 10px; text-align: left; font-size: 11.5px; }"
            "QToolButton:hover { background: #2D394A; border-color: #3AA0FF; color: #FFFFFF; }"
            "QToolButton[activeFlyout=\"true\"] { background: #1E3A5F; border-color: #3AA0FF; font-weight: 600; }")
        : QStringLiteral(
            "#FlyoutPopupFrame { background-color: #FFFFFF; border: 1px solid #B8C4D4; border-radius: 8px; }"
            "QToolButton { background: transparent; border: 1px solid transparent; border-radius: 6px;"
            "  color: #1E242B; padding: 4px 10px; text-align: left; font-size: 11.5px; }"
            "QToolButton:hover { background: #E8F2FC; border-color: #0F6CBD; color: #0A4D86; }"
            "QToolButton[activeFlyout=\"true\"] { background: #D7EBFA; border-color: #0F6CBD; font-weight: 600; }"));

    auto* vl = new QVBoxLayout(popup_);
    vl->setContentsMargins(5, 5, 5, 5);
    vl->setSpacing(3);

    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const auto& it = items_[static_cast<size_t>(i)];
        auto* btn = new QToolButton(popup_);
        const QString text = it.shortcut.isEmpty()
            ? it.label
            : QStringLiteral("%1   [%2]").arg(it.label, it.shortcut);
        btn->setText(text);
        btn->setIcon(PdsIconRegistry::icon(it.iconId, dark_, 17));
        btn->setIconSize(QSize(17, 17));
        btn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setFixedHeight(28);
        btn->setProperty("activeFlyout", i == activeIdx_);
        btn->setCursor(Qt::PointingHandCursor);
        RichTooltipManager::instance().attach(btn, it.helpId.toStdString());

        connect(btn, &QToolButton::clicked, this, [this, i]() {
            if (popup_) popup_->close();
            setActiveIndex(i);
            triggerActiveItem();
        });
        vl->addWidget(btn);
    }

    popup_->adjustSize();
    const QPoint pos = mapToGlobal(QPoint(width() + 2, 0));
    popup_->move(pos);
    popup_->show();
}

// ============================================================================
// 1. ClassicToolboxDock (Shortcut '3')
// ============================================================================
ClassicToolboxDock::ClassicToolboxDock(QWidget* parent) : QWidget(parent) {
    setObjectName("ClassicToolboxDock");
    setAttribute(Qt::WA_StyledBackground, true);
    setMinimumWidth(210);
    setMaximumWidth(285);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    // Search + expand/collapse controls
    auto* topBar = new QHBoxLayout();
    topBar->setSpacing(4);
    searchEdit_ = new QLineEdit(this);
    searchEdit_->setObjectName("ToolboxSearchEdit");
    searchEdit_->setPlaceholderText(QStringLiteral("搜索工具或快捷键..."));
    searchEdit_->setClearButtonEnabled(true);
    searchEdit_->setFixedHeight(26);
    RichTooltipManager::instance().attach(searchEdit_, "panel_toolbox");
    connect(searchEdit_, &QLineEdit::textChanged, this, &ClassicToolboxDock::applyFilter);
    topBar->addWidget(searchEdit_, 1);

    expandAllBtn_ = makePanelActionBtn(QString(), "fit_all", "panel_toolbox", dark_, this);
    expandAllBtn_->setText(QStringLiteral("+"));
    expandAllBtn_->setFixedSize(24, 26);
    connect(expandAllBtn_, &QToolButton::clicked, this, [this]() {
        QList<int> all;
        for (int i = 0; i < static_cast<int>(sections_.size()); ++i) all.append(i);
        setCategoriesExpanded(all);
    });
    topBar->addWidget(expandAllBtn_);

    collapseAllBtn_ = makePanelActionBtn(QString(), "delete", "panel_toolbox", dark_, this);
    collapseAllBtn_->setText(QStringLiteral("-"));
    collapseAllBtn_->setFixedSize(24, 26);
    connect(collapseAllBtn_, &QToolButton::clicked, this, [this]() {
        setCategoriesExpanded({});
    });
    topBar->addWidget(collapseAllBtn_);
    root->addLayout(topBar);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* host = new QWidget(scroll);
    auto* hl = new QVBoxLayout(host);
    hl->setContentsMargins(0, 0, 2, 4);
    hl->setSpacing(4);

    auto T = [](const QString& lbl, const QString& ico, const QString& help, const QString& key, ToolId id) {
        return FlyoutToolItem{lbl, ico, help, key, static_cast<int>(id), QString()};
    };
    auto A = [](const QString& lbl, const QString& ico, const QString& help, const QString& key, const QString& act) {
        return FlyoutToolItem{lbl, ico, help, key, -1, act};
    };

    // 12 Accordion Categories matching Optitex PDS 19 2D workflow
    addCategory(QStringLiteral("我的喜爱工具"), "toolbox_favorites", true, {
        {T(QStringLiteral("选择工具"), "select", "select", "Z", ToolId::Select),
         T(QStringLiteral("选择线段"), "select_seg", "select_segment", "", ToolId::SelectSegment),
         T(QStringLiteral("选择内部"), "select_internal", "select_internal", "Shift+I", ToolId::SelectInternal)},
        {T(QStringLiteral("移动单点"), "move_point", "move_point", "M", ToolId::MovePoint),
         T(QStringLiteral("框选多点"), "multi_move", "multi_move", "Q", ToolId::MultiMove)},
        {T(QStringLiteral("加点"), "add_point", "add_point", "O", ToolId::AddPoint)},
        {T(QStringLiteral("加改缝份"), "seam", "seam_allowance", "S", ToolId::SeamAllowance)},
        {T(QStringLiteral("省道工具"), "dart", "dart_tool", "Ctrl+Alt+D", ToolId::DartTool)},
        {T(QStringLiteral("内部草图"), "internal_line", "internal_line", "D", ToolId::InternalLine)}
    }, hl);

    addCategory(QStringLiteral("一般工具"), "toolbox_general", false, {
        {A(QStringLiteral("撤销"), "undo", "edit_undo", "Ctrl+Z", "edit_undo")},
        {A(QStringLiteral("重做"), "redo", "edit_redo", "Ctrl+Y", "edit_redo")},
        {A(QStringLiteral("复制裁片"), "copy", "edit_copy", "Ctrl+C", "edit_copy")},
        {A(QStringLiteral("粘贴裁片"), "paste", "edit_paste", "Ctrl+V", "edit_paste")},
        {T(QStringLiteral("删除对象"), "delete", "delete_entity", "Del", ToolId::DeleteEntity)},
        {T(QStringLiteral("内部文字"), "text", "text_tool", "T", ToolId::TextTool)},
        {A(QStringLiteral("按排工作区"), "arrange", "arrange_workspace", "Ctrl+K", "arrange_workspace")},
        {A(QStringLiteral("另存新纸样"), "library_save_new", "lib_save_new", "", "lib_save_new")}
    }, hl);

    addCategory(QStringLiteral("输入与转换"), "toolbox_input", false, {
        {A(QStringLiteral("导入 DXF"), "import_dxf", "file_import_dxf", "", "file_import_dxf")},
        {A(QStringLiteral("导出 DXF"), "export_dxf", "export_dxf", "", "export_dxf")},
        {A(QStringLiteral("导出 PDF"), "export_pdf", "export_pdf", "", "export_pdf"),
         A(QStringLiteral("导出 SVG"), "export_svg", "export_svg", "", "export_svg"),
         A(QStringLiteral("导出 CSV"), "export_csv", "export_csv", "", "export_csv")},
        {T(QStringLiteral("内部转缝份"), "internal_seam", "convert_internal_to_seam", "", ToolId::ConvertInternalToSeam)},
        {A(QStringLiteral("交换净毛"), "swap_sew_cut", "swap_sew_cut", "Shift+F5", "swap_sew_cut")},
        {A(QStringLiteral("批处理运行"), "batch_run", "open_batch_runner", "", "open_batch_runner")}
    }, hl);

    addCategory(QStringLiteral("点 · 剪口 · 钮位"), "toolbox_points", true, {
        {T(QStringLiteral("线上加点"), "add_point", "add_point", "O", ToolId::AddPoint),
         T(QStringLiteral("弧线切换"), "toggle_curve", "toggle_curve", "Shift+O", ToolId::ToggleCurve)},
        {T(QStringLiteral("转角圆角"), "round_corner", "round_corner", "Ctrl+R", ToolId::RoundCorner),
         T(QStringLiteral("切角倒角"), "chamfer", "chamfer_corner", "", ToolId::ChamferCorner)},
        {T(QStringLiteral("加刀口"), "notch", "add_notch", "N", ToolId::AddNotch),
         T(QStringLiteral("点上刀口"), "notch_point", "add_notch_on_point", "Shift+N", ToolId::AddNotchOnPoint),
         T(QStringLiteral("沿线均布刀口"), "notch_along", "notch_along_seg", "Ctrl+Shift+N", ToolId::NotchAlongSeg)},
        {T(QStringLiteral("钻孔/钮位"), "drill", "drill_hole", "Ctrl+Alt+B", ToolId::DrillHole),
         T(QStringLiteral("沿线均布钮位"), "button_along", "button_along_seg", "", ToolId::ButtonAlongSeg)},
        {A(QStringLiteral("清除多余点"), "cleanup", "cleanup_points", "Ctrl+Q", "cleanup_points")},
        {A(QStringLiteral("剪口设置"), "notch", "notch_settings", "", "notch_settings")}
    }, hl);

    addCategory(QStringLiteral("移动与变形"), "toolbox_move", false, {
        {T(QStringLiteral("移动单点"), "move_point", "move_point", "M", ToolId::MovePoint),
         T(QStringLiteral("框选多点"), "multi_move", "multi_move", "Q", ToolId::MultiMove),
         T(QStringLiteral("沿线滑动"), "slide_point", "slide_point", "Shift+M", ToolId::SlidePoint)},
        {T(QStringLiteral("比例移动"), "move_prop", "move_proportional", "Ctrl+M", ToolId::MoveProportional),
         T(QStringLiteral("平行移动"), "move_parallel", "move_parallel", "Ctrl+Shift+M", ToolId::MoveParallel),
         T(QStringLiteral("子段移动"), "subsegment", "subsegment_move", "", ToolId::SubsegmentMove)},
        {T(QStringLiteral("对齐点"), "align_points", "align_points", "G", ToolId::AlignPoints),
         T(QStringLiteral("沿线对齐"), "align_line", "align_by_line", "Shift+G", ToolId::AlignByLine)},
        {A(QStringLiteral("缩水率缩放"), "scale_piece", "scale_piece", "", "scale_piece_dlg")}
    }, hl);

    addCategory(QStringLiteral("旋转与翻转"), "toolbox_rotate", false, {
        {T(QStringLiteral("自由旋转"), "rotate", "rotate_piece", "R", ToolId::RotatePiece)},
        {A(QStringLiteral("水平翻转"), "flip_h", "flip_h", "", "flip_h")},
        {A(QStringLiteral("垂直翻转"), "flip_v", "flip_v", "", "flip_v")},
        {A(QStringLiteral("复原位置"), "restore_pos", "restore_piece_pos", "Ctrl+Alt+R", "restore_piece_pos")}
    }, hl);

    addCategory(QStringLiteral("建立与裁剪"), "toolbox_build_cut", false, {
        {T(QStringLiteral("剪开裁片"), "cut", "cut_piece", "C", ToolId::CutPiece),
         T(QStringLiteral("沿线剪开"), "cut_internal", "cut_by_internal", "Ctrl+Shift+C", ToolId::CutByInternal)},
        {T(QStringLiteral("合并裁片"), "join", "join_pieces", "J", ToolId::JoinPieces)},
        {T(QStringLiteral("描绘建片"), "trace_piece", "trace_piece", "Ctrl+B", ToolId::TracePiece),
         T(QStringLiteral("构片工具"), "build_piece", "build_piece", "B", ToolId::BuildPiece)},
        {T(QStringLiteral("纸样对折"), "fold_piece", "fold_piece", "Alt+F", ToolId::FoldPiece)},
        {A(QStringLiteral("矩形裁片"), "rect_piece", "new_rect_piece", "", "new_rect_piece"),
         A(QStringLiteral("圆形裁片"), "circle_piece", "new_circle_piece", "", "new_circle_piece"),
         A(QStringLiteral("多边形片"), "polygon_piece", "new_polygon_piece", "", "new_polygon_piece"),
         A(QStringLiteral("扇形裁片"), "sector_piece", "new_sector_piece", "", "new_sector_piece"),
         A(QStringLiteral("弧形腰带"), "arc_piece", "new_arc_piece", "", "new_arc_piece"),
         A(QStringLiteral("螺旋裁片"), "spiral_piece", "new_spiral_piece", "", "new_spiral_piece"),
         A(QStringLiteral("插角片"), "gusset", "gusset_tool", "", "gusset_tool")}
    }, hl);

    addCategory(QStringLiteral("内部图形"), "toolbox_geometry", false, {
        {T(QStringLiteral("内部草图线"), "internal_line", "internal_line", "D", ToolId::InternalLine)},
        {T(QStringLiteral("平行内部线"), "parallel_internal", "parallel_internal", "P", ToolId::ParallelInternal)},
        {T(QStringLiteral("延伸内部线"), "extend_internal", "extend_internal", "E", ToolId::ExtendInternal),
         T(QStringLiteral("修剪内部线"), "trim_internal", "trim_internal", "Shift+E", ToolId::TrimInternal)},
        {T(QStringLiteral("内部圆/孔"), "internal_circle", "internal_circle", "Ctrl+Alt+C", ToolId::InternalCircle),
         T(QStringLiteral("三点绘弧"), "arc", "arc_tool", "A", ToolId::ArcTool)}
    }, hl);

    addCategory(QStringLiteral("缝份与缝角"), "toolbox_seam", true, {
        {T(QStringLiteral("加改缝份"), "seam", "seam_allowance", "S", ToolId::SeamAllowance),
         A(QStringLiteral("基本缝份"), "seam", "basic_seam_dlg", "", "basic_seam_dlg")},
        {A(QStringLiteral("13种缝角"), "seam_corner", "seam_corner", "Alt+S", "seam_corner_dlg"),
         T(QStringLiteral("缝角点选"), "seam_corner", "seam_corner", "Alt+S", ToolId::SeamCornerTool)},
        {T(QStringLiteral("匹配缝份"), "match_seam", "match_seam", "", ToolId::MatchSeam)},
        {A(QStringLiteral("F5 内外缝"), "toggle_sew_cut", "toggle_sew_cut_f5", "F5", "toggle_sew_cut_f5"),
         A(QStringLiteral("内部 F5"), "internal_seam", "toggle_internal_seam_f5", "", "toggle_internal_seam_f5")},
        {T(QStringLiteral("移除缝份"), "remove_seam", "remove_seam", "Shift+S", ToolId::RemoveSeam)},
        {A(QStringLiteral("重算缝份"), "seam", "recalc_all_seams", "F6", "recalc_all_seams")}
    }, hl);

    addCategory(QStringLiteral("省道与褶皱"), "toolbox_dart_pleat", true, {
        {T(QStringLiteral("新建省道"), "dart", "dart_tool", "Ctrl+Alt+D", ToolId::DartTool),
         A(QStringLiteral("省道参数"), "dart", "dart_param_dlg", "", "dart_param_dlg"),
         T(QStringLiteral("枢轴转省"), "dart_pivot", "dart_pivot", "Shift+D", ToolId::DartPivot),
         T(QStringLiteral("批量多省"), "dart_multi", "dart_multi", "", ToolId::DartMulti),
         T(QStringLiteral("扇形展省"), "dart_fan", "dart_fan", "", ToolId::DartFan)},
        {T(QStringLiteral("开/闭省道"), "dart", "close_dart", "", ToolId::CloseDart)},
        {T(QStringLiteral("创建褶皱"), "pleat", "create_pleat", "L", ToolId::CreatePleat),
         A(QStringLiteral("褶皱参数"), "pleat_box", "pleat_param_dlg", "", "pleat_param_dlg"),
         T(QStringLiteral("生褶折线"), "pleat", "pleat_line", "Shift+L", ToolId::PleatLine),
         T(QStringLiteral("批量多褶"), "pleat_knife", "pleat_multi", "", ToolId::PleatMulti)},
        {T(QStringLiteral("开/闭褶皱"), "pleat_toggle", "pleat_toggle", "Alt+L", ToolId::PleatToggle)},
        {T(QStringLiteral("切展容位"), "fullness", "add_fullness", "", ToolId::AddFullness),
         A(QStringLiteral("双端容位"), "fullness", "fullness_param_dlg", "", "fullness_param_dlg")}
    }, hl);

    addCategory(QStringLiteral("对称半片与基线"), "toolbox_symmetry", false, {
        {T(QStringLiteral("对称半片"), "half_fold", "half_fold", "H", ToolId::HalfFold),
         T(QStringLiteral("展开全片"), "unfold", "half_unfold", "Shift+H", ToolId::HalfUnfold),
         A(QStringLiteral("关闭半片"), "half_fold", "half_close", "Ctrl+H", "half_close")},
        {T(QStringLiteral("镜像内部"), "flip_h", "mirror_internals", "", ToolId::MirrorInternals)},
        {T(QStringLiteral("布纹线"), "grainline", "grainline", "/", ToolId::Grainline),
         A(QStringLiteral("布纹摆正"), "align_grain", "align_grain", "", "align_grain"),
         A(QStringLiteral("垂直基线"), "vertical_grain", "vertical_grainline", "", "vertical_grainline")},
        {A(QStringLiteral("锁定纸样"), "lock_piece", "toggle_lock_piece", "F3", "toggle_lock_piece")}
    }, hl);

    addCategory(QStringLiteral("测量 · 步行 · 约束"), "toolbox_measure", true, {
        {T(QStringLiteral("距离测量"), "measure", "measure_distance", "Ctrl+D", ToolId::MeasureDistance),
         T(QStringLiteral("精确段长"), "segment_length", "segment_length", "", ToolId::SegmentLength)},
        {A(QStringLiteral("长度比对"), "compare", "panel_compare", "5", "panel_compare"),
         A(QStringLiteral("POM 尺寸表"), "pom_table", "panel_pom", "", "panel_pom")},
        {T(QStringLiteral("单段步行"), "walk", "walk_piece", "W", ToolId::WalkPiece),
         T(QStringLiteral("多段步行"), "walk_segments", "walk_segments", "Alt+Shift+W", ToolId::WalkSegments),
         A(QStringLiteral("步行选项"), "walk_dir", "walk_options_ctrl_w", "Ctrl+W", "walk_options_ctrl_w")},
        {T(QStringLiteral("痕迹线对比"), "track_line", "track_line", "Alt+T", ToolId::TrackLineTool)},
        {T(QStringLiteral("相等线段"), "equal_segments", "equal_segments", "Alt+E", ToolId::EqualSegments),
         T(QStringLiteral("点连接约束"), "point_connection", "point_connection", "Alt+C", ToolId::PointConnection),
         A(QStringLiteral("全局求解"), "constraint_panel", "solve_constraints", "", "solve_constraints")},
        {A(QStringLiteral("自动排料"), "nesting", "open_nesting", "", "open_nesting")}
    }, hl);

    hl->addStretch(1);
    scroll->setWidget(host);
    root->addWidget(scroll, 1);

    applyThemeStyle();
    setActiveTool(ToolId::Select);
    attachTooltipsToImplicitButtons(this, "panel_toolbox");
}

void ClassicToolboxDock::addCategory(const QString& title, const QString& helpId, bool expandedByDefault,
                                     const std::vector<std::vector<FlyoutToolItem>>& groups,
                                     QVBoxLayout* parentLayout) {
    Section sec;
    sec.title = title;
    sec.userExpanded = expandedByDefault;

    sec.header = new QToolButton(this);
    sec.header->setProperty("toolboxCatHeader", true);
    sec.header->setCheckable(true);
    sec.header->setChecked(expandedByDefault);
    sec.header->setText((expandedByDefault ? QStringLiteral("▾  ") : QStringLiteral("▸  ")) + title);
    sec.header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    sec.header->setFixedHeight(26);
    sec.header->setCursor(Qt::PointingHandCursor);
    RichTooltipManager::instance().attach(sec.header, helpId.toStdString());

    sec.body = new QWidget(this);
    sec.body->setVisible(expandedByDefault);
    auto* grid = new QGridLayout(sec.body);
    grid->setContentsMargins(2, 3, 2, 4);
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(4);

    int idx = 0;
    for (const auto& grp : groups) {
        auto* btn = new FlyoutToolButton(grp, dark_, sec.body);
        connect(btn, &FlyoutToolButton::toolSelected, this, &ClassicToolboxDock::toolSelected);
        connect(btn, &FlyoutToolButton::actionTriggered, this, &ClassicToolboxDock::actionTriggered);
        grid->addWidget(btn, idx / 2, idx % 2);
        sec.buttons.push_back(btn);
        allButtons_.push_back(btn);
        ++idx;
    }

    const int secIdx = static_cast<int>(sections_.size());
    connect(sec.header, &QToolButton::toggled, this, [this, secIdx](bool on) {
        auto& s = sections_[static_cast<size_t>(secIdx)];
        s.userExpanded = on;
        s.body->setVisible(on);
        s.header->setText((on ? QStringLiteral("▾  ") : QStringLiteral("▸  ")) + s.title);
    });

    parentLayout->addWidget(sec.header);
    parentLayout->addWidget(sec.body);
    sections_.push_back(std::move(sec));
}

void ClassicToolboxDock::setActiveTool(ToolId id) {
    const int target = static_cast<int>(id);
    for (auto* btn : allButtons_) {
        if (btn) btn->selectToolIfPresent(target);
    }
}

void ClassicToolboxDock::setDarkTheme(bool dark) {
    dark_ = dark;
    applyThemeStyle();
    for (auto* btn : allButtons_) {
        if (btn) btn->setDarkTheme(dark_);
    }
}

QStringList ClassicToolboxDock::categoryTitles() const {
    QStringList out;
    for (const auto& s : sections_) out.append(s.title);
    return out;
}

void ClassicToolboxDock::setCategoriesExpanded(const QList<int>& expandedIndices) {
    for (int i = 0; i < static_cast<int>(sections_.size()); ++i) {
        const bool on = expandedIndices.contains(i);
        auto& s = sections_[static_cast<size_t>(i)];
        s.userExpanded = on;
        s.header->blockSignals(true);
        s.header->setChecked(on);
        s.header->setText((on ? QStringLiteral("▾  ") : QStringLiteral("▸  ")) + s.title);
        s.header->blockSignals(false);
        s.body->setVisible(on);
    }
}

void ClassicToolboxDock::applyFilter(const QString& query) {
    const QString q = query.trimmed();
    for (auto& s : sections_) {
        int visibleCount = 0;
        for (auto* b : s.buttons) {
            const bool match = q.isEmpty() || b->matchesSearch(q) || s.title.contains(q, Qt::CaseInsensitive);
            b->setVisible(match);
            if (match) ++visibleCount;
        }
        const bool showSec = (visibleCount > 0);
        s.header->setVisible(showSec);
        if (!q.isEmpty()) {
            s.body->setVisible(showSec);
            s.header->setText((showSec ? QStringLiteral("▾  ") : QStringLiteral("▸  ")) + s.title);
        } else {
            s.body->setVisible(s.userExpanded);
            s.header->setText((s.userExpanded ? QStringLiteral("▾  ") : QStringLiteral("▸  ")) + s.title);
        }
    }
}

void ClassicToolboxDock::applyThemeStyle() {
    if (dark_) {
        setStyleSheet(QStringLiteral(
            "#ClassicToolboxDock { background-color: #1E242E; border-right: 1px solid #323C4A; }"
            "QToolButton[toolboxCatHeader=\"true\"] {"
            "  background-color: #252D3A; border: 1px solid #354052; border-radius: 6px;"
            "  color: #DCE6F2; font-weight: 600; font-size: 11.5px; text-align: left; padding-left: 8px;"
            "}"
            "QToolButton[toolboxCatHeader=\"true\"]:hover { background-color: #2D3747; border-color: #4A5A72; }"
            "QToolButton[toolboxCatHeader=\"true\"]:checked { color: #7CC4FF; border-color: #3AA0FF; }"
            "QToolButton[toolboxItemBtn=\"true\"] {"
            "  background-color: #222833; border: 1px solid #313B49; border-radius: 6px;"
            "  color: #E2E8F0; font-size: 11px; text-align: left; padding: 2px 6px;"
            "}"
            "QToolButton[toolboxItemBtn=\"true\"]:hover { background-color: #2C3545; border-color: #4E607A; color: #FFFFFF; }"
            "QToolButton[toolboxItemBtn=\"true\"]:checked { background-color: #1E3A5F; border-color: #3AA0FF; color: #FFFFFF; font-weight: 600; }"
        ));
    } else {
        setStyleSheet(QStringLiteral(
            "#ClassicToolboxDock { background-color: #F4F6F9; border-right: 1px solid #D4DCE6; }"
            "QToolButton[toolboxCatHeader=\"true\"] {"
            "  background-color: #E8EDF4; border: 1px solid #CDD6E2; border-radius: 6px;"
            "  color: #1E293B; font-weight: 600; font-size: 11.5px; text-align: left; padding-left: 8px;"
            "}"
            "QToolButton[toolboxCatHeader=\"true\"]:hover { background-color: #DCE5F2; border-color: #9FB3CC; }"
            "QToolButton[toolboxCatHeader=\"true\"]:checked { color: #0F6CBD; border-color: #0F6CBD; }"
            "QToolButton[toolboxItemBtn=\"true\"] {"
            "  background-color: #FFFFFF; border: 1px solid #D5DDE8; border-radius: 6px;"
            "  color: #1E293B; font-size: 11px; text-align: left; padding: 2px 6px;"
            "}"
            "QToolButton[toolboxItemBtn=\"true\"]:hover { background-color: #EBF4FD; border-color: #7BB7EC; color: #0A4D86; }"
            "QToolButton[toolboxItemBtn=\"true\"]:checked { background-color: #D4E8FA; border-color: #0F6CBD; color: #0A4D86; font-weight: 600; }"
        ));
    }
}

// ============================================================================
// 2. ViewSelectionPanel (Shortcut 'F10')
// ============================================================================
ViewSelectionPanel::ViewSelectionPanel(pds::tools::ToolManager& tools, QWidget* parent)
    : QWidget(parent), tools_(tools) {
    setObjectName("ViewSelectionPanel");
    setAttribute(Qt::WA_StyledBackground, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    auto* hdr = new QLabel(QStringLiteral("视图与选择特性矩阵 (F10)"), this);
    hdr->setStyleSheet("font-weight: 700; font-size: 12px;");
    root->addWidget(hdr);

    // Quick preset buttons
    auto* presetRow = new QHBoxLayout();
    presetRow->setSpacing(4);
    auto addPreset = [&](const QString& text, int pid, const QString& helpId) {
        auto* b = new QPushButton(text, this);
        b->setProperty("chip", true);
        b->setCursor(Qt::PointingHandCursor);
        RichTooltipManager::instance().attach(b, helpId.toStdString());
        connect(b, &QPushButton::clicked, this, [this, pid]() { applyPreset(pid); });
        presetRow->addWidget(b);
    };
    addPreset(QStringLiteral("全开"), 0, "panel_view_f10");
    addPreset(QStringLiteral("净样专编"), 1, "panel_view_f10");
    addPreset(QStringLiteral("仅选点"), 2, "panel_view_f10");
    addPreset(QStringLiteral("重置"), 3, "panel_view_f10");
    root->addLayout(presetRow);

    table_ = new QTableWidget(0, 3, this);
    table_->setHorizontalHeaderLabels({QStringLiteral("图元类别"), QStringLiteral("可见"), QStringLiteral("可选")});
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    table_->setColumnWidth(1, 52);
    table_->setColumnWidth(2, 52);
    table_->setSelectionMode(QAbstractItemView::NoSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);

    int r = 0;
    addMatrixRow(r++, QStringLiteral("裁片外轮廓 (净样)"), "panel_view_f10", &ViewVisibilityFlags::showBoundary,
                 FilterFlag::FilterPiece | FilterFlag::FilterSegment);
    addMatrixRow(r++, QStringLiteral("轮廓点 / 弧线点"), "panel_view_f10", &ViewVisibilityFlags::showBoundary,
                 FilterFlag::FilterPoint | FilterFlag::FilterCurvePoint | FilterFlag::FilterCornerPoint);
    addMatrixRow(r++, QStringLiteral("毛样缝份轮廓"), "toggle_seam", &ViewVisibilityFlags::showSeam, 0);
    addMatrixRow(r++, QStringLiteral("内部线段 / 闭合图形"), "panel_view_f10", &ViewVisibilityFlags::showInternals,
                 FilterFlag::FilterInternal | FilterFlag::FilterInternalPoint | FilterFlag::FilterInternalClosed);
    addMatrixRow(r++, QStringLiteral("剪口 / 刀口"), "add_notch", &ViewVisibilityFlags::showNotches, FilterFlag::FilterNotch);
    addMatrixRow(r++, QStringLiteral("钻孔 / 钮位"), "drill_hole", &ViewVisibilityFlags::showDrills, FilterFlag::FilterDrillHole);
    addMatrixRow(r++, QStringLiteral("省道与省帽"), "dart_tool", &ViewVisibilityFlags::showDarts, FilterFlag::FilterDart);
    addMatrixRow(r++, QStringLiteral("褶皱与折痕"), "create_pleat", &ViewVisibilityFlags::showPleats, 0);
    addMatrixRow(r++, QStringLiteral("布纹线 / 基线"), "grainline", &ViewVisibilityFlags::showGrainline, FilterFlag::FilterGrainline);
    addMatrixRow(r++, QStringLiteral("裁片文字标注"), "text_tool", &ViewVisibilityFlags::showTexts, FilterFlag::FilterText);
    addMatrixRow(r++, QStringLiteral("痕迹线对照虚影"), "track_line", &ViewVisibilityFlags::showTrackLines, 0);
    addMatrixRow(r++, QStringLiteral("跨片参数约束标识"), "panel_constraints", &ViewVisibilityFlags::showConstraints, 0);
    addMatrixRow(r++, QStringLiteral("轮廓点编号"), "panel_view_f10", &ViewVisibilityFlags::showPointNumbers, 0);
    addMatrixRow(r++, QStringLiteral("实时线段长度"), "toggle_lengths", &ViewVisibilityFlags::showSegmentLengths, 0);
    addMatrixRow(r++, QStringLiteral("画布辅助线"), "panel_view_f10", &ViewVisibilityFlags::showGuidelines, 0);
    addMatrixRow(r++, QStringLiteral("画布坐标网格"), "panel_view_f10", &ViewVisibilityFlags::showGrid, 0);

    root->addWidget(table_, 1);
    syncFromToolsFilter();
    applyThemeStyle();
    attachTooltipsToImplicitButtons(this, "panel_view_f10");
}

void ViewSelectionPanel::addMatrixRow(int rowIdx, const QString& label, const QString& helpId,
                                      bool ViewVisibilityFlags::* visMember, uint32_t filterMask) {
    table_->insertRow(rowIdx);
    table_->setRowHeight(rowIdx, 26);

    auto* lblItem = new QTableWidgetItem(label);
    table_->setItem(rowIdx, 0, lblItem);

    auto makeCenteredCheck = [&](bool initial, bool enabled, const QString& tipSuffix) -> QCheckBox* {
        auto* wrap = new QWidget(table_);
        auto* hl = new QHBoxLayout(wrap);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setAlignment(Qt::AlignCenter);
        auto* chk = new QCheckBox(wrap);
        chk->setChecked(initial);
        chk->setEnabled(enabled);
        RichTooltipManager::instance().attach(chk, helpId.toStdString());
        if (!tipSuffix.isEmpty()) {
            chk->setToolTip(label + QStringLiteral(" — ") + tipSuffix);
        }
        hl->addWidget(chk);
        return chk;
    };

    QCheckBox* visChk = makeCenteredCheck(visMember ? (flags_.*visMember) : true, visMember != nullptr, QStringLiteral("显示开关"));
    table_->setCellWidget(rowIdx, 1, visChk->parentWidget());

    QCheckBox* selChk = makeCenteredCheck(filterMask != 0 && ((tools_.filter().mask() & filterMask) != 0),
                                          filterMask != 0, QStringLiteral("可选锁定开关"));
    table_->setCellWidget(rowIdx, 2, selChk->parentWidget());

    RowBinding rb{label, visChk, selChk, filterMask, visMember};
    rows_.push_back(rb);

    if (visMember) {
        connect(visChk, &QCheckBox::toggled, this, [this, visMember](bool on) {
            if (updating_) return;
            flags_.*visMember = on;
            // Sync duplicate rows pointing to same flag (e.g. boundary/points)
            updating_ = true;
            for (const auto& r : rows_) {
                if (r.visMember == visMember && r.visCheck) r.visCheck->setChecked(on);
            }
            updating_ = false;
            emit visibilityChanged(flags_);
        });
    }
    if (filterMask != 0) {
        connect(selChk, &QCheckBox::toggled, this, [this, filterMask](bool on) {
            if (updating_) return;
            uint32_t m = tools_.filter().mask();
            if (on) m |= filterMask;
            else m &= ~filterMask;
            tools_.filter().setMask(m);
            emit filterChanged();
        });
    }
}

void ViewSelectionPanel::setVisibilityFlags(const ViewVisibilityFlags& flags) {
    flags_ = flags;
    updating_ = true;
    for (const auto& r : rows_) {
        if (r.visMember && r.visCheck) {
            r.visCheck->setChecked(flags_.*(r.visMember));
        }
    }
    updating_ = false;
}

void ViewSelectionPanel::syncFromToolsFilter() {
    updating_ = true;
    const uint32_t m = tools_.filter().mask();
    for (const auto& r : rows_) {
        if (r.filterMask != 0 && r.selCheck) {
            r.selCheck->setChecked((m & r.filterMask) != 0);
        }
    }
    updating_ = false;
}

void ViewSelectionPanel::applyPreset(int presetId) {
    if (presetId == 0) {
        flags_ = ViewVisibilityFlags{};
        flags_.showPointNumbers = true;
        flags_.showSegmentLengths = true;
        tools_.filter().setMask(pds::geo::FilterAll);
    } else if (presetId == 1) {
        // 净样专编：保留全部可见，但锁定刀口/钻孔/文字/布纹防误拽
        flags_ = ViewVisibilityFlags{};
        tools_.filter().setMask(FilterFlag::FilterPiece | FilterFlag::FilterSegment |
                                FilterFlag::FilterPoint | FilterFlag::FilterCurvePoint |
                                FilterFlag::FilterCornerPoint);
    } else if (presetId == 2) {
        tools_.filter().setMask(FilterFlag::FilterPoint | FilterFlag::FilterCurvePoint |
                                FilterFlag::FilterCornerPoint | FilterFlag::FilterInternalPoint);
    } else {
        flags_ = ViewVisibilityFlags{};
        tools_.filter().setMask(pds::geo::FilterAll);
    }
    setVisibilityFlags(flags_);
    syncFromToolsFilter();
    emit visibilityChanged(flags_);
    emit filterChanged();
}

void ViewSelectionPanel::setDarkTheme(bool dark) {
    dark_ = dark;
    applyThemeStyle();
}

void ViewSelectionPanel::applyThemeStyle() {
    if (dark_) {
        setStyleSheet(QStringLiteral("#ViewSelectionPanel { background-color: #1E242E; }"));
    } else {
        setStyleSheet(QStringLiteral("#ViewSelectionPanel { background-color: #F6F8FB; }"));
    }
}

// ============================================================================
// 3. CompareLengthPanel (Shortcut '5')
// ============================================================================
CompareLengthPanel::CompareLengthPanel(pds::history::HistoryManager& history,
                                       pds::tools::ToolManager& tools,
                                       QWidget* parent)
    : QWidget(parent), history_(history), tools_(tools) {
    setObjectName("CompareLengthPanel");
    setAttribute(Qt::WA_StyledBackground, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 6, 8, 6);
    root->setSpacing(6);

    // Top Action Bar
    auto* topBar = new QHBoxLayout();
    topBar->setSpacing(5);

    groupCombo_ = new QComboBox(this);
    groupCombo_->setMinimumWidth(120);
    RichTooltipManager::instance().attach(groupCombo_, "panel_compare");
    connect(groupCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (updating_ || idx < 0) return;
        activeGroupId_ = groupCombo_->itemData(idx).toULongLong();
        refreshDetailLists();
    });
    topBar->addWidget(groupCombo_);

    newGroupBtn_ = makePanelActionBtn(QStringLiteral("新建组"), "add_point", "panel_compare", dark_, this);
    connect(newGroupBtn_, &QToolButton::clicked, this, &CompareLengthPanel::createNewGroup);
    topBar->addWidget(newGroupBtn_);

    addPlusBtn_ = makePanelActionBtn(QStringLiteral("+ 加入正组"), "compare", "panel_compare", dark_, this);
    connect(addPlusBtn_, &QToolButton::clicked, this, [this]() { addCurrentSelectionToGroup(true); });
    topBar->addWidget(addPlusBtn_);

    addMinusBtn_ = makePanelActionBtn(QStringLiteral("- 加入负组"), "compare", "panel_compare", dark_, this);
    connect(addMinusBtn_, &QToolButton::clicked, this, [this]() { addCurrentSelectionToGroup(false); });
    topBar->addWidget(addMinusBtn_);

    clearBtn_ = makePanelActionBtn(QStringLiteral("清空组"), "cleanup", "panel_compare", dark_, this);
    connect(clearBtn_, &QToolButton::clicked, this, &CompareLengthPanel::clearCurrentGroup);
    topBar->addWidget(clearBtn_);

    delGroupBtn_ = makePanelActionBtn(QStringLiteral("删除组"), "delete", "panel_compare", dark_, this);
    connect(delGroupBtn_, &QToolButton::clicked, this, &CompareLengthPanel::deleteCurrentGroup);
    topBar->addWidget(delGroupBtn_);

    useSewCheck_ = new QCheckBox(QStringLiteral("按净样线"), this);
    useSewCheck_->setChecked(true);
    RichTooltipManager::instance().attach(useSewCheck_, "panel_compare");
    connect(useSewCheck_, &QCheckBox::toggled, this, [this](bool on) {
        if (updating_) return;
        const EntityId gid = activeGroupId_;
        if (history_.executeMutation("compare_mode", "切换比对净/毛线", {},
            [gid, on](pds::geo::PatternDocument& d) {
                for (auto& g : d.compareGroups) {
                    if (g.id == gid) { g.useSewLine = on; return true; }
                }
                return false;
            })) {
            refresh();
            emit documentModified();
        }
    });
    topBar->addWidget(useSewCheck_);
    topBar->addStretch(1);
    root->addLayout(topBar);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // Summary Table
    summaryTable_ = new QTableWidget(0, 7, splitter);
    summaryTable_->setHorizontalHeaderLabels({
        QStringLiteral("比对组"), QStringLiteral("正组段数"), QStringLiteral("正组总长 + (mm)"),
        QStringLiteral("负组段数"), QStringLiteral("负组总长 - (mm)"), QStringLiteral("差值 Δ (mm)"),
        QStringLiteral("吃势比 (%)")
    });
    summaryTable_->verticalHeader()->setVisible(false);
    summaryTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    summaryTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    summaryTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(summaryTable_, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (row >= 0 && row < static_cast<int>(history_.document().compareGroups.size())) {
            activeGroupId_ = history_.document().compareGroups[static_cast<size_t>(row)].id;
            refreshDetailLists();
            const auto& grp = history_.document().compareGroups[static_cast<size_t>(row)];
            std::vector<SegmentTarget> all = grp.plusSegments;
            all.insert(all.end(), grp.minusSegments.begin(), grp.minusSegments.end());
            emit highlightSegmentsRequested(all);
        }
    });
    splitter->addWidget(summaryTable_);

    // Detail +/- Lists
    auto* detailBox = new QWidget(splitter);
    auto* dl = new QHBoxLayout(detailBox);
    dl->setContentsMargins(0, 0, 0, 0);
    dl->setSpacing(6);

    auto makeSideList = [&](const QString& title, bool isPlus, QListWidget*& outList) {
        auto* col = new QVBoxLayout();
        col->setSpacing(3);
        auto* hdrRow = new QHBoxLayout();
        auto* lbl = new QLabel(title, detailBox);
        lbl->setStyleSheet(isPlus ? "color:#4EC994; font-weight:600; font-size:11px;"
                                  : "color:#F2B84B; font-weight:600; font-size:11px;");
        auto* rmBtn = new QToolButton(detailBox);
        rmBtn->setText(QStringLiteral("移除"));
        rmBtn->setFixedHeight(20);
        RichTooltipManager::instance().attach(rmBtn, "panel_compare");
        hdrRow->addWidget(lbl);
        hdrRow->addStretch(1);
        hdrRow->addWidget(rmBtn);
        col->addLayout(hdrRow);

        outList = new QListWidget(detailBox);
        outList->setMaximumWidth(210);
        connect(rmBtn, &QToolButton::clicked, this, [this, isPlus, &outList]() {
            if (outList && outList->currentRow() >= 0) {
                removeSegmentFromActive(isPlus, outList->currentRow());
            }
        });
        col->addWidget(outList, 1);
        dl->addLayout(col);
    };
    makeSideList(QStringLiteral("正组 (+) 线段"), true, plusList_);
    makeSideList(QStringLiteral("负组 (-) 线段"), false, minusList_);
    splitter->addWidget(detailBox);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);

    root->addWidget(splitter, 1);
    applyThemeStyle();
    refresh();
    attachTooltipsToImplicitButtons(this, "panel_compare");
}

CompareLengthGroup* CompareLengthPanel::currentGroupMutable(pds::geo::PatternDocument& doc) {
    for (auto& g : doc.compareGroups) {
        if (g.id == activeGroupId_) return &g;
    }
    if (!doc.compareGroups.empty()) {
        activeGroupId_ = doc.compareGroups.front().id;
        return &doc.compareGroups.front();
    }
    return nullptr;
}

void CompareLengthPanel::createNewGroup() {
    EntityId newId = pds::geo::kInvalidId;
    if (history_.executeMutation("compare_new_grp", "新建长度比对组", {},
        [&newId](pds::geo::PatternDocument& d) {
            CompareLengthGroup g;
            g.id = d.allocId();
            g.name = "比对组 " + std::to_string(d.compareGroups.size() + 1);
            g.useSewLine = true;
            newId = g.id;
            d.compareGroups.push_back(std::move(g));
            return true;
        })) {
        activeGroupId_ = newId;
        refresh();
        emit documentModified();
    }
}

void CompareLengthPanel::deleteCurrentGroup() {
    if (activeGroupId_ == pds::geo::kInvalidId) return;
    const EntityId gid = activeGroupId_;
    if (history_.executeMutation("compare_del_grp", "删除长度比对组", {},
        [gid](pds::geo::PatternDocument& d) {
            auto& vec = d.compareGroups;
            auto it = std::remove_if(vec.begin(), vec.end(), [gid](const CompareLengthGroup& g) { return g.id == gid; });
            if (it == vec.end()) return false;
            vec.erase(it, vec.end());
            return true;
        })) {
        activeGroupId_ = pds::geo::kInvalidId;
        refresh();
        emit documentModified();
    }
}

void CompareLengthPanel::clearCurrentGroup() {
    const EntityId gid = activeGroupId_;
    if (gid == pds::geo::kInvalidId) return;
    if (history_.executeMutation("compare_clear_grp", "清空长度比对组", {},
        [gid](pds::geo::PatternDocument& d) {
            for (auto& g : d.compareGroups) {
                if (g.id == gid) {
                    if (g.plusSegments.empty() && g.minusSegments.empty()) return false;
                    g.plusSegments.clear();
                    g.minusSegments.clear();
                    return true;
                }
            }
            return false;
        })) {
        refresh();
        emit documentModified();
    }
}

void CompareLengthPanel::addCurrentSelectionToGroup(bool isPlus) {
    const auto& segs = tools_.selection().segments;
    if (segs.empty()) {
        QMessageBox::information(this, QStringLiteral("长度比对"),
            QStringLiteral("请先在画布上选择一条或多条裁片外轮廓线段（可用选择线段工具），再加入%1。")
                .arg(isPlus ? QStringLiteral("正组 (+)") : QStringLiteral("负组 (-)")));
        return;
    }

    std::vector<SegmentTarget> toAdd;
    toAdd.reserve(segs.size());
    for (const auto& s : segs) {
        toAdd.push_back(SegmentTarget{s.pieceId, s.segIdx, false});
    }

    EntityId gid = activeGroupId_;
    if (history_.executeMutation("compare_add_seg", isPlus ? "加入长度比对正组" : "加入长度比对负组", {},
        [&gid, isPlus, toAdd](pds::geo::PatternDocument& d) {
            CompareLengthGroup* grp = nullptr;
            for (auto& g : d.compareGroups) {
                if (g.id == gid) { grp = &g; break; }
            }
            if (!grp) {
                CompareLengthGroup ng;
                ng.id = d.allocId();
                ng.name = "比对组 " + std::to_string(d.compareGroups.size() + 1);
                gid = ng.id;
                d.compareGroups.push_back(std::move(ng));
                grp = &d.compareGroups.back();
            }
            auto& dst = isPlus ? grp->plusSegments : grp->minusSegments;
            for (const auto& t : toAdd) dst.push_back(t);
            return true;
        })) {
        activeGroupId_ = gid;
        refresh();
        emit documentModified();
    }
}

void CompareLengthPanel::removeSegmentFromActive(bool isPlus, int listIndex) {
    const EntityId gid = activeGroupId_;
    if (history_.executeMutation("compare_rm_seg", "移除比对组线段", {},
        [gid, isPlus, listIndex](pds::geo::PatternDocument& d) {
            for (auto& g : d.compareGroups) {
                if (g.id == gid) {
                    auto& dst = isPlus ? g.plusSegments : g.minusSegments;
                    if (listIndex >= 0 && listIndex < static_cast<int>(dst.size())) {
                        dst.erase(dst.begin() + listIndex);
                        return true;
                    }
                }
            }
            return false;
        })) {
        refresh();
        emit documentModified();
    }
}

void CompareLengthPanel::refresh() {
    updating_ = true;
    const auto& doc = history_.document();

    groupCombo_->clear();
    for (const auto& g : doc.compareGroups) {
        groupCombo_->addItem(QString::fromStdString(g.name), static_cast<qulonglong>(g.id));
    }
    if (activeGroupId_ == pds::geo::kInvalidId && !doc.compareGroups.empty()) {
        activeGroupId_ = doc.compareGroups.front().id;
    }
    int curIdx = groupCombo_->findData(static_cast<qulonglong>(activeGroupId_));
    if (curIdx >= 0) groupCombo_->setCurrentIndex(curIdx);

    summaryTable_->setRowCount(static_cast<int>(doc.compareGroups.size()));
    for (int i = 0; i < static_cast<int>(doc.compareGroups.size()); ++i) {
        const auto& grp = doc.compareGroups[static_cast<size_t>(i)];
        const auto ev = pds::geo::evaluateCompareGroup(doc, grp);
        summaryTable_->setRowHeight(i, 25);
        summaryTable_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(grp.name)));
        summaryTable_->setItem(i, 1, new QTableWidgetItem(QString::number(grp.plusSegments.size())));
        summaryTable_->setItem(i, 2, new QTableWidgetItem(QString::number(ev.totalPlusMm, 'f', 2)));
        summaryTable_->setItem(i, 3, new QTableWidgetItem(QString::number(grp.minusSegments.size())));
        summaryTable_->setItem(i, 4, new QTableWidgetItem(QString::number(ev.totalMinusMm, 'f', 2)));

        auto* diffItem = new QTableWidgetItem(QString("%1%2")
            .arg(ev.diffMm >= 0 ? "+" : "")
            .arg(ev.diffMm, 0, 'f', 2));
        diffItem->setForeground(std::abs(ev.diffMm) <= 1.0
            ? QColor("#4EC994")
            : (std::abs(ev.diffMm) <= 6.0 ? QColor("#F2B84B") : QColor("#FF6B6B")));
        summaryTable_->setItem(i, 5, diffItem);

        auto* easeItem = new QTableWidgetItem(QString("%1%2%")
            .arg(ev.easePercent >= 0 ? "+" : "")
            .arg(ev.easePercent, 0, 'f', 2));
        summaryTable_->setItem(i, 6, easeItem);
    }

    updating_ = false;
    refreshDetailLists();
}

void CompareLengthPanel::refreshDetailLists() {
    plusList_->clear();
    minusList_->clear();
    const auto& doc = history_.document();
    for (const auto& g : doc.compareGroups) {
        if (g.id != activeGroupId_) continue;
        updating_ = true;
        useSewCheck_->setChecked(g.useSewLine);
        updating_ = false;
        auto fill = [&](const std::vector<SegmentTarget>& segs, QListWidget* list) {
            for (const auto& t : segs) {
                const auto* pc = doc.findPiece(t.pieceId);
                const QString pname = pc ? QString::fromStdString(pc->name) : QStringLiteral("未知裁片");
                const double len = pc ? pds::geo::segmentArcLength(*pc, t.segIdx) : 0.0;
                list->addItem(QStringLiteral("%1 · 段#%2 (%3 mm)").arg(pname).arg(t.segIdx + 1).arg(len, 0, 'f', 1));
            }
        };
        fill(g.plusSegments, plusList_);
        fill(g.minusSegments, minusList_);
        break;
    }
}

void CompareLengthPanel::setDarkTheme(bool dark) {
    dark_ = dark;
    applyThemeStyle();
}

void CompareLengthPanel::applyThemeStyle() {
    if (dark_) {
        setStyleSheet(QStringLiteral("#CompareLengthPanel { background-color: #1E242E; }"));
    } else {
        setStyleSheet(QStringLiteral("#CompareLengthPanel { background-color: #F6F8FB; }"));
    }
}

// ============================================================================
// 4. PomTablePanel — Single-Size POM Spec Sheet
// ============================================================================
PomTablePanel::PomTablePanel(pds::history::HistoryManager& history,
                             pds::tools::ToolManager& tools,
                             QWidget* parent)
    : QWidget(parent), history_(history), tools_(tools) {
    setObjectName("PomTablePanel");
    setAttribute(Qt::WA_StyledBackground, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 6, 8, 6);
    root->setSpacing(6);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(5);

    auto* addSegBtn = makePanelActionBtn(QStringLiteral("+ 选段POM"), "pom_table", "panel_pom", dark_, this);
    connect(addSegBtn, &QToolButton::clicked, this, [this]() { addPomFromSelection(PomKind::SegmentChain); });
    bar->addWidget(addSegBtn);

    auto* addPtBtn = makePanelActionBtn(QStringLiteral("+ 两点距"), "measure", "panel_pom", dark_, this);
    connect(addPtBtn, &QToolButton::clicked, this, [this]() { addPomFromSelection(PomKind::PointToPoint); });
    bar->addWidget(addPtBtn);

    auto* addPerimBtn = makePanelActionBtn(QStringLiteral("+ 裁片周长"), "piece_table", "panel_pom", dark_, this);
    connect(addPerimBtn, &QToolButton::clicked, this, [this]() { addPomFromSelection(PomKind::PiecePerimeter); });
    bar->addWidget(addPerimBtn);

    auto* recalcBtn = makePanelActionBtn(QStringLiteral("重算"), "library_refresh", "panel_pom", dark_, this);
    connect(recalcBtn, &QToolButton::clicked, this, &PomTablePanel::recomputeAll);
    bar->addWidget(recalcBtn);

    auto* delBtn = makePanelActionBtn(QStringLiteral("删除"), "delete", "panel_pom", dark_, this);
    connect(delBtn, &QToolButton::clicked, this, &PomTablePanel::deleteSelectedPom);
    bar->addWidget(delBtn);

    bar->addStretch(1);

    statsLabel_ = new QLabel(QStringLiteral("0 项 POM"), this);
    statsLabel_->setObjectName("BadgeBlue");
    bar->addWidget(statsLabel_);

    auto* csvBtn = makePanelActionBtn(QStringLiteral("导出 CSV"), "export_csv", "export_csv", dark_, this);
    connect(csvBtn, &QToolButton::clicked, this, &PomTablePanel::exportCsvRequested);
    bar->addWidget(csvBtn);

    auto* pdfBtn = makePanelActionBtn(QStringLiteral("导出 PDF"), "export_pdf", "export_techpack_pdf", dark_, this);
    connect(pdfBtn, &QToolButton::clicked, this, &PomTablePanel::exportPdfRequested);
    bar->addWidget(pdfBtn);

    root->addLayout(bar);

    table_ = new QTableWidget(0, 9, this);
    table_->setHorizontalHeaderLabels({
        QStringLiteral("编码"), QStringLiteral("中文名称"), QStringLiteral("英文名称"),
        QStringLiteral("测量类型"), QStringLiteral("目标值"), QStringLiteral("公差 (±)"),
        QStringLiteral("实测值"), QStringLiteral("偏差 Δ"), QStringLiteral("判定")
    });
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setColumnWidth(0, 74);
    table_->setColumnWidth(1, 115);
    table_->setColumnWidth(2, 110);
    table_->setColumnWidth(3, 86);
    table_->setColumnWidth(4, 72);
    table_->setColumnWidth(5, 64);
    table_->setColumnWidth(6, 72);
    table_->setColumnWidth(7, 68);
    connect(table_, &QTableWidget::cellChanged, this, &PomTablePanel::onCellChanged);
    root->addWidget(table_, 1);

    applyThemeStyle();
    refresh();
    attachTooltipsToImplicitButtons(this, "panel_pom");
}

void PomTablePanel::addPomFromSelection(PomKind kind) {
    const auto& sel = tools_.selection();
    PomMeasurementItem item;
    item.kind = kind;

    if (kind == PomKind::SegmentChain) {
        if (sel.segments.empty()) {
            QMessageBox::information(this, QStringLiteral("添加 POM 测量项"),
                QStringLiteral("请先在画布选择一条或多条裁片线段，再点击添加选段 POM。"));
            return;
        }
        for (const auto& s : sel.segments) {
            item.segments.push_back(SegmentTarget{s.pieceId, s.segIdx, false});
        }
        item.nameZh = "线段弧长测量";
        item.nameEn = "Segment Arc";
    } else if (kind == PomKind::PointToPoint) {
        if (sel.points.size() < 2) {
            QMessageBox::information(this, QStringLiteral("添加两点距 POM"),
                QStringLiteral("请先在画布按住 Shift 选中两个轮廓点，再添加两点直线距 POM。"));
            return;
        }
        auto it = sel.points.begin();
        item.pieceA = it->pieceId;
        item.pointA = it->pointId;
        ++it;
        item.pieceB = it->pieceId;
        item.pointB = it->pointId;
        item.nameZh = "两点直线距";
        item.nameEn = "Point Distance";
    } else {
        EntityId pid = pds::geo::kInvalidId;
        if (!sel.pieceIds.empty()) pid = *sel.pieceIds.begin();
        else if (!history_.document().pieces.empty()) pid = history_.document().pieces.front().id;
        if (pid == pds::geo::kInvalidId) return;
        item.pieceA = pid;
        const auto* pc = history_.document().findPiece(pid);
        item.nameZh = (pc ? pc->name : "裁片") + (kind == PomKind::PieceArea ? " 面积" : " 周长");
        item.nameEn = kind == PomKind::PieceArea ? "Piece Area" : "Piece Perimeter";
    }

    if (history_.executeMutation("pom_add", "添加 POM 测量项", {},
        [item](pds::geo::PatternDocument& d) mutable {
            item.id = d.allocId();
            const int num = static_cast<int>(d.pomItems.size()) + 1;
            char buf[32];
            std::snprintf(buf, sizeof(buf), "POM-%02d", num);
            item.code = buf;
            item.measuredMm = pds::geo::evaluatePomItem(d, item);
            item.targetMm = std::round(item.measuredMm * 10.0) / 10.0;
            item.toleranceMm = 3.0;
            d.pomItems.push_back(std::move(item));
            return true;
        })) {
        refresh();
        emit documentModified();
    }
}

void PomTablePanel::recomputeAll() {
    if (history_.executeMutation("pom_recompute", "重算全部 POM 实测值", {},
        [](pds::geo::PatternDocument& d) {
            pds::geo::recomputeAllPomItems(d);
            return !d.pomItems.empty();
        })) {
        refresh();
        emit documentModified();
    }
}

void PomTablePanel::deleteSelectedPom() {
    const int row = table_->currentRow();
    if (row < 0 || row >= static_cast<int>(history_.document().pomItems.size())) return;
    const EntityId id = history_.document().pomItems[static_cast<size_t>(row)].id;
    if (history_.executeMutation("pom_del", "删除 POM 测量项", {},
        [id](pds::geo::PatternDocument& d) {
            auto& v = d.pomItems;
            auto it = std::remove_if(v.begin(), v.end(), [id](const PomMeasurementItem& x) { return x.id == id; });
            if (it == v.end()) return false;
            v.erase(it, v.end());
            return true;
        })) {
        refresh();
        emit documentModified();
    }
}

void PomTablePanel::onCellChanged(int row, int col) {
    if (updating_) return;
    if (row < 0 || row >= static_cast<int>(history_.document().pomItems.size())) return;
    if (col != 0 && col != 1 && col != 2 && col != 4 && col != 5) return;

    const EntityId id = history_.document().pomItems[static_cast<size_t>(row)].id;
    const QString text = table_->item(row, col) ? table_->item(row, col)->text().trimmed() : QString();

    if (history_.executeMutation("pom_edit", "编辑 POM 参数", {},
        [id, col, text](pds::geo::PatternDocument& d) {
            for (auto& item : d.pomItems) {
                if (item.id != id) continue;
                if (col == 0) item.code = text.toStdString();
                else if (col == 1) item.nameZh = text.toStdString();
                else if (col == 2) item.nameEn = text.toStdString();
                else if (col == 4) item.targetMm = text.toDouble();
                else if (col == 5) item.toleranceMm = std::max(0.0, text.toDouble());
                return true;
            }
            return false;
        })) {
        refresh();
        emit documentModified();
    }
}

void PomTablePanel::refresh() {
    updating_ = true;
    const auto& doc = history_.document();
    table_->setRowCount(static_cast<int>(doc.pomItems.size()));

    int passCount = 0;
    int failCount = 0;

    for (int i = 0; i < static_cast<int>(doc.pomItems.size()); ++i) {
        const auto& item = doc.pomItems[static_cast<size_t>(i)];
        const double measured = pds::geo::evaluatePomItem(doc, item);
        const double diff = measured - item.targetMm;
        const bool pass = std::abs(diff) <= item.toleranceMm + 1e-6;
        if (pass) ++passCount; else ++failCount;

        table_->setRowHeight(i, 26);

        auto setCell = [&](int c, const QString& txt, bool editable) {
            auto* it = new QTableWidgetItem(txt);
            if (!editable) it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            table_->setItem(i, c, it);
            return it;
        };

        QString kindStr = QStringLiteral("线段弧长");
        if (item.kind == PomKind::PointToPoint) kindStr = QStringLiteral("两点距离");
        else if (item.kind == PomKind::PiecePerimeter) kindStr = QStringLiteral("裁片周长");
        else if (item.kind == PomKind::PieceArea) kindStr = QStringLiteral("裁片面积");

        setCell(0, QString::fromStdString(item.code), true);
        setCell(1, QString::fromStdString(item.nameZh), true);
        setCell(2, QString::fromStdString(item.nameEn), true);
        setCell(3, kindStr, false);
        setCell(4, QString::number(item.targetMm, 'f', 1), true);
        setCell(5, QString::number(item.toleranceMm, 'f', 1), true);
        setCell(6, QString::number(measured, 'f', 2), false);

        auto* diffItem = setCell(7, QString("%1%2").arg(diff >= 0 ? "+" : "").arg(diff, 0, 'f', 2), false);
        diffItem->setForeground(pass ? QColor("#4EC994") : QColor("#FF6B6B"));

        auto* badge = new QLabel(pass ? QStringLiteral("PASS") : QStringLiteral("FAIL"), table_);
        badge->setAlignment(Qt::AlignCenter);
        badge->setStyleSheet(pass
            ? QStringLiteral("background:#163829; color:#4EC994; border:1px solid #2E8B63; border-radius:9px; font-weight:700; font-size:10.5px; margin:2px 6px;")
            : QStringLiteral("background:#471D23; color:#FF6B6B; border:1px solid #B83B4A; border-radius:9px; font-weight:700; font-size:10.5px; margin:2px 6px;"));
        table_->setCellWidget(i, 8, badge);
    }

    statsLabel_->setText(QStringLiteral("%1 项 · %2 通过 / %3 超差")
                             .arg(doc.pomItems.size()).arg(passCount).arg(failCount));
    updating_ = false;
}

void PomTablePanel::setDarkTheme(bool dark) {
    dark_ = dark;
    applyThemeStyle();
}

void PomTablePanel::applyThemeStyle() {
    if (dark_) {
        setStyleSheet(QStringLiteral("#PomTablePanel { background-color: #1E242E; }"));
    } else {
        setStyleSheet(QStringLiteral("#PomTablePanel { background-color: #F6F8FB; }"));
    }
}

// ============================================================================
// 5. PieceSummaryTablePanel (Shortcut '6')
// ============================================================================
PieceSummaryTablePanel::PieceSummaryTablePanel(pds::history::HistoryManager& history,
                                               pds::tools::ToolManager& tools,
                                               QWidget* parent)
    : QWidget(parent), history_(history), tools_(tools) {
    setObjectName("PieceSummaryTablePanel");
    setAttribute(Qt::WA_StyledBackground, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 6, 8, 6);
    root->setSpacing(6);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);

    summaryLabel_ = new QLabel(QStringLiteral("裁片总表"), this);
    summaryLabel_->setStyleSheet("font-weight: 600; font-size: 11.5px;");
    bar->addWidget(summaryLabel_);

    bar->addStretch(1);

    auditBadge_ = new QLabel(QStringLiteral("命名正常"), this);
    auditBadge_->setObjectName("BadgeGreen");
    bar->addWidget(auditBadge_);

    auto* auditBtn = makePanelActionBtn(QStringLiteral("重名校验"), "verify_names", "verify_piece_names", dark_, this);
    connect(auditBtn, &QToolButton::clicked, this, &PieceSummaryTablePanel::runNameAudit);
    bar->addWidget(auditBtn);

    auto* exportBtn = makePanelActionBtn(QStringLiteral("导出 BOM CSV"), "export_csv", "export_csv", dark_, this);
    connect(exportBtn, &QToolButton::clicked, this, &PieceSummaryTablePanel::exportBomCsvRequested);
    bar->addWidget(exportBtn);

    root->addLayout(bar);

    table_ = new QTableWidget(0, 11, this);
    table_->setHorizontalHeaderLabels({
        QStringLiteral("状态"), QStringLiteral("裁片名称"), QStringLiteral("编码"),
        QStringLiteral("面料"), QStringLiteral("数量"), QStringLiteral("对称(L/R)"),
        QStringLiteral("缝宽(mm)"), QStringLiteral("净面积(cm²)"), QStringLiteral("毛面积(cm²)"),
        QStringLiteral("周长(mm)"), QStringLiteral("备注")
    });
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setColumnWidth(0, 62);
    table_->setColumnWidth(1, 118);
    table_->setColumnWidth(2, 68);
    table_->setColumnWidth(3, 84);
    table_->setColumnWidth(4, 48);
    table_->setColumnWidth(5, 68);
    table_->setColumnWidth(6, 70);
    table_->setColumnWidth(7, 84);
    table_->setColumnWidth(8, 84);
    table_->setColumnWidth(9, 76);

    connect(table_, &QTableWidget::cellChanged, this, &PieceSummaryTablePanel::onCellChanged);
    connect(table_, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (row >= 0 && row < static_cast<int>(history_.document().pieces.size())) {
            emit pieceSelected(history_.document().pieces[static_cast<size_t>(row)].id);
        }
    });
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int col) {
        if (col == 0 || col == 7 || col == 8 || col == 9) {
            if (row >= 0 && row < static_cast<int>(history_.document().pieces.size())) {
                emit focusPieceRequested(history_.document().pieces[static_cast<size_t>(row)].id);
            }
        }
    });
    root->addWidget(table_, 1);

    applyThemeStyle();
    refresh();
    attachTooltipsToImplicitButtons(this, "panel_piece_table");
}

void PieceSummaryTablePanel::refresh() {
    updating_ = true;
    const auto& doc = history_.document();
    const auto& sel = tools_.selection().pieceIds;
    table_->setRowCount(static_cast<int>(doc.pieces.size()));

    double totalNetM2 = 0.0;
    double totalCutM2 = 0.0;
    int totalQty = 0;

    for (int i = 0; i < static_cast<int>(doc.pieces.size()); ++i) {
        const auto& pc = doc.pieces[static_cast<size_t>(i)];
        const double netCm2 = pds::geo::pieceNetAreaMm2(pc) / 100.0;
        const double cutCm2 = pieceCutAreaMm2(pc) / 100.0;
        const double perimMm = pds::geo::pieceTotalPerimeter(pc);
        const double defSeam = pc.boundary.empty() ? 0.0 : pc.boundary.front().seamAllowance;
        const int mult = std::max(1, pc.quantityPerSet) * (pc.isPairMirrored ? 2 : 1);
        totalNetM2 += (netCm2 / 10000.0) * mult;
        totalCutM2 += (cutCm2 / 10000.0) * mult;
        totalQty += mult;

        table_->setRowHeight(i, 26);

        auto setCell = [&](int c, const QString& txt, bool editable) {
            auto* it = new QTableWidgetItem(txt);
            if (!editable) it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            table_->setItem(i, c, it);
            return it;
        };

        const QString status = !pc.inWorkspace ? QStringLiteral("纸样库")
            : (pc.visible ? QStringLiteral("工作区") : QStringLiteral("隐藏"));
        auto* stIt = setCell(0, status, false);
        stIt->setForeground(pc.inWorkspace && pc.visible ? QColor("#4EC994") : QColor("#F2B84B"));

        setCell(1, QString::fromStdString(pc.name), true);
        setCell(2, QString::fromStdString(pc.code), true);
        auto* fabIt = setCell(3, QString::fromStdString(pc.fabricType), true);
        fabIt->setIcon(FabricColorPalette::makeSwatchIcon(FabricColorPalette::resolve(doc, pc.fabricType), 12));
        setCell(4, QString::number(pc.quantityPerSet), true);

        auto* pairIt = new QTableWidgetItem(pc.isPairMirrored ? QStringLiteral("是") : QStringLiteral("否"));
        pairIt->setFlags((pairIt->flags() & ~Qt::ItemIsEditable) | Qt::ItemIsUserCheckable);
        pairIt->setCheckState(pc.isPairMirrored ? Qt::Checked : Qt::Unchecked);
        table_->setItem(i, 5, pairIt);

        setCell(6, QString::number(defSeam, 'f', 1), true);
        setCell(7, QString::number(netCm2, 'f', 1), false);
        setCell(8, QString::number(cutCm2, 'f', 1), false);
        setCell(9, QString::number(perimMm, 'f', 1), false);
        setCell(10, QString::fromStdString(pc.notes), true);

        if (sel.count(pc.id) > 0) {
            table_->selectRow(i);
        }
    }

    summaryLabel_->setText(QStringLiteral("共 %1 片（每套 %2 片）· 净面积 %3 m² · 毛面积 %4 m²")
                               .arg(doc.pieces.size()).arg(totalQty)
                               .arg(totalNetM2, 0, 'f', 3).arg(totalCutM2, 0, 'f', 3));

    const auto audit = pds::geo::verifyPieceNames(doc);
    if (audit.ok()) {
        auditBadge_->setText(QStringLiteral("✓ 命名无重名"));
        auditBadge_->setObjectName("BadgeGreen");
    } else {
        auditBadge_->setText(QStringLiteral("⚠ %1 重名 / %2 空名")
                                 .arg(audit.duplicateNames.size())
                                 .arg(audit.emptyNameIds.size()));
        auditBadge_->setObjectName("BadgeWarn");
    }
    auditBadge_->style()->unpolish(auditBadge_);
    auditBadge_->style()->polish(auditBadge_);

    updating_ = false;
}

void PieceSummaryTablePanel::syncSelection() {
    updating_ = true;
    table_->clearSelection();
    const auto& sel = tools_.selection().pieceIds;
    const auto& doc = history_.document();
    for (int i = 0; i < static_cast<int>(doc.pieces.size()); ++i) {
        if (sel.count(doc.pieces[static_cast<size_t>(i)].id) > 0) {
            table_->selectRow(i);
        }
    }
    updating_ = false;
}

void PieceSummaryTablePanel::onCellChanged(int row, int col) {
    if (updating_) return;
    if (row < 0 || row >= static_cast<int>(history_.document().pieces.size())) return;
    const EntityId pid = history_.document().pieces[static_cast<size_t>(row)].id;
    auto* item = table_->item(row, col);
    if (!item) return;

    const QString text = item->text().trimmed();
    const bool checked = (item->checkState() == Qt::Checked);

    if (history_.executeMutation("piece_table_edit", "裁片总表直编", {pid},
        [pid, col, text, checked](pds::geo::PatternDocument& d) {
            auto* pc = d.findPiece(pid);
            if (!pc) return false;
            if (col == 1) {
                if (text.isEmpty() || pc->name == text.toStdString()) return false;
                pc->name = text.toStdString();
                return true;
            } else if (col == 2) {
                pc->code = text.toStdString();
                return true;
            } else if (col == 3) {
                pc->fabricType = text.isEmpty() ? "未分配" : text.toStdString();
                return true;
            } else if (col == 4) {
                const int q = std::clamp(text.toInt(), 1, 999);
                if (pc->quantityPerSet == q) return false;
                pc->quantityPerSet = q;
                return true;
            } else if (col == 5) {
                if (pc->isPairMirrored == checked) return false;
                pc->isPairMirrored = checked;
                return true;
            } else if (col == 6) {
                const double w = std::clamp(text.toDouble(), 0.0, 150.0);
                for (auto& pt : pc->boundary) pt.seamAllowance = w;
                pc->seamVisible = (w > 1e-6);
                pds::geo::recalculateAllSeams(d);
                return true;
            } else if (col == 10) {
                pc->notes = text.toStdString();
                return true;
            }
            return false;
        })) {
        refresh();
        emit documentModified();
    }
}

void PieceSummaryTablePanel::runNameAudit() {
    const auto audit = pds::geo::verifyPieceNames(history_.document());
    if (audit.ok()) {
        QMessageBox::information(this, QStringLiteral("裁片命名校验"),
            QStringLiteral("全部 %1 片裁片命名规范，无重名、无空名称。").arg(history_.document().pieces.size()));
    } else {
        QString msg;
        if (!audit.emptyNameIds.empty()) {
            msg += QStringLiteral("发现 %1 个空名称裁片。\n").arg(audit.emptyNameIds.size());
        }
        for (const auto& [name, ids] : audit.duplicateNames) {
            msg += QStringLiteral("重名 \"%1\"：共 %2 片。\n").arg(QString::fromStdString(name)).arg(ids.size());
        }
        QMessageBox::warning(this, QStringLiteral("裁片命名校验发现异常"), msg);
    }
}

void PieceSummaryTablePanel::setDarkTheme(bool dark) {
    dark_ = dark;
    applyThemeStyle();
}

void PieceSummaryTablePanel::applyThemeStyle() {
    if (dark_) {
        setStyleSheet(QStringLiteral("#PieceSummaryTablePanel { background-color: #1E242E; }"));
    } else {
        setStyleSheet(QStringLiteral("#PieceSummaryTablePanel { background-color: #F6F8FB; }"));
    }
}

// ============================================================================
// 6. ConstraintManagerPanel — M05 Parametric Cross-Piece Constraints
// ============================================================================
ConstraintManagerPanel::ConstraintManagerPanel(pds::history::HistoryManager& history,
                                               pds::tools::ToolManager& tools,
                                               QWidget* parent)
    : QWidget(parent), history_(history), tools_(tools) {
    setObjectName("ConstraintManagerPanel");
    setAttribute(Qt::WA_StyledBackground, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 6, 8, 6);
    root->setSpacing(6);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(5);

    auto* addEqBtn = makePanelActionBtn(QStringLiteral("+ 相等线段"), "equal_segments", "equal_segments", dark_, this);
    connect(addEqBtn, &QToolButton::clicked, this, [this]() { emit toolSelected(ToolId::EqualSegments); });
    bar->addWidget(addEqBtn);

    auto* addPtBtn = makePanelActionBtn(QStringLiteral("+ 点连接"), "point_connection", "point_connection", dark_, this);
    connect(addPtBtn, &QToolButton::clicked, this, [this]() { emit toolSelected(ToolId::PointConnection); });
    bar->addWidget(addPtBtn);

    auto* solveBtn = new QPushButton(QStringLiteral("⚡ 全局求解 (Solve)"), this);
    solveBtn->setProperty("primary", true);
    solveBtn->setFixedHeight(26);
    solveBtn->setCursor(Qt::PointingHandCursor);
    RichTooltipManager::instance().attach(solveBtn, "solve_constraints");
    connect(solveBtn, &QPushButton::clicked, this, &ConstraintManagerPanel::solveAllNow);
    bar->addWidget(solveBtn);

    auto* delBtn = makePanelActionBtn(QStringLiteral("删除"), "delete", "panel_constraints", dark_, this);
    connect(delBtn, &QToolButton::clicked, this, &ConstraintManagerPanel::deleteSelectedConstraint);
    bar->addWidget(delBtn);

    bar->addStretch(1);

    statusBadge_ = new QLabel(QStringLiteral("0 项约束"), this);
    statusBadge_->setObjectName("BadgeBlue");
    bar->addWidget(statusBadge_);
    root->addLayout(bar);

    table_ = new QTableWidget(0, 6, this);
    table_->setHorizontalHeaderLabels({
        QStringLiteral("状态"), QStringLiteral("约束名称"), QStringLiteral("类型"),
        QStringLiteral("关联裁片与对象"), QStringLiteral("残差 (mm)"), QStringLiteral("公差 (mm)")
    });
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setColumnWidth(0, 66);
    table_->setColumnWidth(1, 110);
    table_->setColumnWidth(2, 86);
    table_->setColumnWidth(3, 180);
    table_->setColumnWidth(4, 78);
    root->addWidget(table_, 1);

    applyThemeStyle();
    refresh();
    attachTooltipsToImplicitButtons(this, "panel_constraints");
}

void ConstraintManagerPanel::solveAllNow() {
    pds::geo::ConstraintSolveResult res;
    if (history_.executeMutation("solve_constraints", "全局求解跨片参数约束", {},
        [&res](pds::geo::PatternDocument& d) {
            res = pds::geo::solveConstraints(d, pds::geo::kInvalidId, 16);
            return !res.modifiedPieceIds.empty() || !d.equalConstraints.empty() || !d.pointConnections.empty();
        })) {
        refresh();
        emit documentModified();
        emit constraintsSolved(res.converged, res.maxResidualMm);
    }
}

void ConstraintManagerPanel::deleteSelectedConstraint() {
    const int row = table_->currentRow();
    if (row < 0) return;
    auto* idItem = table_->item(row, 1);
    if (!idItem) return;
    const EntityId cid = idItem->data(Qt::UserRole).toULongLong();
    if (cid == pds::geo::kInvalidId) return;

    if (history_.executeMutation("del_constraint", "删除参数约束", {},
        [cid](pds::geo::PatternDocument& d) {
            return pds::geo::removeConstraint(d, cid);
        })) {
        refresh();
        emit documentModified();
    }
}

void ConstraintManagerPanel::refresh() {
    updating_ = true;
    const auto& doc = history_.document();
    const auto violations = pds::geo::evaluateConstraints(doc);

    std::unordered_map<EntityId, double> residMap;
    for (const auto& v : violations) {
        residMap[v.constraintId] = std::max(residMap[v.constraintId], v.residualMm);
    }

    const int totalRows = static_cast<int>(doc.equalConstraints.size() + doc.pointConnections.size());
    table_->setRowCount(totalRows);

    int row = 0;
    int violCount = 0;
    auto addRow = [&](EntityId cid, bool enabled, const QString& name, const QString& kind,
                      const QString& desc, double residual, double tol) {
        table_->setRowHeight(row, 26);
        const bool ok = !enabled || residual <= tol + 1e-4;
        if (!ok) ++violCount;

        auto* light = new QTableWidgetItem(!enabled ? QStringLiteral("○ 禁用")
            : (ok ? QStringLiteral("● 正常") : (residual <= tol * 3.0 ? QStringLiteral("● 微差") : QStringLiteral("● 超差"))));
        light->setForeground(!enabled ? QColor("#8D9BAE")
            : (ok ? QColor("#4EC994") : (residual <= tol * 3.0 ? QColor("#F2B84B") : QColor("#FF6B6B"))));
        table_->setItem(row, 0, light);

        auto* nameIt = new QTableWidgetItem(name);
        nameIt->setData(Qt::UserRole, static_cast<qulonglong>(cid));
        table_->setItem(row, 1, nameIt);
        table_->setItem(row, 2, new QTableWidgetItem(kind));
        table_->setItem(row, 3, new QTableWidgetItem(desc));
        table_->setItem(row, 4, new QTableWidgetItem(QString::number(residual, 'f', 3)));
        table_->setItem(row, 5, new QTableWidgetItem(QString::number(tol, 'f', 2)));
        ++row;
    };

    for (const auto& eq : doc.equalConstraints) {
        QStringList parts;
        for (const auto& t : eq.targets) {
            const auto* pc = doc.findPiece(t.pieceId);
            parts.append(QStringLiteral("%1#段%2")
                             .arg(pc ? QString::fromStdString(pc->name) : QStringLiteral("片"))
                             .arg(t.segIdx + 1));
        }
        const double r = residMap.count(eq.id) ? residMap[eq.id] : 0.0;
        addRow(eq.id, eq.enabled,
               QString::fromStdString(eq.name.empty() ? "相等线段组" : eq.name),
               QStringLiteral("相等线段"), parts.join(QStringLiteral(" = ")), r, eq.toleranceMm);
    }

    for (const auto& ptc : doc.pointConnections) {
        const auto* pA = doc.findPiece(ptc.pieceA);
        const auto* pB = doc.findPiece(ptc.pieceB);
        const QString desc = QStringLiteral("%1(点%2) ↔ %3(点%4)")
                                 .arg(pA ? QString::fromStdString(pA->name) : QStringLiteral("A"))
                                 .arg(ptc.pointA)
                                 .arg(pB ? QString::fromStdString(pB->name) : QStringLiteral("B"))
                                 .arg(ptc.pointB);
        const double r = residMap.count(ptc.id) ? residMap[ptc.id] : 0.0;
        addRow(ptc.id, ptc.enabled,
               QString::fromStdString(ptc.name.empty() ? "跨片点连接" : ptc.name),
               QStringLiteral("点连接"), desc, r, 0.25);
    }

    if (totalRows == 0) {
        statusBadge_->setText(QStringLiteral("0 项约束"));
        statusBadge_->setObjectName("BadgeBlue");
    } else if (violCount == 0) {
        statusBadge_->setText(QStringLiteral("✓ %1 项全部满足").arg(totalRows));
        statusBadge_->setObjectName("BadgeGreen");
    } else {
        statusBadge_->setText(QStringLiteral("⚠ %1/%2 项待求解").arg(violCount).arg(totalRows));
        statusBadge_->setObjectName("BadgeWarn");
    }
    statusBadge_->style()->unpolish(statusBadge_);
    statusBadge_->style()->polish(statusBadge_);

    updating_ = false;
}

void ConstraintManagerPanel::setDarkTheme(bool dark) {
    dark_ = dark;
    applyThemeStyle();
}

void ConstraintManagerPanel::applyThemeStyle() {
    if (dark_) {
        setStyleSheet(QStringLiteral("#ConstraintManagerPanel { background-color: #1E242E; }"));
    } else {
        setStyleSheet(QStringLiteral("#ConstraintManagerPanel { background-color: #F6F8FB; }"));
    }
}

} // namespace pds::ui
