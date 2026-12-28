#include "pds_ui/move_point_dialog.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>

namespace pds::ui {

using pds::guide::RichTooltipManager;

namespace {
constexpr double kPi = 3.14159265358979323846;
}

MovePointDialog::MovePointDialog(double dxMm, double dyMm, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("移动点"));
    setWindowIcon(FluentTheme::makeSvgIcon("move_point", "#0F6CBD", 20));
    setFixedWidth(340);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);

    skipChk_ = new QCheckBox(QStringLiteral("忽略此对话盒"), this);
    RichTooltipManager::instance().attach(skipChk_, "move_point");
    root->addWidget(skipChk_);

    auto* box = new QGroupBox(QStringLiteral("由点位移 (相对坐标与极坐标联动)"), this);
    auto* gl = new QGridLayout(box);
    gl->setContentsMargins(10, 10, 10, 10);
    gl->setSpacing(8);

    dxSpin_ = new QDoubleSpinBox(box);
    dxSpin_->setRange(-20000.0, 20000.0);
    dxSpin_->setDecimals(2);
    dxSpin_->setSuffix(" mm");
    dxSpin_->setValue(dxMm);
    RichTooltipManager::instance().attach(dxSpin_, "numeric_input_x");

    dySpin_ = new QDoubleSpinBox(box);
    dySpin_->setRange(-20000.0, 20000.0);
    dySpin_->setDecimals(2);
    dySpin_->setSuffix(" mm");
    dySpin_->setValue(dyMm);
    RichTooltipManager::instance().attach(dySpin_, "numeric_input_y");

    distSpin_ = new QDoubleSpinBox(box);
    distSpin_->setRange(0.0, 30000.0);
    distSpin_->setDecimals(2);
    distSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(distSpin_, "move_point");

    angleSpin_ = new QDoubleSpinBox(box);
    angleSpin_->setRange(-180.0, 180.0);
    angleSpin_->setDecimals(1);
    angleSpin_->setSuffix(QStringLiteral(" °"));
    RichTooltipManager::instance().attach(angleSpin_, "move_point");

    gl->addWidget(new QLabel(QStringLiteral("ΔX:"), box), 0, 0);
    gl->addWidget(dxSpin_, 0, 1);
    gl->addWidget(new QLabel(QStringLiteral("ΔY:"), box), 0, 2);
    gl->addWidget(dySpin_, 0, 3);
    gl->addWidget(new QLabel(QStringLiteral("距离:"), box), 1, 0);
    gl->addWidget(distSpin_, 1, 1);
    gl->addWidget(new QLabel(QStringLiteral("角度:"), box), 1, 2);
    gl->addWidget(angleSpin_, 1, 3);
    root->addWidget(box);

    auto* btns = new QHBoxLayout();
    btns->addStretch(1);
    okBtn_ = new QPushButton(QStringLiteral("确定"), this);
    okBtn_->setProperty("primary", true);
    cancelBtn_ = new QPushButton(QStringLiteral("取消"), this);
    RichTooltipManager::instance().attach(okBtn_, "numeric_apply");
    RichTooltipManager::instance().attach(cancelBtn_, "move_point");
    btns->addWidget(okBtn_);
    btns->addWidget(cancelBtn_);
    root->addLayout(btns);

    connect(okBtn_, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(dxSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MovePointDialog::syncFromDxDy);
    connect(dySpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MovePointDialog::syncFromDxDy);
    connect(distSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MovePointDialog::syncFromDistAngle);
    connect(angleSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MovePointDialog::syncFromDistAngle);

    syncFromDxDy();
}

void MovePointDialog::syncFromDxDy() {
    if (updating_) return;
    updating_ = true;
    const double dx = dxSpin_->value();
    const double dy = dySpin_->value();
    distSpin_->setValue(std::hypot(dx, dy));
    angleSpin_->setValue(std::atan2(dy, dx) * 180.0 / kPi);
    updating_ = false;
}

void MovePointDialog::syncFromDistAngle() {
    if (updating_) return;
    updating_ = true;
    const double d = distSpin_->value();
    const double rad = angleSpin_->value() * kPi / 180.0;
    dxSpin_->setValue(d * std::cos(rad));
    dySpin_->setValue(d * std::sin(rad));
    updating_ = false;
}

double MovePointDialog::dxMm() const { return dxSpin_->value(); }
double MovePointDialog::dyMm() const { return dySpin_->value(); }
bool MovePointDialog::skipFutureDialogs() const { return skipChk_->isChecked(); }

} // namespace pds::ui
