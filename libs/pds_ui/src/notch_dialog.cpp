#include "pds_ui/notch_dialog.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace pds::ui {

using pds::geo::NotchType;
using pds::guide::RichTooltipManager;

void populateNotchTypeCombo(QComboBox* combo) {
    if (!combo) return;
    combo->clear();
    combo->addItem(QStringLiteral("V 型 (V-Notch)"),   static_cast<int>(NotchType::VNotch));
    combo->addItem(QStringLiteral("U 型 (U-Notch)"),   static_cast<int>(NotchType::UNotch));
    combo->addItem(QStringLiteral("BOX 方形 (Castle)"), static_cast<int>(NotchType::Castle));
    combo->addItem(QStringLiteral("T 型 (T-Notch)"),   static_cast<int>(NotchType::TNotch));
    combo->addItem(QStringLiteral("I 型切口 (Slit)"),  static_cast<int>(NotchType::Slit));
    combo->addItem(QStringLiteral("L 型 (L-Notch)"),   static_cast<int>(NotchType::LNotch));
}

// ============================================================
// NotchPreviewWidget
// ============================================================
NotchPreviewWidget::NotchPreviewWidget(QWidget* parent) : QWidget(parent) {
    setFixedSize(128, 86);
}

void NotchPreviewWidget::setNotch(NotchType type, double widthMm, double depthMm) {
    type_ = type;
    widthMm_ = std::max(0.5, widthMm);
    depthMm_ = std::max(0.5, depthMm);
    update();
}

void NotchPreviewWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool dark = (palette().color(QPalette::Window).lightness() < 128);
    const QColor bg = dark ? QColor("#161B22") : QColor("#F5F7FA");
    const QColor border = dark ? QColor("#3D4552") : QColor("#C8C6C4");
    const QColor edgeCol = dark ? QColor("#5DB2FF") : QColor("#0F6CBD");
    const QColor notchCol = dark ? QColor("#FFB347") : QColor("#CA5010");
    const QColor textCol = dark ? QColor("#9AA7B8") : QColor("#605E5C");

    p.setPen(QPen(border, 1.0));
    p.setBrush(bg);
    p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 7.0, 7.0);

    // Build a synthetic horizontal contour edge pointing inward downwards
    const double edgeY = 24.0;
    const double cx = width() * 0.5;
    const double drawSpan = std::max({widthMm_ * 1.6, depthMm_ * 1.6, 6.0});
    const double scale = std::clamp(58.0 / drawSpan, 2.2, 11.0);
    const double d = std::clamp(depthMm_ * scale, 10.0, 44.0);
    const double w = std::clamp(widthMm_ * scale, 6.0, 56.0);
    const double hw = w * 0.5;

    // Contour line
    p.setPen(QPen(edgeCol, 2.0, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(16.0, edgeY), QPointF(width() - 16.0, edgeY));

    // Anchor vertex marker
    p.setPen(QPen(bg, 1.2));
    p.setBrush(edgeCol);
    p.drawEllipse(QPointF(cx, edgeY), 3.2, 3.2);

    // Notch shape
    p.setPen(QPen(notchCol, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    switch (type_) {
        case NotchType::VNotch:
            p.drawLine(QPointF(cx - hw, edgeY), QPointF(cx, edgeY + d));
            p.drawLine(QPointF(cx, edgeY + d), QPointF(cx + hw, edgeY));
            break;
        case NotchType::UNotch: {
            const double r = std::min(hw, d * 0.5);
            QPainterPath path;
            path.moveTo(cx - hw, edgeY);
            path.lineTo(cx - r, edgeY + (d - r));
            path.arcTo(QRectF(cx - r, edgeY + d - 2.0 * r, 2.0 * r, 2.0 * r), 180.0, 180.0);
            path.lineTo(cx + hw, edgeY);
            p.drawPath(path);
            break;
        }
        case NotchType::Castle: {
            QPainterPath path;
            path.moveTo(cx - hw, edgeY);
            path.lineTo(cx - hw, edgeY + d);
            path.lineTo(cx + hw, edgeY + d);
            path.lineTo(cx + hw, edgeY);
            p.drawPath(path);
            break;
        }
        case NotchType::TNotch:
            p.drawLine(QPointF(cx, edgeY), QPointF(cx, edgeY + d));
            p.drawLine(QPointF(cx - hw, edgeY + d), QPointF(cx + hw, edgeY + d));
            break;
        case NotchType::LNotch: {
            const double lx = cx + std::min(w, width() * 0.34);
            p.drawLine(QPointF(cx, edgeY), QPointF(cx, edgeY + d));
            p.drawLine(QPointF(cx, edgeY + d), QPointF(lx, edgeY + d));
            break;
        }
        case NotchType::Slit:
        default:
            p.drawLine(QPointF(cx, edgeY), QPointF(cx, edgeY + d));
            break;
    }

    p.setPen(textCol);
    QFont f = p.font();
    f.setPointSize(9);
    p.setFont(f);
    p.drawText(QRectF(4, height() - 18, width() - 8, 15),
               Qt::AlignCenter,
               QStringLiteral("W %1 × D %2 mm").arg(widthMm_, 0, 'f', 1).arg(depthMm_, 0, 'f', 1));
}

// ============================================================
// AddNotchDialog
// ============================================================
AddNotchDialog::AddNotchDialog(const pds::tools::PendingNotchConfirm& info, QWidget* parent)
    : QDialog(parent),
      segLenMm_(std::max(0.0, info.segLenMm)),
      isOnExistingPoint_(info.isOnExistingPoint) {
    setWindowTitle(QStringLiteral("添加剪口 — 确认位置与属性"));
    setWindowIcon(FluentTheme::makeSvgIcon("notch", "#3AA0FF", 20));
    setFixedWidth(410);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    auto* headerLbl = new QLabel(
        QStringLiteral("裁片：<b>%1</b> &nbsp;|&nbsp; 所在边总长：<b>%2 mm</b>")
            .arg(QString::fromStdString(info.pieceName.empty() ? "当前裁片" : info.pieceName))
            .arg(segLenMm_, 0, 'f', 2),
        this);
    headerLbl->setTextFormat(Qt::RichText);
    root->addWidget(headerLbl);

    // 1. Position Confirmation Group
    auto* posBox = new QGroupBox(QStringLiteral("点位置确认（距上个点 / 距下个点）"), this);
    auto* posLay = new QVBoxLayout(posBox);
    posLay->setContentsMargins(10, 10, 10, 8);
    posLay->setSpacing(6);

    auto* gl = new QGridLayout();
    gl->setSpacing(8);

    distPrevSpin_ = new QDoubleSpinBox(posBox);
    distPrevSpin_->setRange(0.0, std::max(0.0, segLenMm_));
    distPrevSpin_->setDecimals(2);
    distPrevSpin_->setSuffix(" mm");
    distPrevSpin_->setValue(std::clamp(info.distFromPrevMm, 0.0, segLenMm_));
    RichTooltipManager::instance().attach(distPrevSpin_, "add_notch");

    distNextSpin_ = new QDoubleSpinBox(posBox);
    distNextSpin_->setRange(0.0, std::max(0.0, segLenMm_));
    distNextSpin_->setDecimals(2);
    distNextSpin_->setSuffix(" mm");
    distNextSpin_->setValue(std::clamp(info.distToNextMm, 0.0, segLenMm_));
    RichTooltipManager::instance().attach(distNextSpin_, "add_notch");

    percentSpin_ = new QDoubleSpinBox(posBox);
    percentSpin_->setRange(0.0, 100.0);
    percentSpin_->setDecimals(1);
    percentSpin_->setSuffix(" %");
    percentSpin_->setValue(segLenMm_ > 1e-4 ? (info.distFromPrevMm / segLenMm_ * 100.0) : 0.0);
    RichTooltipManager::instance().attach(percentSpin_, "add_notch");

    gl->addWidget(new QLabel(QStringLiteral("距上个点 (起点):"), posBox), 0, 0);
    gl->addWidget(distPrevSpin_, 0, 1);
    gl->addWidget(new QLabel(QStringLiteral("距下个点 (终点):"), posBox), 1, 0);
    gl->addWidget(distNextSpin_, 1, 1);
    gl->addWidget(new QLabel(QStringLiteral("位置比例:"), posBox), 2, 0);
    gl->addWidget(percentSpin_, 2, 1);

    auto* quickRow = new QHBoxLayout();
    quickRow->setSpacing(4);
    auto makeQuick = [&](const QString& txt, double frac) {
        auto* b = new QPushButton(txt, posBox);
        b->setProperty("chip", true);
        b->setEnabled(!isOnExistingPoint_);
        RichTooltipManager::instance().attach(b, "add_notch");
        connect(b, &QPushButton::clicked, this, [this, frac]() {
            distPrevSpin_->setValue(segLenMm_ * frac);
        });
        quickRow->addWidget(b);
    };
    makeQuick(QStringLiteral("1/3"), 1.0 / 3.0);
    makeQuick(QStringLiteral("中点 50%"), 0.5);
    makeQuick(QStringLiteral("2/3"), 2.0 / 3.0);
    gl->addLayout(quickRow, 2, 2);

    posLay->addLayout(gl);

    insertPtChk_ = new QCheckBox(QStringLiteral("先在轮廓生成点，再在该点添加剪口"), posBox);
    insertPtChk_->setChecked(!isOnExistingPoint_ && info.pointInserted);
    RichTooltipManager::instance().attach(insertPtChk_, "add_notch");
    posLay->addWidget(insertPtChk_);

    if (isOnExistingPoint_) {
        distPrevSpin_->setEnabled(false);
        distNextSpin_->setEnabled(false);
        percentSpin_->setEnabled(false);
        insertPtChk_->setEnabled(false);
        auto* note = new QLabel(QStringLiteral("当前位于已有轮廓顶点，将直接在该点添加剪口。"), posBox);
        note->setStyleSheet("color:#64B5FF; font-size:11px;");
        posLay->addWidget(note);
    }
    root->addWidget(posBox);

    // 2. Notch Type & Size Group
    auto* propBox = new QGroupBox(QStringLiteral("剪口类型与尺寸"), this);
    auto* propRow = new QHBoxLayout(propBox);
    propRow->setContentsMargins(10, 10, 10, 8);
    propRow->setSpacing(10);

    preview_ = new NotchPreviewWidget(propBox);
    propRow->addWidget(preview_, 0, Qt::AlignCenter);

    auto* form = new QFormLayout();
    form->setSpacing(6);

    typeCombo_ = new QComboBox(propBox);
    populateNotchTypeCombo(typeCombo_);
    const int idx = typeCombo_->findData(static_cast<int>(info.notchType));
    if (idx >= 0) typeCombo_->setCurrentIndex(idx);
    RichTooltipManager::instance().attach(typeCombo_, "param_notch_type");
    form->addRow(QStringLiteral("剪口类型:"), typeCombo_);

    widthSpin_ = new QDoubleSpinBox(propBox);
    widthSpin_->setRange(0.5, 30.0);
    widthSpin_->setDecimals(2);
    widthSpin_->setSingleStep(0.5);
    widthSpin_->setSuffix(" mm");
    widthSpin_->setValue(info.widthMm);
    RichTooltipManager::instance().attach(widthSpin_, "param_notch_width");
    form->addRow(QStringLiteral("剪口宽度:"), widthSpin_);

    depthSpin_ = new QDoubleSpinBox(propBox);
    depthSpin_->setRange(0.5, 30.0);
    depthSpin_->setDecimals(2);
    depthSpin_->setSingleStep(0.5);
    depthSpin_->setSuffix(" mm");
    depthSpin_->setValue(info.depthMm);
    RichTooltipManager::instance().attach(depthSpin_, "param_notch_depth");
    form->addRow(QStringLiteral("剪口深度:"), depthSpin_);

    propRow->addLayout(form, 1);
    root->addWidget(propBox);

    saveDefaultChk_ = new QCheckBox(QStringLiteral("保存为默认剪口类型与尺寸"), this);
    RichTooltipManager::instance().attach(saveDefaultChk_, "notch_settings");
    root->addWidget(saveDefaultChk_);

    skipChk_ = new QCheckBox(QStringLiteral("本次会话不再弹出此确认框（可在「剪口设置」重新开启）"), this);
    RichTooltipManager::instance().attach(skipChk_, "notch_settings");
    root->addWidget(skipChk_);

    auto* btns = new QHBoxLayout();
    btns->addStretch(1);
    okBtn_ = new QPushButton(QStringLiteral("确定"), this);
    okBtn_->setProperty("primary", true);
    okBtn_->setDefault(true);
    cancelBtn_ = new QPushButton(QStringLiteral("取消"), this);
    RichTooltipManager::instance().attach(okBtn_, "numeric_apply");
    RichTooltipManager::instance().attach(cancelBtn_, "add_notch");
    btns->addWidget(okBtn_);
    btns->addWidget(cancelBtn_);
    root->addLayout(btns);

    connect(okBtn_, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(distPrevSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &AddNotchDialog::syncFromPrev);
    connect(distNextSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &AddNotchDialog::syncFromNext);
    connect(percentSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &AddNotchDialog::syncFromPercent);
    connect(typeCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &AddNotchDialog::updatePreview);
    connect(widthSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &AddNotchDialog::updatePreview);
    connect(depthSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &AddNotchDialog::updatePreview);

    updatePreview();
    if (!isOnExistingPoint_) {
        distPrevSpin_->setFocus();
        distPrevSpin_->selectAll();
    }
}

void AddNotchDialog::syncFromPrev() {
    if (updating_) return;
    updating_ = true;
    const double dPrev = std::clamp(distPrevSpin_->value(), 0.0, segLenMm_);
    distNextSpin_->setValue(std::max(0.0, segLenMm_ - dPrev));
    percentSpin_->setValue(segLenMm_ > 1e-4 ? (dPrev / segLenMm_ * 100.0) : 0.0);
    updating_ = false;
}

void AddNotchDialog::syncFromNext() {
    if (updating_) return;
    updating_ = true;
    const double dNext = std::clamp(distNextSpin_->value(), 0.0, segLenMm_);
    const double dPrev = std::max(0.0, segLenMm_ - dNext);
    distPrevSpin_->setValue(dPrev);
    percentSpin_->setValue(segLenMm_ > 1e-4 ? (dPrev / segLenMm_ * 100.0) : 0.0);
    updating_ = false;
}

void AddNotchDialog::syncFromPercent() {
    if (updating_) return;
    updating_ = true;
    const double pct = std::clamp(percentSpin_->value(), 0.0, 100.0);
    const double dPrev = segLenMm_ * (pct / 100.0);
    distPrevSpin_->setValue(dPrev);
    distNextSpin_->setValue(std::max(0.0, segLenMm_ - dPrev));
    updating_ = false;
}

void AddNotchDialog::updatePreview() {
    if (!preview_) return;
    preview_->setNotch(notchType(), widthSpin_->value(), depthSpin_->value());
}

double AddNotchDialog::distFromPrevMm() const { return distPrevSpin_->value(); }
bool AddNotchDialog::insertPointFirst() const { return !isOnExistingPoint_ && insertPtChk_->isChecked(); }
NotchType AddNotchDialog::notchType() const { return static_cast<NotchType>(typeCombo_->currentData().toInt()); }
double AddNotchDialog::widthMm() const { return widthSpin_->value(); }
double AddNotchDialog::depthMm() const { return depthSpin_->value(); }
bool AddNotchDialog::saveAsDefault() const { return saveDefaultChk_->isChecked(); }
bool AddNotchDialog::skipFutureDialogs() const { return skipChk_->isChecked(); }

// ============================================================
// NotchSettingsDialog
// ============================================================
NotchSettingsDialog::NotchSettingsDialog(NotchType defaultType,
                                         double defaultWidthMm,
                                         double defaultDepthMm,
                                         bool insertPointFirst,
                                         bool showConfirmDialog,
                                         QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("剪口默认设置"));
    setWindowIcon(FluentTheme::makeSvgIcon("notch", "#3AA0FF", 20));
    setFixedWidth(390);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    auto* propBox = new QGroupBox(QStringLiteral("默认剪口类型与尺寸（支持 V / U / BOX / T / I / L）"), this);
    auto* propRow = new QHBoxLayout(propBox);
    propRow->setContentsMargins(10, 10, 10, 8);
    propRow->setSpacing(10);

    preview_ = new NotchPreviewWidget(propBox);
    propRow->addWidget(preview_, 0, Qt::AlignCenter);

    auto* form = new QFormLayout();
    form->setSpacing(6);

    typeCombo_ = new QComboBox(propBox);
    populateNotchTypeCombo(typeCombo_);
    const int idx = typeCombo_->findData(static_cast<int>(defaultType));
    if (idx >= 0) typeCombo_->setCurrentIndex(idx);
    RichTooltipManager::instance().attach(typeCombo_, "param_notch_type");
    form->addRow(QStringLiteral("默认剪口类型:"), typeCombo_);

    widthSpin_ = new QDoubleSpinBox(propBox);
    widthSpin_->setRange(0.5, 30.0);
    widthSpin_->setDecimals(2);
    widthSpin_->setSingleStep(0.5);
    widthSpin_->setSuffix(" mm");
    widthSpin_->setValue(defaultWidthMm);
    RichTooltipManager::instance().attach(widthSpin_, "param_notch_width");
    form->addRow(QStringLiteral("默认宽度:"), widthSpin_);

    depthSpin_ = new QDoubleSpinBox(propBox);
    depthSpin_->setRange(0.5, 30.0);
    depthSpin_->setDecimals(2);
    depthSpin_->setSingleStep(0.5);
    depthSpin_->setSuffix(" mm");
    depthSpin_->setValue(defaultDepthMm);
    RichTooltipManager::instance().attach(depthSpin_, "param_notch_depth");
    form->addRow(QStringLiteral("默认深度:"), depthSpin_);

    propRow->addLayout(form, 1);
    root->addWidget(propBox);

    auto* optBox = new QGroupBox(QStringLiteral("添加行为"), this);
    auto* optLay = new QVBoxLayout(optBox);
    optLay->setContentsMargins(10, 8, 10, 8);
    optLay->setSpacing(6);

    insertPtChk_ = new QCheckBox(QStringLiteral("添加剪口 (N) 时先生成轮廓点再加剪口"), optBox);
    insertPtChk_->setChecked(insertPointFirst);
    RichTooltipManager::instance().attach(insertPtChk_, "notch_settings");
    optLay->addWidget(insertPtChk_);

    confirmDlgChk_ = new QCheckBox(QStringLiteral("添加剪口时弹出距离与属性确认窗口"), optBox);
    confirmDlgChk_->setChecked(showConfirmDialog);
    RichTooltipManager::instance().attach(confirmDlgChk_, "notch_settings");
    optLay->addWidget(confirmDlgChk_);
    root->addWidget(optBox);

    auto* btns = new QHBoxLayout();
    btns->addStretch(1);
    okBtn_ = new QPushButton(QStringLiteral("保存"), this);
    okBtn_->setProperty("primary", true);
    okBtn_->setDefault(true);
    cancelBtn_ = new QPushButton(QStringLiteral("取消"), this);
    RichTooltipManager::instance().attach(okBtn_, "numeric_apply");
    RichTooltipManager::instance().attach(cancelBtn_, "notch_settings");
    btns->addWidget(okBtn_);
    btns->addWidget(cancelBtn_);
    root->addLayout(btns);

    connect(okBtn_, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(typeCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &NotchSettingsDialog::updatePreview);
    connect(widthSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &NotchSettingsDialog::updatePreview);
    connect(depthSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &NotchSettingsDialog::updatePreview);

    updatePreview();
}

void NotchSettingsDialog::updatePreview() {
    if (!preview_) return;
    preview_->setNotch(notchType(), widthSpin_->value(), depthSpin_->value());
}

NotchType NotchSettingsDialog::notchType() const { return static_cast<NotchType>(typeCombo_->currentData().toInt()); }
double NotchSettingsDialog::widthMm() const { return widthSpin_->value(); }
double NotchSettingsDialog::depthMm() const { return depthSpin_->value(); }
bool NotchSettingsDialog::insertPointFirst() const { return insertPtChk_->isChecked(); }
bool NotchSettingsDialog::showConfirmDialog() const { return confirmDlgChk_->isChecked(); }

} // namespace pds::ui
