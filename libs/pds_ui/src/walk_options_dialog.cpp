#include "pds_ui/walk_options_dialog.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace pds::ui {

using pds::geo::NotchType;
using pds::guide::RichTooltipManager;

WalkOptionsDialog::WalkOptionsDialog(pds::tools::ToolManager& tools, QWidget* parent)
    : QDialog(parent, Qt::Tool | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
      tools_(tools) {
    setWindowTitle(QStringLiteral("步行状态及选项 (Ctrl+W)"));
    setWindowIcon(FluentTheme::makeSvgIcon("walk", "#0F6CBD", 20));
    setModal(false);
    setMinimumWidth(420);
    buildUi();
    refreshFromTools();
}

void WalkOptionsDialog::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // Top 3-column grid: 参数 | 方向 | 支援剪口
    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(8);

    // 1. 参数
    auto* paramBox = new QGroupBox(QStringLiteral("参数"), this);
    auto* pvl = new QVBoxLayout(paramBox);
    pvl->setContentsMargins(8, 8, 8, 8);
    pvl->setSpacing(5);

    auto* stepLbl = new QLabel(QStringLiteral("固定纸样的步幅"), paramBox);
    stepLbl->setStyleSheet("color:#605E5C;font-size:11px;");
    pvl->addWidget(stepLbl);

    stepSpin_ = new QDoubleSpinBox(paramBox);
    stepSpin_->setRange(0.1, 200.0);
    stepSpin_->setDecimals(2);
    stepSpin_->setSingleStep(0.5);
    stepSpin_->setSuffix(" mm");
    stepSpin_->setValue(3.20);
    RichTooltipManager::instance().attach(stepSpin_, "walk_step_size");
    pvl->addWidget(stepSpin_);

    auto* stepBtnRow = new QHBoxLayout();
    stepBtnRow->setSpacing(4);
    stepPrevBtn_ = new QPushButton(QStringLiteral("上一步"), paramBox);
    stepNextBtn_ = new QPushButton(QStringLiteral("下一步"), paramBox);
    stepPrevBtn_->setProperty("chip", true);
    stepNextBtn_->setProperty("chip", true);
    RichTooltipManager::instance().attach(stepPrevBtn_, "walk_step_prev");
    RichTooltipManager::instance().attach(stepNextBtn_, "walk_step_next");
    stepBtnRow->addWidget(stepPrevBtn_);
    stepBtnRow->addWidget(stepNextBtn_);
    pvl->addLayout(stepBtnRow);

    notchOnPtChk_ = new QCheckBox(QStringLiteral("设定剪口于点中"), paramBox);
    skipDartChk_ = new QCheckBox(QStringLiteral("跳过开启死褶"), paramBox);
    skipPleatChk_ = new QCheckBox(QStringLiteral("跳离开启生褶"), paramBox);
    skipDartChk_->setChecked(true);
    RichTooltipManager::instance().attach(notchOnPtChk_, "walk_notch_on_pt");
    RichTooltipManager::instance().attach(skipDartChk_, "walk_skip_dart");
    RichTooltipManager::instance().attach(skipPleatChk_, "walk_skip_pleat");
    pvl->addWidget(notchOnPtChk_);
    pvl->addWidget(skipDartChk_);
    pvl->addWidget(skipPleatChk_);
    topRow->addWidget(paramBox, 3);

    // 2. 方向
    auto* dirBox = new QGroupBox(QStringLiteral("方向"), this);
    auto* dvl = new QVBoxLayout(dirBox);
    dvl->setContentsMargins(8, 10, 8, 8);
    dvl->setSpacing(10);
    ccwRadio_ = new QRadioButton(QStringLiteral("↺ 逆时针"), dirBox);
    cwRadio_ = new QRadioButton(QStringLiteral("↻ 顺时针"), dirBox);
    cwRadio_->setChecked(true);
    RichTooltipManager::instance().attach(ccwRadio_, "walk_dir_ccw");
    RichTooltipManager::instance().attach(cwRadio_, "walk_dir_cw");
    dvl->addStretch(1);
    dvl->addWidget(ccwRadio_);
    dvl->addWidget(cwRadio_);
    dvl->addStretch(1);
    topRow->addWidget(dirBox, 2);

    // 3. 支援剪口
    auto* notchBox = new QGroupBox(QStringLiteral("支援剪口"), this);
    auto* nvl = new QVBoxLayout(notchBox);
    nvl->setContentsMargins(8, 8, 8, 8);
    nvl->setSpacing(5);

    supportChk_ = new QCheckBox(QStringLiteral("使用"), notchBox);
    supportChk_->setChecked(true);
    RichTooltipManager::instance().attach(supportChk_, "walk_notch_type");
    nvl->addWidget(supportChk_);

    notchTypeCombo_ = new QComboBox(notchBox);
    notchTypeCombo_->addItem(QStringLiteral("V 型"), static_cast<int>(NotchType::VNotch));
    notchTypeCombo_->addItem(QStringLiteral("I 切口"), static_cast<int>(NotchType::Slit));
    notchTypeCombo_->addItem(QStringLiteral("T 型"), static_cast<int>(NotchType::TNotch));
    notchTypeCombo_->addItem(QStringLiteral("城墙口"), static_cast<int>(NotchType::Castle));
    RichTooltipManager::instance().attach(notchTypeCombo_, "walk_notch_type");
    nvl->addWidget(notchTypeCombo_);

    auto* cmdLbl = new QLabel(QStringLiteral("指令"), notchBox);
    cmdLbl->setStyleSheet("color:#605E5C;font-size:11px;");
    nvl->addWidget(cmdLbl);

    notchCmdCombo_ = new QComboBox(notchBox);
    notchCmdCombo_->addItem(QStringLiteral("裁剪"), 0);
    notchCmdCombo_->addItem(QStringLiteral("绘图"), 1);
    notchCmdCombo_->addItem(QStringLiteral("钻孔"), 2);
    RichTooltipManager::instance().attach(notchCmdCombo_, "walk_notch_cmd");
    nvl->addWidget(notchCmdCombo_);
    nvl->addStretch(1);
    topRow->addWidget(notchBox, 2);

    root->addLayout(topRow);

    // Quick Eye-Notch Action Bar
    auto* notchActRow = new QHBoxLayout();
    notchActRow->setSpacing(6);
    notchBothBtn_ = new QPushButton(FluentTheme::makeSvgIcon("notch", "#FFFFFF", 16),
                                    QStringLiteral("双片打眼刀 (F12)"), this);
    notchBothBtn_->setProperty("primary", true);
    notchStatBtn_ = new QPushButton(QStringLiteral("固定片眼刀"), this);
    notchMoveBtn_ = new QPushButton(QStringLiteral("移动片眼刀"), this);
    RichTooltipManager::instance().attach(notchBothBtn_, "walk_notch_both");
    RichTooltipManager::instance().attach(notchStatBtn_, "walk_notch_stat");
    RichTooltipManager::instance().attach(notchMoveBtn_, "walk_notch_move");
    notchActRow->addWidget(notchBothBtn_, 2);
    notchActRow->addWidget(notchStatBtn_, 1);
    notchActRow->addWidget(notchMoveBtn_, 1);
    root->addLayout(notchActRow);

    // 比率
    auto* ratioBox = new QGroupBox(QStringLiteral("比率"), this);
    auto* rgl = new QGridLayout(ratioBox);
    rgl->setContentsMargins(8, 6, 8, 6);
    ratioMoveSpin_ = new QDoubleSpinBox(ratioBox);
    ratioMoveSpin_->setRange(0.2, 5.0);
    ratioMoveSpin_->setDecimals(2);
    ratioMoveSpin_->setSingleStep(0.05);
    ratioMoveSpin_->setValue(1.00);
    ratioStatSpin_ = new QDoubleSpinBox(ratioBox);
    ratioStatSpin_->setRange(0.2, 5.0);
    ratioStatSpin_->setDecimals(2);
    ratioStatSpin_->setSingleStep(0.05);
    ratioStatSpin_->setValue(1.00);
    RichTooltipManager::instance().attach(ratioMoveSpin_, "walk_ratio_move");
    RichTooltipManager::instance().attach(ratioStatSpin_, "walk_ratio_stat");
    rgl->addWidget(new QLabel(QStringLiteral("移动"), ratioBox), 0, 0);
    rgl->addWidget(ratioMoveSpin_, 0, 1);
    rgl->addWidget(new QLabel(QStringLiteral("固定"), ratioBox), 0, 2);
    rgl->addWidget(ratioStatSpin_, 0, 3);
    root->addWidget(ratioBox);

    // 距离
    auto* distBox = new QGroupBox(QStringLiteral("距离"), this);
    auto* dgl = new QGridLayout(distBox);
    dgl->setContentsMargins(8, 6, 8, 6);
    distMoveSpin_ = new QDoubleSpinBox(distBox);
    distMoveSpin_->setRange(-20000.0, 20000.0);
    distMoveSpin_->setDecimals(2);
    distMoveSpin_->setSuffix(" mm");
    distStatSpin_ = new QDoubleSpinBox(distBox);
    distStatSpin_->setRange(-20000.0, 20000.0);
    distStatSpin_->setDecimals(2);
    distStatSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(distMoveSpin_, "walk_dist_move");
    RichTooltipManager::instance().attach(distStatSpin_, "walk_dist_stat");
    dgl->addWidget(new QLabel(QStringLiteral("移动"), distBox), 0, 0);
    dgl->addWidget(distMoveSpin_, 0, 1);
    dgl->addWidget(new QLabel(QStringLiteral("固定"), distBox), 0, 2);
    dgl->addWidget(distStatSpin_, 0, 3);
    root->addWidget(distBox);

    // 由最近点距离 (read-only)
    auto* nearBox = new QGroupBox(QStringLiteral("由最近点距离"), this);
    auto* ngl = new QGridLayout(nearBox);
    ngl->setContentsMargins(8, 6, 8, 6);
    auto mkRo = [&](QWidget* p) {
        auto* e = new QLineEdit(QStringLiteral("0.00"), p);
        e->setReadOnly(true);
        e->setStyleSheet("background:#F3F2F1;color:#323130;");
        return e;
    };
    movePrevEdit_ = mkRo(nearBox);
    moveNextEdit_ = mkRo(nearBox);
    statPrevEdit_ = mkRo(nearBox);
    statNextEdit_ = mkRo(nearBox);
    ngl->addWidget(new QLabel(QStringLiteral("移动：上一步"), nearBox), 0, 0);
    ngl->addWidget(movePrevEdit_, 0, 1);
    ngl->addWidget(new QLabel(QStringLiteral("下一步"), nearBox), 0, 2);
    ngl->addWidget(moveNextEdit_, 0, 3);
    ngl->addWidget(new QLabel(QStringLiteral("固定：上一步"), nearBox), 1, 0);
    ngl->addWidget(statPrevEdit_, 1, 1);
    ngl->addWidget(new QLabel(QStringLiteral("下一步"), nearBox), 1, 2);
    ngl->addWidget(statNextEdit_, 1, 3);
    root->addWidget(nearBox);

    // Footer: 从新连接 | 采用 | 关闭
    auto* footer = new QHBoxLayout();
    reconnectBtn_ = new QPushButton(QStringLiteral("从新连接"), this);
    applyBtn_ = new QPushButton(QStringLiteral("采用"), this);
    applyBtn_->setProperty("primary", true);
    closeBtn_ = new QPushButton(QStringLiteral("关闭"), this);
    RichTooltipManager::instance().attach(reconnectBtn_, "walk_reconnect");
    RichTooltipManager::instance().attach(applyBtn_, "walk_apply");
    RichTooltipManager::instance().attach(closeBtn_, "walk_options_ctrl_w");
    footer->addWidget(reconnectBtn_);
    footer->addStretch(1);
    footer->addWidget(applyBtn_);
    footer->addWidget(closeBtn_);
    root->addLayout(footer);

    // Wire signals
    connect(stepPrevBtn_, &QPushButton::clicked, this, [this]() {
        applyChanges(false);
        if (tools_.stepWalk(-1)) { refreshFromTools(); emit walkChanged(); }
    });
    connect(stepNextBtn_, &QPushButton::clicked, this, [this]() {
        applyChanges(false);
        if (tools_.stepWalk(+1)) { refreshFromTools(); emit walkChanged(); }
    });
    connect(ccwRadio_, &QRadioButton::toggled, this, [this](bool on) {
        if (!updating_ && on) { applyChanges(false); emit walkChanged(); }
    });
    connect(cwRadio_, &QRadioButton::toggled, this, [this](bool on) {
        if (!updating_ && on) { applyChanges(false); emit walkChanged(); }
    });
    connect(notchBothBtn_, &QPushButton::clicked, this, &WalkOptionsDialog::onNotchBoth);
    connect(notchStatBtn_, &QPushButton::clicked, this, &WalkOptionsDialog::onNotchStat);
    connect(notchMoveBtn_, &QPushButton::clicked, this, &WalkOptionsDialog::onNotchMove);
    connect(reconnectBtn_, &QPushButton::clicked, this, [this]() {
        if (tools_.reconnectWalk()) { refreshFromTools(); emit walkChanged(); }
    });
    connect(applyBtn_, &QPushButton::clicked, this, [this]() {
        applyChanges(true);
        refreshFromTools();
        emit walkChanged();
    });
    connect(closeBtn_, &QPushButton::clicked, this, &QDialog::hide);
}

void WalkOptionsDialog::refreshFromTools() {
    updating_ = true;
    const auto st = tools_.walkState();
    stepSpin_->setValue(st.stepMm);
    notchOnPtChk_->setChecked(st.notchOnPoint);
    skipDartChk_->setChecked(st.skipOpenDart);
    skipPleatChk_->setChecked(st.skipOpenPleat);
    cwRadio_->setChecked(st.clockwise);
    ccwRadio_->setChecked(!st.clockwise);
    supportChk_->setChecked(st.useSupportNotch);
    const int ntIdx = notchTypeCombo_->findData(static_cast<int>(st.notchType));
    if (ntIdx >= 0) notchTypeCombo_->setCurrentIndex(ntIdx);
    const int cmdIdx = notchCmdCombo_->findData(st.notchCommand);
    if (cmdIdx >= 0) notchCmdCombo_->setCurrentIndex(cmdIdx);
    ratioMoveSpin_->setValue(st.ratioMoving);
    ratioStatSpin_->setValue(st.ratioStationary);
    distMoveSpin_->setValue(st.distMovingMm);
    distStatSpin_->setValue(st.distStationaryMm);
    movePrevEdit_->setText(QString::number(st.movingPrevPtMm, 'f', 2));
    moveNextEdit_->setText(QString::number(st.movingNextPtMm, 'f', 2));
    statPrevEdit_->setText(QString::number(st.statPrevPtMm, 'f', 2));
    statNextEdit_->setText(QString::number(st.statNextPtMm, 'f', 2));

    const bool hasPair = st.active;
    notchBothBtn_->setEnabled(hasPair);
    notchStatBtn_->setEnabled(hasPair);
    notchMoveBtn_->setEnabled(hasPair);
    stepPrevBtn_->setEnabled(hasPair);
    stepNextBtn_->setEnabled(hasPair);
    reconnectBtn_->setEnabled(hasPair);
    updating_ = false;
}

void WalkOptionsDialog::applyChanges(bool applyDistance) {
    auto st = tools_.walkState();
    st.stepMm = stepSpin_->value();
    st.notchOnPoint = notchOnPtChk_->isChecked();
    st.skipOpenDart = skipDartChk_->isChecked();
    st.skipOpenPleat = skipPleatChk_->isChecked();
    st.clockwise = cwRadio_->isChecked();
    st.useSupportNotch = supportChk_->isChecked();
    st.notchType = static_cast<NotchType>(notchTypeCombo_->currentData().toInt());
    st.notchCommand = notchCmdCombo_->currentData().toInt();
    st.ratioMoving = ratioMoveSpin_->value();
    st.ratioStationary = ratioStatSpin_->value();
    st.distMovingMm = distMoveSpin_->value();
    st.distStationaryMm = distStatSpin_->value();
    tools_.applyWalkOptions(st, applyDistance);
}

void WalkOptionsDialog::onNotchBoth() {
    applyChanges(false);
    if (tools_.addWalkNotch(true, true)) {
        refreshFromTools();
        emit documentModified();
        emit walkChanged();
    }
}

void WalkOptionsDialog::onNotchStat() {
    applyChanges(false);
    if (tools_.addWalkNotch(true, false)) {
        refreshFromTools();
        emit documentModified();
        emit walkChanged();
    }
}

void WalkOptionsDialog::onNotchMove() {
    applyChanges(false);
    if (tools_.addWalkNotch(false, true)) {
        refreshFromTools();
        emit documentModified();
        emit walkChanged();
    }
}

void WalkOptionsDialog::keyPressEvent(QKeyEvent* event) {
    const int k = event->key();
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
    if (k == Qt::Key_F11) {
        if (shift) tools_.pivotWalkPiece(+5.0);
        else if (ctrl) tools_.pivotWalkPiece(-5.0);
        else tools_.toggleWalkDirection();
        refreshFromTools();
        emit walkChanged();
        event->accept();
        return;
    }
    if (k == Qt::Key_F12) {
        if (ctrl) onNotchStat();
        else if (shift) onNotchMove();
        else onNotchBoth();
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

} // namespace pds::ui
