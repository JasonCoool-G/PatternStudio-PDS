#include "pds_ui/line_style_dialog.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace pds::ui {

using pds::guide::RichTooltipManager;

namespace {

int clampStyleInt(int v) {
    return std::clamp(v, static_cast<int>(CadPenStyle::Solid),
                      static_cast<int>(CadPenStyle::DashDotDot));
}

double clampWidth(double w) {
    return std::clamp(w, 0.35, 5.0);
}

void hashBytes(uint64_t& h, const void* data, size_t n) {
    const auto* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n; ++i) {
        h ^= static_cast<uint64_t>(p[i]);
        h *= 1099511628211ull;
    }
}

void hashSpec(uint64_t& h, const CadLineSpec& s) {
    const int st = static_cast<int>(s.style);
    const int w = qRound(s.widthPx * 100.0);
    hashBytes(h, &st, sizeof(st));
    hashBytes(h, &w, sizeof(w));
}

void loadSpec(QSettings& settings, const QString& key, CadLineSpec& spec) {
    spec.style = static_cast<CadPenStyle>(
        clampStyleInt(settings.value(key + QStringLiteral("Style"),
                                     static_cast<int>(spec.style)).toInt()));
    spec.widthPx = clampWidth(
        settings.value(key + QStringLiteral("Width"), spec.widthPx).toDouble());
}

void saveSpec(QSettings& settings, const QString& key, const CadLineSpec& spec) {
    settings.setValue(key + QStringLiteral("Style"), static_cast<int>(spec.style));
    settings.setValue(key + QStringLiteral("Width"), spec.widthPx);
}

} // namespace

CadLineStyleConfig CadLineStyleConfig::autoCadFine() {
    CadLineStyleConfig c;
    c.primaryOutline = {CadPenStyle::Solid, 1.0};
    c.seamLine       = {CadPenStyle::FineDash, 0.9};
    c.internalLine   = {CadPenStyle::Solid, 0.85};
    c.dartLine       = {CadPenStyle::DashDot, 0.9};
    c.grainline      = {CadPenStyle::Solid, 0.85};
    c.notchLine      = {CadPenStyle::Solid, 1.05};
    c.drillLine      = {CadPenStyle::Solid, 0.9};
    c.dashScale      = 1.0;
    return c;
}

CadLineStyleConfig CadLineStyleConfig::standardDefault() {
    CadLineStyleConfig c;
    c.primaryOutline = {CadPenStyle::Solid, 1.8};
    c.seamLine       = {CadPenStyle::StandardDash, 1.4};
    c.internalLine   = {CadPenStyle::Solid, 1.1};
    c.dartLine       = {CadPenStyle::DashDot, 1.15};
    c.grainline      = {CadPenStyle::Solid, 1.25};
    c.notchLine      = {CadPenStyle::Solid, 1.5};
    c.drillLine      = {CadPenStyle::Solid, 1.25};
    c.dashScale      = 1.0;
    return c;
}

CadLineStyleConfig CadLineStyleConfig::presentationBold() {
    CadLineStyleConfig c;
    c.primaryOutline = {CadPenStyle::Solid, 2.4};
    c.seamLine       = {CadPenStyle::StandardDash, 1.8};
    c.internalLine   = {CadPenStyle::Solid, 1.4};
    c.dartLine       = {CadPenStyle::DashDot, 1.4};
    c.grainline      = {CadPenStyle::Solid, 1.5};
    c.notchLine      = {CadPenStyle::Solid, 1.9};
    c.drillLine      = {CadPenStyle::Solid, 1.5};
    c.dashScale      = 1.1;
    return c;
}

uint64_t CadLineStyleConfig::hash() const {
    uint64_t h = 14695981039346656037ull;
    hashSpec(h, primaryOutline);
    hashSpec(h, seamLine);
    hashSpec(h, internalLine);
    hashSpec(h, dartLine);
    hashSpec(h, grainline);
    hashSpec(h, notchLine);
    hashSpec(h, drillLine);
    const int ds = qRound(dashScale * 100.0);
    hashBytes(h, &ds, sizeof(ds));
    return h;
}

void CadLineStyleConfig::loadFromSettings() {
    QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
    settings.beginGroup(QStringLiteral("lineStyle"));
    loadSpec(settings, QStringLiteral("primaryOutline"), primaryOutline);
    loadSpec(settings, QStringLiteral("seamLine"), seamLine);
    loadSpec(settings, QStringLiteral("internalLine"), internalLine);
    loadSpec(settings, QStringLiteral("dartLine"), dartLine);
    loadSpec(settings, QStringLiteral("grainline"), grainline);
    loadSpec(settings, QStringLiteral("notchLine"), notchLine);
    loadSpec(settings, QStringLiteral("drillLine"), drillLine);
    dashScale = std::clamp(settings.value(QStringLiteral("dashScale"), dashScale).toDouble(), 0.50, 2.50);
    settings.endGroup();
}

void CadLineStyleConfig::saveToSettings() const {
    QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
    settings.beginGroup(QStringLiteral("lineStyle"));
    saveSpec(settings, QStringLiteral("primaryOutline"), primaryOutline);
    saveSpec(settings, QStringLiteral("seamLine"), seamLine);
    saveSpec(settings, QStringLiteral("internalLine"), internalLine);
    saveSpec(settings, QStringLiteral("dartLine"), dartLine);
    saveSpec(settings, QStringLiteral("grainline"), grainline);
    saveSpec(settings, QStringLiteral("notchLine"), notchLine);
    saveSpec(settings, QStringLiteral("drillLine"), drillLine);
    settings.setValue(QStringLiteral("dashScale"), dashScale);
    settings.endGroup();
    settings.sync();
}

QPen buildCosmeticPen(const QColor& color,
                      const CadLineSpec& spec,
                      double dashScale,
                      bool forceSolid,
                      double widthDeltaPx) {
    const double w = clampWidth(spec.widthPx + widthDeltaPx);
    QPen pen(color, w);
    pen.setCosmetic(true);
    pen.setJoinStyle(Qt::RoundJoin);

    if (forceSolid || spec.style == CadPenStyle::Solid) {
        pen.setStyle(Qt::SolidLine);
        pen.setCapStyle(Qt::RoundCap);
        return pen;
    }

    const double s = std::clamp(dashScale, 0.50, 2.50);
    QVector<qreal> pxPattern;
    switch (spec.style) {
        case CadPenStyle::FineDash:
            pxPattern = {3.4 * s, 2.3 * s};
            break;
        case CadPenStyle::StandardDash:
            pxPattern = {7.5 * s, 4.5 * s};
            break;
        case CadPenStyle::Dot:
            pxPattern = {1.5 * s, 2.4 * s};
            break;
        case CadPenStyle::DashDot:
            pxPattern = {6.5 * s, 2.5 * s, 1.6 * s, 2.5 * s};
            break;
        case CadPenStyle::DashDotDot:
            pxPattern = {6.5 * s, 2.2 * s, 1.5 * s, 2.0 * s, 1.5 * s, 2.2 * s};
            break;
        case CadPenStyle::Solid:
        default:
            pen.setStyle(Qt::SolidLine);
            pen.setCapStyle(Qt::RoundCap);
            return pen;
    }

    // Qt's custom dash pattern is specified in multiples of pen width.
    // Convert desired screen-pixel lengths into pen-width units.
    const double denom = std::max(0.5, w);
    QVector<qreal> unitPattern;
    unitPattern.reserve(pxPattern.size());
    for (qreal lenPx : pxPattern) {
        unitPattern.append(std::max<qreal>(0.5, lenPx / denom));
    }
    pen.setStyle(Qt::CustomDashLine);
    pen.setCapStyle(Qt::FlatCap);
    pen.setDashPattern(unitPattern);
    return pen;
}

void populateCadPenStyleCombo(QComboBox* combo) {
    if (!combo) return;
    combo->clear();
    combo->addItem(QStringLiteral("实线 (Solid)"),            static_cast<int>(CadPenStyle::Solid));
    combo->addItem(QStringLiteral("细密虚线 (Fine Dash)"),     static_cast<int>(CadPenStyle::FineDash));
    combo->addItem(QStringLiteral("标准虚线 (Dash)"),          static_cast<int>(CadPenStyle::StandardDash));
    combo->addItem(QStringLiteral("点线 (Dot)"),               static_cast<int>(CadPenStyle::Dot));
    combo->addItem(QStringLiteral("点划线 (Dash-Dot)"),        static_cast<int>(CadPenStyle::DashDot));
    combo->addItem(QStringLiteral("双点划线 (Dash-Dot-Dot)"),  static_cast<int>(CadPenStyle::DashDotDot));
}

// ============================================================
// LineStylePreviewWidget
// ============================================================
LineStylePreviewWidget::LineStylePreviewWidget(bool darkTheme, QWidget* parent)
    : QWidget(parent), darkTheme_(darkTheme) {
    setMinimumHeight(148);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void LineStylePreviewWidget::setConfig(const CadLineStyleConfig& cfg) {
    cfg_ = cfg;
    update();
}

void LineStylePreviewWidget::setDarkTheme(bool dark) {
    darkTheme_ = dark;
    update();
}

void LineStylePreviewWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor bg = darkTheme_ ? QColor("#1B2028") : QColor("#FFFFFF");
    const QColor gridCol = darkTheme_ ? QColor(255, 255, 255, 16) : QColor(0, 0, 0, 14);
    const QColor borderCol = darkTheme_ ? QColor("#3D4552") : QColor("#D1D1D1");
    const QColor labelCol = darkTheme_ ? QColor("#A9B5C4") : QColor("#5A6572");

    p.setPen(QPen(borderCol, 1.0));
    p.setBrush(bg);
    p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 6.0, 6.0);

    // Subtle AutoCAD-like preview grid
    p.setPen(QPen(gridCol, 1.0));
    for (int x = 20; x < width() - 1; x += 20) p.drawLine(x, 1, x, height() - 2);
    for (int y = 20; y < height() - 1; y += 20) p.drawLine(1, y, width() - 2, y);

    const qreal left = 26.0;
    const qreal top = 26.0;
    const qreal pieceW = std::clamp(width() * 0.50, 180.0, 290.0);
    const qreal pieceH = height() - 52.0;

    // Sample garment piece polygon (net outline + seam allowance)
    QPolygonF sewPoly;
    sewPoly << QPointF(left, top)
            << QPointF(left + pieceW * 0.62, top)
            << QPointF(left + pieceW * 0.90, top + pieceH * 0.34)
            << QPointF(left + pieceW, top + pieceH)
            << QPointF(left, top + pieceH);

    QPolygonF cutPoly;
    cutPoly << QPointF(left - 10.0, top - 10.0)
            << QPointF(left + pieceW * 0.64, top - 10.0)
            << QPointF(left + pieceW * 0.95, top + pieceH * 0.30)
            << QPointF(left + pieceW + 11.0, top + pieceH + 10.0)
            << QPointF(left - 10.0, top + pieceH + 10.0);

    // Light translucent fill inside piece
    p.setPen(Qt::NoPen);
    p.setBrush(darkTheme_ ? QColor(58, 160, 255, 28) : QColor(15, 108, 189, 20));
    p.drawPolygon(sewPoly);

    // Outer seam allowance
    const QColor seamCol = darkTheme_ ? QColor("#FF8C5A") : QColor("#D83B01");
    p.setBrush(Qt::NoBrush);
    p.setPen(buildCosmeticPen(seamCol, cfg_.seamLine, cfg_.dashScale));
    p.drawPolygon(cutPoly);

    // Primary net outline
    const QColor primCol = darkTheme_ ? QColor("#58A6FF") : QColor("#0F6CBD");
    p.setPen(buildCosmeticPen(primCol, cfg_.primaryOutline, cfg_.dashScale));
    p.drawPolygon(sewPoly);

    // Internal line
    const QColor intCol = darkTheme_ ? QColor("#7CC4FF") : QColor("#2B6CB0");
    p.setPen(buildCosmeticPen(intCol, cfg_.internalLine, cfg_.dashScale));
    p.drawLine(QPointF(left + 18.0, top + pieceH * 0.66),
               QPointF(left + pieceW * 0.56, top + pieceH * 0.66));

    // Dart / pleat line
    const QColor dartCol = darkTheme_ ? QColor("#D2A8FF") : QColor("#7A3E9D");
    p.setPen(buildCosmeticPen(dartCol, cfg_.dartLine, cfg_.dashScale));
    const QPointF dartTip(left + pieceW * 0.42, top + pieceH * 0.46);
    p.drawLine(QPointF(left + pieceW * 0.32, top + pieceH), dartTip);
    p.drawLine(QPointF(left + pieceW * 0.52, top + pieceH), dartTip);

    // Grainline with arrows
    const QColor gCol = darkTheme_ ? QColor(124, 196, 255, 210) : QColor(15, 108, 189, 190);
    p.setPen(buildCosmeticPen(gCol, cfg_.grainline, cfg_.dashScale));
    const QPointF gs(left + 32.0, top + 14.0);
    const QPointF ge(left + 32.0, top + pieceH - 14.0);
    p.drawLine(gs, ge);
    p.drawLine(gs, gs + QPointF(-4, 6));
    p.drawLine(gs, gs + QPointF(4, 6));
    p.drawLine(ge, ge + QPointF(-4, -6));
    p.drawLine(ge, ge + QPointF(4, -6));

    // V-Notch on top edge
    const QColor notchCol = darkTheme_ ? QColor("#FFB347") : QColor("#CA5010");
    p.setPen(buildCosmeticPen(notchCol, cfg_.notchLine, cfg_.dashScale));
    const QPointF nx(left + pieceW * 0.32, top);
    p.drawLine(nx + QPointF(-4.5, 0.0), nx + QPointF(0.0, 9.0));
    p.drawLine(nx + QPointF(4.5, 0.0), nx + QPointF(0.0, 9.0));

    // Drill hole near dart tip
    const QColor drillCol = darkTheme_ ? QColor("#FF7675") : QColor("#C42B1C");
    p.setPen(buildCosmeticPen(drillCol, cfg_.drillLine, cfg_.dashScale));
    const QPointF dh(dartTip.x(), dartTip.y() - 10.0);
    p.drawEllipse(dh, 4.0, 4.0);
    p.drawLine(dh + QPointF(-6, 0), dh + QPointF(6, 0));
    p.drawLine(dh + QPointF(0, -6), dh + QPointF(0, 6));

    // Right-side legend swatches
    const qreal lx = left + pieceW + 30.0;
    if (lx + 90.0 < width()) {
        QFont lf = font();
        lf.setPointSizeF(9.0);
        p.setFont(lf);

        struct LegendItem {
            QString label;
            QColor color;
            CadLineSpec spec;
        };
        const LegendItem items[] = {
            {QStringLiteral("主轮廓线"), primCol,  cfg_.primaryOutline},
            {QStringLiteral("缝份线"),   seamCol,  cfg_.seamLine},
            {QStringLiteral("内部线"),   intCol,   cfg_.internalLine},
            {QStringLiteral("省道/褶裥"), dartCol,  cfg_.dartLine},
            {QStringLiteral("布纹线"),   gCol,     cfg_.grainline},
            {QStringLiteral("剪口线"),   notchCol, cfg_.notchLine},
            {QStringLiteral("钻孔/钮位"), drillCol, cfg_.drillLine},
        };
        qreal y = 20.0;
        for (const auto& it : items) {
            p.setPen(buildCosmeticPen(it.color, it.spec, cfg_.dashScale));
            p.drawLine(QPointF(lx, y), QPointF(lx + 46.0, y));
            p.setPen(labelCol);
            p.drawText(QRectF(lx + 54.0, y - 9.0, width() - lx - 60.0, 18.0),
                       Qt::AlignVCenter | Qt::AlignLeft, it.label);
            y += 18.0;
        }
    }
}

// ============================================================
// LineStyleSettingsDialog
// ============================================================
LineStyleSettingsDialog::LineStyleSettingsDialog(const CadLineStyleConfig& current,
                                                 bool darkTheme,
                                                 QWidget* parent)
    : QDialog(parent), cfg_(current) {
    setWindowTitle(QStringLiteral("线型与线宽设置"));
    setModal(true);
    setMinimumWidth(520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    preview_ = new LineStylePreviewWidget(darkTheme, this);
    preview_->setConfig(cfg_);
    root->addWidget(preview_);

    // Preset row
    auto* presetRow = new QHBoxLayout();
    presetRow->setSpacing(8);
    auto* presetLbl = new QLabel(QStringLiteral("快捷预设："), this);
    presetRow->addWidget(presetLbl);

    presetAutoCadBtn_ = new QPushButton(QStringLiteral("AutoCAD 极细默认"), this);
    presetStandardBtn_ = new QPushButton(QStringLiteral("经典标准"), this);
    presetBoldBtn_ = new QPushButton(QStringLiteral("演示加粗"), this);
    presetRow->addWidget(presetAutoCadBtn_);
    presetRow->addWidget(presetStandardBtn_);
    presetRow->addWidget(presetBoldBtn_);
    presetRow->addStretch(1);
    root->addLayout(presetRow);

    RichTooltipManager::instance().attach(presetAutoCadBtn_, "line_style_settings");
    RichTooltipManager::instance().attach(presetStandardBtn_, "line_style_settings");
    RichTooltipManager::instance().attach(presetBoldBtn_, "line_style_settings");

    connect(presetAutoCadBtn_, &QPushButton::clicked, this, [this]() {
        applyPreset(CadLineStyleConfig::autoCadFine());
    });
    connect(presetStandardBtn_, &QPushButton::clicked, this, [this]() {
        applyPreset(CadLineStyleConfig::standardDefault());
    });
    connect(presetBoldBtn_, &QPushButton::clicked, this, [this]() {
        applyPreset(CadLineStyleConfig::presentationBold());
    });

    // Category table
    auto* group = new QGroupBox(QStringLiteral("各线型与线宽自定义（像素线宽 · 缩放视图时保持恒定清晰）"), this);
    auto* grid = new QGridLayout(group);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);

    auto makeHeader = [group](const QString& txt) {
        auto* l = new QLabel(txt, group);
        QFont f = l->font();
        f.setBold(true);
        l->setFont(f);
        return l;
    };
    grid->addWidget(makeHeader(QStringLiteral("线条类别")), 0, 0);
    grid->addWidget(makeHeader(QStringLiteral("线型")), 0, 1);
    grid->addWidget(makeHeader(QStringLiteral("线宽 (px)")), 0, 2);

    const QString labels[7] = {
        QStringLiteral("主轮廓线"),
        QStringLiteral("缝份线 (外/内缝边)"),
        QStringLiteral("内部线"),
        QStringLiteral("省道 / 褶裥线"),
        QStringLiteral("布纹线"),
        QStringLiteral("剪口线"),
        QStringLiteral("钻孔 / 钮位"),
    };

    for (int i = 0; i < 7; ++i) {
        auto* lbl = new QLabel(labels[i], group);
        auto* combo = new QComboBox(group);
        populateCadPenStyleCombo(combo);
        combo->setMinimumWidth(180);

        auto* spin = new QDoubleSpinBox(group);
        spin->setRange(0.40, 4.00);
        spin->setSingleStep(0.10);
        spin->setDecimals(2);
        spin->setSuffix(QStringLiteral(" px"));
        spin->setFixedWidth(96);

        RichTooltipManager::instance().attach(combo, "line_style_settings");
        RichTooltipManager::instance().attach(spin, "line_style_settings");

        connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
            if (!updating_) syncConfigFromWidgets();
        });
        connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) {
            if (!updating_) syncConfigFromWidgets();
        });

        rows_[i] = {combo, spin};
        grid->addWidget(lbl, i + 1, 0);
        grid->addWidget(combo, i + 1, 1);
        grid->addWidget(spin, i + 1, 2);
    }

    // Global dash scale row
    auto* dashLbl = new QLabel(QStringLiteral("虚线密度倍率"), group);
    dashScaleSpin_ = new QDoubleSpinBox(group);
    dashScaleSpin_->setRange(0.50, 2.50);
    dashScaleSpin_->setSingleStep(0.10);
    dashScaleSpin_->setDecimals(2);
    dashScaleSpin_->setSuffix(QStringLiteral(" x"));
    dashScaleSpin_->setFixedWidth(96);
    RichTooltipManager::instance().attach(dashScaleSpin_, "line_style_settings");
    connect(dashScaleSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) {
        if (!updating_) syncConfigFromWidgets();
    });

    auto* dashHint = new QLabel(QStringLiteral("数值越小，虚线越细密（默认 1.00 x）"), group);
    dashHint->setStyleSheet(QStringLiteral("color:#8A94A6;font-size:11px;"));

    grid->addWidget(dashLbl, 8, 0);
    grid->addWidget(dashHint, 8, 1);
    grid->addWidget(dashScaleSpin_, 8, 2);
    grid->setColumnStretch(1, 1);

    root->addWidget(group);

    // Bottom buttons
    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    cancelBtn_ = new QPushButton(QStringLiteral("取消"), this);
    okBtn_ = new QPushButton(QStringLiteral("确定"), this);
    okBtn_->setDefault(true);
    okBtn_->setStyleSheet(QStringLiteral(
        "QPushButton{background:#0F6CBD;color:#FFFFFF;border:none;border-radius:4px;padding:6px 18px;font-weight:600;}"
        "QPushButton:hover{background:#115EA3;}"));
    RichTooltipManager::instance().attach(cancelBtn_, "line_style_settings");
    RichTooltipManager::instance().attach(okBtn_, "line_style_settings");

    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(okBtn_, &QPushButton::clicked, this, &QDialog::accept);
    btnRow->addWidget(cancelBtn_);
    btnRow->addWidget(okBtn_);
    root->addLayout(btnRow);

    syncWidgetsFromConfig();
}

void LineStyleSettingsDialog::syncWidgetsFromConfig() {
    updating_ = true;
    const CadLineSpec* specs[7] = {
        &cfg_.primaryOutline,
        &cfg_.seamLine,
        &cfg_.internalLine,
        &cfg_.dartLine,
        &cfg_.grainline,
        &cfg_.notchLine,
        &cfg_.drillLine,
    };
    for (int i = 0; i < 7; ++i) {
        const int idx = rows_[i].styleCombo->findData(static_cast<int>(specs[i]->style));
        if (idx >= 0) rows_[i].styleCombo->setCurrentIndex(idx);
        rows_[i].widthSpin->setValue(specs[i]->widthPx);
    }
    dashScaleSpin_->setValue(cfg_.dashScale);
    updating_ = false;
    if (preview_) preview_->setConfig(cfg_);
}

void LineStyleSettingsDialog::syncConfigFromWidgets() {
    CadLineSpec* specs[7] = {
        &cfg_.primaryOutline,
        &cfg_.seamLine,
        &cfg_.internalLine,
        &cfg_.dartLine,
        &cfg_.grainline,
        &cfg_.notchLine,
        &cfg_.drillLine,
    };
    for (int i = 0; i < 7; ++i) {
        specs[i]->style = static_cast<CadPenStyle>(
            clampStyleInt(rows_[i].styleCombo->currentData().toInt()));
        specs[i]->widthPx = clampWidth(rows_[i].widthSpin->value());
    }
    cfg_.dashScale = std::clamp(dashScaleSpin_->value(), 0.50, 2.50);
    if (preview_) preview_->setConfig(cfg_);
}

void LineStyleSettingsDialog::applyPreset(const CadLineStyleConfig& preset) {
    cfg_ = preset;
    syncWidgetsFromConfig();
}

} // namespace pds::ui
