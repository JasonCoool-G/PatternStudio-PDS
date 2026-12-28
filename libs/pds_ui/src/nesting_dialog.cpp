#include "pds_ui/nesting_dialog.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_guide/rich_tooltip.hpp"
#include "pds_nesting/nesting_exporter.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace pds::ui {

using pds::guide::RichTooltipManager;
using pds::nesting::BatchExportOptions;
using pds::nesting::FabricNestConfig;
using pds::nesting::FabricNestResult;
using pds::nesting::NestingEngine;
using pds::nesting::NestingExporter;
using pds::nesting::NestingMode;

class NestingPreviewCanvas : public QWidget {
public:
    explicit NestingPreviewCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(460, 320);
        setAttribute(Qt::WA_OpaquePaintEvent, true);
    }

    void setResult(const FabricNestResult* res) {
        result_ = res;
        fitAll();
    }

    void fitAll() {
        if (!result_ || result_->fabricWidthMm <= 1.0) {
            zoom_ = 0.25;
            offset_ = QPointF(24, 24);
            update();
            return;
        }
        const double len = std::max(600.0, std::max(result_->usedLengthMm, result_->maxLengthMm * 0.6));
        const double w = result_->fabricWidthMm;
        const double sx = std::max(40.0, width() - 48.0) / len;
        const double sy = std::max(40.0, height() - 48.0) / w;
        zoom_ = std::clamp(std::min(sx, sy), 0.03, 5.0);
        offset_ = QPointF((width() - len * zoom_) * 0.5, (height() - w * zoom_) * 0.5);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor("#F8F9FA"));
        p.setRenderHint(QPainter::Antialiasing, true);

        if (!result_ || result_->placements.empty()) {
            p.setPen(QColor("#605E5C"));
            QFont f = font(); f.setPointSize(11); p.setFont(f);
            p.drawText(rect(), Qt::AlignCenter, QStringLiteral("点击“开始自动排料”生成面料排版预览"));
            return;
        }

        const double len = std::max(result_->usedLengthMm, 100.0);
        const double maxL = std::max(len, result_->maxLengthMm);
        const double w = result_->fabricWidthMm;

        // Draw max fabric roll background
        const QRectF maxRect(offset_.x(), offset_.y(), maxL * zoom_, w * zoom_);
        p.setPen(QPen(QColor("#C8C6C4"), 1.0, Qt::DashLine));
        p.setBrush(QColor("#FFFFFF"));
        p.drawRect(maxRect);

        // Draw used length zone
        const QRectF usedRect(offset_.x(), offset_.y(), len * zoom_, w * zoom_);
        p.setPen(QPen(QColor("#0F6CBD"), 1.6));
        p.setBrush(QColor(15, 108, 189, 10));
        p.drawRect(usedRect);

        // Subtle palette for sets
        static const QColor kPalette[] = {
            QColor(214, 234, 250, 210), QColor(217, 240, 225, 210),
            QColor(253, 236, 208, 210), QColor(235, 223, 248, 210),
            QColor(252, 224, 224, 210), QColor(214, 242, 242, 210)
        };
        static const QColor kBorder[] = {
            QColor("#0F6CBD"), QColor("#107C10"),
            QColor("#CA5010"), QColor("#7A3E9D"),
            QColor("#C42B1C"), QColor("#008272")
        };

        auto toScr = [&](const pds::geo::Vec2& v) {
            return QPointF(offset_.x() + v.x * zoom_, offset_.y() + (w - v.y) * zoom_);
        };

        for (const auto& pp : result_->placements) {
            const int ci = std::abs(pp.setIndex - 1) % 6;
            QPolygonF cutPoly;
            cutPoly.reserve(static_cast<int>(pp.worldCutPolygon.size()));
            for (const auto& pt : pp.worldCutPolygon) cutPoly.append(toScr(pt));
            p.setPen(QPen(kBorder[ci], 1.1));
            p.setBrush(kPalette[ci]);
            p.drawPolygon(cutPoly);

            if (pp.worldSewPolygon.size() >= 3 && pp.bbox.width() * zoom_ > 32.0) {
                QPolygonF sewPoly;
                sewPoly.reserve(static_cast<int>(pp.worldSewPolygon.size()));
                for (const auto& pt : pp.worldSewPolygon) sewPoly.append(toScr(pt));
                p.setPen(QPen(kBorder[ci].darker(115), 0.7, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawPolygon(sewPoly);
            }

            const QRectF scrBB(toScr({pp.bbox.minX, pp.bbox.maxY}), toScr({pp.bbox.maxX, pp.bbox.minY}));
            if (scrBB.width() > 38.0 && scrBB.height() > 16.0) {
                QFont lf = font();
                lf.setPointSizeF(std::clamp(scrBB.height() * 0.28, 7.0, 9.5));
                lf.setBold(true);
                p.setFont(lf);
                const QString lbl = (scrBB.height() > 36.0)
                    ? QString("%1\n#%2%3")
                          .arg(QString::fromStdString(pp.pieceName))
                          .arg(pp.setIndex)
                          .arg(pp.mirrored ? QStringLiteral("R") : QString())
                    : QString("%1 #%2%3")
                          .arg(QString::fromStdString(pp.pieceName))
                          .arg(pp.setIndex)
                          .arg(pp.mirrored ? QStringLiteral("R") : QString());
                const QFontMetricsF fm(lf);
                const QRectF textRect = fm.boundingRect(scrBB, Qt::AlignCenter, lbl).adjusted(-4, -1, 4, 1);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(255, 255, 255, 195));
                p.drawRoundedRect(textRect, 3.0, 3.0);
                p.setPen(QColor("#1B1A19"));
                p.drawText(scrBB, Qt::AlignCenter, lbl);
            }
        }

        // Dimension caption
        p.setPen(QColor("#323130"));
        QFont df = font(); df.setPointSizeF(8.5); p.setFont(df);
        p.drawText(QPointF(offset_.x(), offset_.y() - 6),
                   QStringLiteral("已用 %1 m / 幅宽 %2 cm")
                       .arg(result_->usedLengthMm / 1000.0, 0, 'f', 2)
                       .arg(result_->fabricWidthMm / 10.0, 0, 'f', 1));
    }

    void resizeEvent(QResizeEvent*) override { fitAll(); }
    void wheelEvent(QWheelEvent* e) override {
        const double f = (e->angleDelta().y() > 0) ? 1.15 : (1.0 / 1.15);
        const QPointF p = e->position();
        offset_ = p - (p - offset_) * f;
        zoom_ = std::clamp(zoom_ * f, 0.03, 5.0);
        update();
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton || e->button() == Qt::MiddleButton) {
            drag_ = true; last_ = e->position();
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!drag_) return;
        offset_ += (e->position() - last_);
        last_ = e->position();
        update();
    }
    void mouseReleaseEvent(QMouseEvent*) override { drag_ = false; }

private:
    const FabricNestResult* result_ = nullptr;
    double zoom_ = 0.25;
    QPointF offset_{24, 24};
    bool drag_ = false;
    QPointF last_;
};

// ============================================================
// NestingDialog
// ============================================================
NestingDialog::NestingDialog(const pds::geo::PatternDocument& doc, QWidget* parent)
    : QDialog(parent), doc_(doc) {
    setWindowTitle(QStringLiteral("分面料自动排料与导出 — %1").arg(QString::fromStdString(doc_.styleName)));
    setWindowIcon(FluentTheme::makeSvgIcon("nesting", "#0F6CBD", 24));
    resize(1120, 720);
    buildUi();
}

NestingDialog::~NestingDialog() {
    cancelNesting();
    joinWorker();
}

void NestingDialog::joinWorker() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

void NestingDialog::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);

    // Header
    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("多面料自动排料与绘图仪导出"), this);
    title->setStyleSheet("font-size:15px;font-weight:700;color:#1B1A19;");
    hdr->addWidget(title);
    auto* hint = new QLabel(QStringLiteral("  按主布 / 里布 / 粘合衬等面料分组独立排版，严格遵循布纹方向与0重叠校验"), this);
    hint->setStyleSheet("color:#605E5C;font-size:11.5px;");
    hdr->addWidget(hint);
    hdr->addStretch(1);
    root->addLayout(hdr);

    // Main splitter
    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // Left: per-fabric tabs
    auto* leftPane = new QWidget(splitter);
    auto* lvl = new QVBoxLayout(leftPane);
    lvl->setContentsMargins(0, 0, 6, 0);
    fabricTabs_ = new QTabWidget(leftPane);
    fabricTabs_->setObjectName("NestingTabs");

    auto fabrics = NestingEngine::listFabricTypes(doc_);
    if (fabrics.empty()) fabrics.push_back("主布");
    for (const auto& f : fabrics) {
        fabricTabs_->addTab(createFabricTab(f), QString::fromStdString(f));
    }
    connect(fabricTabs_, &QTabWidget::currentChanged, this, [this](int) {
        updatePreviewForCurrentTab();
    });
    lvl->addWidget(fabricTabs_, 1);
    leftPane->setMaximumWidth(380);
    splitter->addWidget(leftPane);

    // Right: preview + stats
    auto* rightPane = new QWidget(splitter);
    auto* rvl = new QVBoxLayout(rightPane);
    rvl->setContentsMargins(6, 0, 0, 0);
    rvl->setSpacing(6);

    summaryLabel_ = new QLabel(QStringLiteral("利用率: --%  |  用布: -- m  |  余布: -- m  |  完成套数: --  |  重叠: --"), rightPane);
    summaryLabel_->setObjectName("BadgeBlue");
    summaryLabel_->setMinimumHeight(26);
    rvl->addWidget(summaryLabel_);

    preview_ = new NestingPreviewCanvas(rightPane);
    rvl->addWidget(preview_, 1);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    // Progress + run controls
    auto* runRow = new QHBoxLayout();
    progressBar_ = new QProgressBar(this);
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
    progressBar_->setFixedWidth(240);
    runRow->addWidget(progressBar_);

    statusLabel_ = new QLabel(QStringLiteral("就绪"), this);
    statusLabel_->setStyleSheet("color:#605E5C;");
    runRow->addWidget(statusLabel_, 1);

    startBtn_ = new QPushButton(FluentTheme::makeSvgIcon("nesting", "#FFFFFF", 16), QStringLiteral("开始自动排料"), this);
    startBtn_->setProperty("primary", true);
    RichTooltipManager::instance().attach(startBtn_, "nest_start");
    connect(startBtn_, &QPushButton::clicked, this, &NestingDialog::startNesting);
    runRow->addWidget(startBtn_);

    cancelBtn_ = new QPushButton(QStringLiteral("取消"), this);
    cancelBtn_->setEnabled(false);
    RichTooltipManager::instance().attach(cancelBtn_, "nest_cancel");
    connect(cancelBtn_, &QPushButton::clicked, this, &NestingDialog::cancelNesting);
    runRow->addWidget(cancelBtn_);
    root->addLayout(runRow);

    // Export group
    auto* expBox = new QGroupBox(QStringLiteral("按面料批量导出 (.plt / .dxf)"), this);
    auto* ehl = new QHBoxLayout(expBox);
    ehl->setSpacing(8);

    exportPltCheck_ = new QCheckBox(QStringLiteral("导出 .plt"), expBox);
    exportPltCheck_->setChecked(true);
    RichTooltipManager::instance().attach(exportPltCheck_, "nest_export_plt");
    ehl->addWidget(exportPltCheck_);

    exportDxfCheck_ = new QCheckBox(QStringLiteral("导出 .dxf"), expBox);
    exportDxfCheck_->setChecked(true);
    RichTooltipManager::instance().attach(exportDxfCheck_, "nest_export_dxf");
    ehl->addWidget(exportDxfCheck_);

    dxfFormatCombo_ = new QComboBox(expBox);
    dxfFormatCombo_->addItem(QStringLiteral("通用 AutoCAD DXF"), static_cast<int>(pds::io::DxfExportFormat::GenericAutoCad));
    dxfFormatCombo_->addItem(QStringLiteral("行业标准 AAMA DXF"), static_cast<int>(pds::io::DxfExportFormat::Aama));
    RichTooltipManager::instance().attach(dxfFormatCombo_, "nest_dxf_format");
    ehl->addWidget(dxfFormatCombo_);

    exportReportCheck_ = new QCheckBox(QStringLiteral("导出报告"), expBox);
    exportReportCheck_->setChecked(true);
    RichTooltipManager::instance().attach(exportReportCheck_, "nest_export_report");
    ehl->addWidget(exportReportCheck_);

    outDirEdit_ = new QLineEdit(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + "/PatternStudio_Export", expBox);
    RichTooltipManager::instance().attach(outDirEdit_, "nest_output_dir");
    ehl->addWidget(outDirEdit_, 1);

    browseBtn_ = new QPushButton(QStringLiteral("浏览..."), expBox);
    RichTooltipManager::instance().attach(browseBtn_, "nest_browse_dir");
    connect(browseBtn_, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("选择导出目录"), outDirEdit_->text());
        if (!dir.isEmpty()) outDirEdit_->setText(dir);
    });
    ehl->addWidget(browseBtn_);

    exportBtn_ = new QPushButton(FluentTheme::makeSvgIcon("export_dxf", "#FFFFFF", 16), QStringLiteral("一键分面料导出"), expBox);
    exportBtn_->setProperty("primary", true);
    RichTooltipManager::instance().attach(exportBtn_, "nest_batch_export");
    connect(exportBtn_, &QPushButton::clicked, this, &NestingDialog::onBatchExport);
    ehl->addWidget(exportBtn_);

    root->addWidget(expBox);
}

QWidget* NestingDialog::createFabricTab(const std::string& fabricType) {
    auto* page = new QWidget(this);
    auto* vl = new QVBoxLayout(page);
    vl->setContentsMargins(10, 10, 10, 10);
    vl->setSpacing(8);

    FabricTabWidgets tw;
    tw.fabricType = fabricType;

    auto* form = new QFormLayout();
    form->setSpacing(8);

    tw.widthSpin = new QDoubleSpinBox(page);
    tw.widthSpin->setRange(200.0, 4000.0);
    tw.widthSpin->setValue(1500.0);
    tw.widthSpin->setSuffix(" mm");
    RichTooltipManager::instance().attach(tw.widthSpin, "nest_fabric_width");
    form->addRow(QStringLiteral("面料幅宽:"), tw.widthSpin);

    tw.maxLenSpin = new QDoubleSpinBox(page);
    tw.maxLenSpin->setRange(500.0, 50000.0);
    tw.maxLenSpin->setValue(3500.0);
    tw.maxLenSpin->setSuffix(" mm");
    RichTooltipManager::instance().attach(tw.maxLenSpin, "nest_max_length");
    form->addRow(QStringLiteral("可用布长:"), tw.maxLenSpin);

    tw.marginSpin = new QDoubleSpinBox(page);
    tw.marginSpin->setRange(0.0, 100.0);
    tw.marginSpin->setValue(10.0);
    tw.marginSpin->setSuffix(" mm");
    RichTooltipManager::instance().attach(tw.marginSpin, "nest_margin");
    form->addRow(QStringLiteral("边留白:"), tw.marginSpin);

    tw.gapSpin = new QDoubleSpinBox(page);
    tw.gapSpin->setRange(0.0, 50.0);
    tw.gapSpin->setValue(5.0);
    tw.gapSpin->setSuffix(" mm");
    RichTooltipManager::instance().attach(tw.gapSpin, "nest_gap");
    form->addRow(QStringLiteral("裁片间距:"), tw.gapSpin);
    vl->addLayout(form);

    // Mode selection
    auto* modeBox = new QGroupBox(QStringLiteral("排料模式"), page);
    auto* mvl = new QVBoxLayout(modeBox);
    tw.fixedModeRadio = new QRadioButton(QStringLiteral("指定完整套数"), modeBox);
    tw.fixedModeRadio->setChecked(true);
    RichTooltipManager::instance().attach(tw.fixedModeRadio, "nest_mode_fixed");
    mvl->addWidget(tw.fixedModeRadio);

    auto* setsRow = new QHBoxLayout();
    tw.setsSpin = new QSpinBox(modeBox);
    tw.setsSpin->setRange(1, 50);
    tw.setsSpin->setValue(2);
    tw.setsSpin->setSuffix(QStringLiteral(" 套"));
    RichTooltipManager::instance().attach(tw.setsSpin, "nest_sets_spin");
    setsRow->addWidget(tw.setsSpin);
    mvl->addLayout(setsRow);

    auto* chips = new QHBoxLayout();
    chips->setSpacing(4);
    for (int n : {1, 2, 3, 5, 8, 10}) {
        auto* chip = new QPushButton(QStringLiteral("%1套").arg(n), modeBox);
        chip->setProperty("chip", true);
        RichTooltipManager::instance().attach(chip, "nest_sets_chip");
        QSpinBox* spin = tw.setsSpin;
        QRadioButton* rad = tw.fixedModeRadio;
        connect(chip, &QPushButton::clicked, this, [spin, rad, n]() {
            rad->setChecked(true);
            spin->setValue(n);
        });
        chips->addWidget(chip);
    }
    mvl->addLayout(chips);

    tw.fitModeRadio = new QRadioButton(QStringLiteral("按布长自动算最大套数"), modeBox);
    RichTooltipManager::instance().attach(tw.fitModeRadio, "nest_mode_fit");
    mvl->addWidget(tw.fitModeRadio);
    vl->addWidget(modeBox);

    tw.resultBadge = new QLabel(QStringLiteral("尚未排料"), page);
    tw.resultBadge->setObjectName("BadgeBlue");
    tw.resultBadge->setWordWrap(true);
    vl->addWidget(tw.resultBadge);

    vl->addStretch(1);
    tabWidgets_.push_back(tw);
    return page;
}

std::vector<FabricNestConfig> NestingDialog::collectConfigs() const {
    std::vector<FabricNestConfig> cfgs;
    cfgs.reserve(tabWidgets_.size());
    for (const auto& tw : tabWidgets_) {
        FabricNestConfig c;
        c.fabricType = tw.fabricType;
        c.fabricWidthMm = tw.widthSpin->value();
        c.maxLengthMm = tw.maxLenSpin->value();
        c.marginMm = tw.marginSpin->value();
        c.pieceGapMm = tw.gapSpin->value();
        c.requestedSets = tw.setsSpin->value();
        c.mode = tw.fitModeRadio->isChecked() ? NestingMode::FitWithinLength : NestingMode::FixedSets;
        cfgs.push_back(c);
    }
    return cfgs;
}

void NestingDialog::setOutputDirectory(const QString& dir) {
    if (outDirEdit_) outDirEdit_->setText(dir);
}

void NestingDialog::startNesting() {
    if (running_.load()) return;
    joinWorker();

    auto configs = collectConfigs();
    auto docCopy = doc_;
    cancelFlag_.store(false);
    running_.store(true);
    startBtn_->setEnabled(false);
    cancelBtn_->setEnabled(true);
    progressBar_->setValue(5);
    statusLabel_->setText(QStringLiteral("后台排料计算中..."));

    worker_ = std::thread([this, docCopy = std::move(docCopy), configs = std::move(configs)]() {
        auto res = NestingEngine::nestAllFabrics(
            docCopy, configs, &cancelFlag_,
            [this](int pct, const std::string& msg) {
                QString qmsg = QString::fromStdString(msg);
                QMetaObject::invokeMethod(this, [this, pct, qmsg]() {
                    progressBar_->setValue(pct);
                    statusLabel_->setText(qmsg);
                }, Qt::QueuedConnection);
            });

        QMetaObject::invokeMethod(this, [this, res = std::move(res)]() mutable {
            results_ = std::move(res);
            running_.store(false);
            startBtn_->setEnabled(true);
            cancelBtn_->setEnabled(false);
            progressBar_->setValue(100);
            const bool cancelled = cancelFlag_.load();
            statusLabel_->setText(cancelled ? QStringLiteral("排料已取消") : QStringLiteral("排料完成！"));
            for (size_t i = 0; i < tabWidgets_.size() && i < results_.size(); ++i) {
                const auto& r = results_[i];
                const int ov = NestingEngine::countOverlaps(r);
                tabWidgets_[i].resultBadge->setText(
                    QStringLiteral("已完成 %1 套 · 利用率 %2% · 用布 %3 m · 重叠 %4")
                        .arg(r.placedSets)
                        .arg(r.utilizationPercent, 0, 'f', 1)
                        .arg(r.usedLengthMm / 1000.0, 0, 'f', 2)
                        .arg(ov));
                tabWidgets_[i].resultBadge->setObjectName(ov == 0 ? "BadgeGreen" : "BadgeWarn");
            }
            updatePreviewForCurrentTab();
            emit nestingFinished(!cancelled);
        }, Qt::QueuedConnection);
    });
}

void NestingDialog::cancelNesting() {
    cancelFlag_.store(true);
}

void NestingDialog::runNestingSyncForTest() {
    auto configs = collectConfigs();
    results_ = NestingEngine::nestAllFabrics(doc_, configs, nullptr, nullptr);
    progressBar_->setValue(100);
    statusLabel_->setText(QStringLiteral("排料完成！"));
    for (size_t i = 0; i < tabWidgets_.size() && i < results_.size(); ++i) {
        const auto& r = results_[i];
        const int ov = NestingEngine::countOverlaps(r);
        tabWidgets_[i].resultBadge->setText(
            QStringLiteral("已完成 %1 套 · 利用率 %2% · 用布 %3 m · 重叠 %4")
                .arg(r.placedSets)
                .arg(r.utilizationPercent, 0, 'f', 1)
                .arg(r.usedLengthMm / 1000.0, 0, 'f', 2)
                .arg(ov));
        tabWidgets_[i].resultBadge->setObjectName(ov == 0 ? "BadgeGreen" : "BadgeWarn");
    }
    updatePreviewForCurrentTab();
}

void NestingDialog::updatePreviewForCurrentTab() {
    const int idx = fabricTabs_->currentIndex();
    if (idx < 0 || idx >= static_cast<int>(results_.size())) {
        preview_->setResult(nullptr);
        return;
    }
    const auto& r = results_[idx];
    const int ov = NestingEngine::countOverlaps(r);
    summaryLabel_->setText(
        QStringLiteral("%1  |  利用率 %2%  |  用布 %3 m  |  余布 %4 m  |  完整套数 %5  |  重叠 %6")
            .arg(QString::fromStdString(r.fabricType))
            .arg(r.utilizationPercent, 0, 'f', 1)
            .arg(r.usedLengthMm / 1000.0, 0, 'f', 2)
            .arg(r.remainingLengthMm / 1000.0, 0, 'f', 2)
            .arg(r.placedSets)
            .arg(ov));
    preview_->setResult(&r);
}

void NestingDialog::onBatchExport() {
    if (results_.empty()) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先点击“开始自动排料”生成排版结果。"));
        return;
    }
    BatchExportOptions opts;
    opts.outputDir = outDirEdit_->text().trimmed().toStdString();
    opts.stylePrefix = doc_.styleName.empty() ? "Pattern" : doc_.styleName;
    opts.exportPlt = exportPltCheck_->isChecked();
    opts.exportDxf = exportDxfCheck_->isChecked();
    opts.dxfFormat = static_cast<pds::io::DxfExportFormat>(dxfFormatCombo_->currentData().toInt());
    opts.exportSummaryReport = exportReportCheck_->isChecked();

    auto res = NestingExporter::exportByFabric(doc_, results_, opts);
    if (!res.ok) {
        QMessageBox::warning(this, QStringLiteral("导出失败"), QString::fromStdString(res.error));
        return;
    }
    QMessageBox::information(
        this, QStringLiteral("导出成功"),
        QStringLiteral("已按面料导出 %1 个文件至：\n%2")
            .arg(res.generatedFiles.size())
            .arg(outDirEdit_->text()));
}

} // namespace pds::ui
