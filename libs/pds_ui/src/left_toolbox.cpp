#include "pds_ui/left_toolbox.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QFrame>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

namespace pds::ui {

using pds::guide::RichTooltipManager;
using pds::tools::ToolId;

LeftToolboxBar::LeftToolboxBar(QWidget* parent) : QWidget(parent) {
    setObjectName("LeftToolboxBar");
    setFixedWidth(46);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 4, 0, 4);
    outer->setSpacing(2);

    // Top button: toggle left Piece List dock
    togglePanelBtn_ = makeActionBtn("panel_toggle", "toggle_piece_panel", "toggle_piece_panel", true, this);
    togglePanelBtn_->setChecked(true);
    outer->addWidget(togglePanelBtn_, 0, Qt::AlignHCenter);
    outer->addWidget(makeHLine(this));

    // Compact hidden-scrollbar container so all 22 PDS icons fit cleanly even at 1120x680
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* body = new QWidget(scroll);
    body->setStyleSheet("background: transparent;");
    auto* vl = new QVBoxLayout(body);
    vl->setContentsMargins(0, 2, 0, 4);
    vl->setSpacing(2);

    // Group 1: 选择/移动
    vl->addWidget(makeToolBtn("select",        "select",            ToolId::Select,           body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("move_point",    "move_point",        ToolId::MovePoint,        body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("multi_move",    "multi_move",        ToolId::MultiMove,        body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("move_parallel", "move_parallel",     ToolId::MoveParallel,     body), 0, Qt::AlignHCenter);
    vl->addWidget(makeHLine(body));

    // Group 2: 点/曲线
    vl->addWidget(makeToolBtn("add_point",     "add_point",         ToolId::AddPoint,         body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("toggle_curve",  "toggle_curve",      ToolId::ToggleCurve,      body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("arc",           "arc_tool",          ToolId::ArcTool,          body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("round_corner",  "round_corner",      ToolId::RoundCorner,      body), 0, Qt::AlignHCenter);
    vl->addWidget(makeHLine(body));

    // Group 3: 缝份/工艺
    vl->addWidget(makeToolBtn("seam",          "seam_allowance",    ToolId::SeamAllowance,    body), 0, Qt::AlignHCenter);
    vl->addWidget(makeActionBtn("toggle_sew_cut", "toggle_sew_cut_f5", "toggle_sew_cut_f5", false, body), 0, Qt::AlignHCenter);
    vl->addWidget(makeActionBtn("swap_sew_cut",   "swap_sew_cut",      "swap_sew_cut",      false, body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("notch",         "add_notch",         ToolId::AddNotch,         body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("drill",         "drill_hole",        ToolId::DrillHole,        body), 0, Qt::AlignHCenter);
    vl->addWidget(makeHLine(body));

    // Group 4: 内部/裁片
    vl->addWidget(makeToolBtn("internal_line", "internal_line",     ToolId::InternalLine,     body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("dart",          "dart_tool",         ToolId::DartTool,         body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("cut",           "cut_piece",         ToolId::CutPiece,         body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("join",          "join_pieces",       ToolId::JoinPieces,       body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("half_fold",     "half_fold",         ToolId::HalfFold,         body), 0, Qt::AlignHCenter);
    vl->addWidget(makeHLine(body));

    // Group 5: 变换/校验
    vl->addWidget(makeToolBtn("rotate",        "rotate_piece",      ToolId::RotatePiece,      body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("grainline",     "grainline",         ToolId::Grainline,        body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("measure",       "measure_distance",  ToolId::MeasureDistance,  body), 0, Qt::AlignHCenter);
    vl->addWidget(makeToolBtn("walk",          "walk_piece",        ToolId::WalkPiece,        body), 0, Qt::AlignHCenter);

    vl->addStretch(1);
    scroll->setWidget(body);
    outer->addWidget(scroll, 1);

    setActiveTool(ToolId::Select);
}

QToolButton* LeftToolboxBar::makeToolBtn(const QString& iconName, const QString& helpId,
                                         ToolId toolId, QWidget* parent) {
    auto* b = new QToolButton(parent);
    b->setIcon(FluentTheme::makeSvgIcon(iconName, "#323130", 18));
    b->setIconSize(QSize(18, 18));
    b->setFixedSize(38, 25);
    b->setCheckable(true);
    b->setProperty("toolboxBtn", true);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    connect(b, &QToolButton::clicked, this, [this, toolId]() { emit toolSelected(toolId); });
    toolButtons_.insert(static_cast<int>(toolId), b);
    return b;
}

QToolButton* LeftToolboxBar::makeActionBtn(const QString& iconName, const QString& helpId,
                                           const QString& actionId, bool checkable, QWidget* parent) {
    auto* b = new QToolButton(parent);
    b->setIcon(FluentTheme::makeSvgIcon(iconName, "#323130", 18));
    b->setIconSize(QSize(18, 18));
    b->setFixedSize(38, 25);
    b->setCheckable(checkable);
    b->setProperty("toolboxBtn", true);
    RichTooltipManager::instance().attach(b, helpId.toStdString());
    connect(b, &QToolButton::clicked, this, [this, actionId]() { emit actionTriggered(actionId); });
    return b;
}

QWidget* LeftToolboxBar::makeHLine(QWidget* parent) {
    auto* line = new QFrame(parent);
    line->setFrameShape(QFrame::HLine);
    line->setObjectName("ToolboxSep");
    line->setFixedSize(28, 1);
    return line;
}

void LeftToolboxBar::setActiveTool(ToolId id) {
    const int target = static_cast<int>(id);
    for (auto it = toolButtons_.begin(); it != toolButtons_.end(); ++it) {
        it.value()->blockSignals(true);
        it.value()->setChecked(it.key() == target);
        it.value()->blockSignals(false);
    }
}

void LeftToolboxBar::setPiecePanelExpanded(bool expanded) {
    if (togglePanelBtn_) {
        togglePanelBtn_->blockSignals(true);
        togglePanelBtn_->setChecked(expanded);
        togglePanelBtn_->blockSignals(false);
    }
}

} // namespace pds::ui
