#include "pds_ui/preferences_dialog.hpp"
#include "pds_ui/notch_dialog.hpp"
#include "pds_ui/pds_icons.hpp"
#include "pds_batch/batch_engine.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

namespace pds::ui {

using pds::geo::CornerType;
using pds::geo::DartFoldDir;
using pds::geo::PleatKind;
using pds::geo::UnitMode;
using pds::guide::RichTooltipManager;
using pds::tools::ShortcutProfile;

namespace {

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
// UiModePreviewCard — Interactive Miniature Visual Preview of Classic vs Modern UI
// ============================================================================
class UiModePreviewCard : public QAbstractButton {
public:
    UiModePreviewCard(int mode, const QString& title, const QString& badge,
                      const QString& subtitle, bool dark, QWidget* parent = nullptr)
        : QAbstractButton(parent),
          mode_(mode),
          title_(title),
          badge_(badge),
          subtitle_(subtitle),
          dark_(dark) {
        setCheckable(true);
        setFixedSize(276, 214);
        setCursor(Qt::PointingHandCursor);
        setMouseTracking(true);
        setAttribute(Qt::WA_Hover, true);
        RichTooltipManager::instance().attach(
            this, mode == 0 ? "switch_ui_classic" : "switch_ui_modern");
    }

    void setDarkTheme(bool dark) {
        dark_ = dark;
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
        const bool sel = isChecked();
        const bool hov = underMouse();

        QColor bg = dark_
            ? (sel ? QColor("#1A304A") : (hov ? QColor("#28303E") : QColor("#212731")))
            : (sel ? QColor("#EBF4FD") : (hov ? QColor("#F5F8FC") : QColor("#FFFFFF")));
        QColor border = sel
            ? (dark_ ? QColor("#3AA0FF") : QColor("#0F6CBD"))
            : (hov ? (dark_ ? QColor("#53657E") : QColor("#94A3B8"))
                   : (dark_ ? QColor("#364152") : QColor("#CBD5E1")));

        QPainterPath path;
        path.addRoundedRect(r, 10.0, 10.0);
        p.fillPath(path, bg);
        p.setPen(QPen(border, sel ? 2.0 : 1.1));
        p.drawPath(path);

        // Miniature layout schematic window
        const QRectF winRect(r.left() + 12, r.top() + 12, r.width() - 24, 112);
        p.setPen(QPen(dark_ ? QColor("#414E62") : QColor("#B8C4D4"), 1.0));
        p.setBrush(dark_ ? QColor("#151A22") : QColor("#F1F5F9"));
        p.drawRoundedRect(winRect, 6.0, 6.0);

        if (mode_ == 0) {
            // Classic PDS Modern Redraw schematic: MenuBar + 2 rows toolbars + PieceBar + Left Toolbox + Canvas
            p.setPen(Qt::NoPen);
            // Menu bar
            p.setBrush(dark_ ? QColor("#263040") : QColor("#DCE4EE"));
            p.drawRoundedRect(QRectF(winRect.left() + 3, winRect.top() + 3, winRect.width() - 6, 9), 2, 2);
            // Toolbar rows
            p.setBrush(dark_ ? QColor("#2D3748") : QColor("#E5EBF3"));
            p.drawRect(QRectF(winRect.left() + 3, winRect.top() + 14, winRect.width() - 6, 12));
            // Small colored icon dots
            const QColor dots[5] = {QColor("#3AA0FF"), QColor("#F2B84B"), QColor("#4EC994"), QColor("#C084FC"), QColor("#FF6B6B")};
            for (int i = 0; i < 12; ++i) {
                p.setBrush(dots[i % 5]);
                p.drawRoundedRect(QRectF(winRect.left() + 7 + i * 13, winRect.top() + 17, 7, 6), 1.5, 1.5);
            }
            // Top PieceBar thumbnails
            p.setBrush(dark_ ? QColor("#1F2633") : QColor("#FFFFFF"));
            p.drawRect(QRectF(winRect.left() + 42, winRect.top() + 28, winRect.width() - 45, 22));
            for (int i = 0; i < 4; ++i) {
                p.setBrush(dark_ ? QColor("#2A3B52") : QColor("#D9E9FB"));
                p.drawRoundedRect(QRectF(winRect.left() + 46 + i * 38, winRect.top() + 31, 32, 16), 3, 3);
            }
            // Left accordion toolbox
            p.setBrush(dark_ ? QColor("#232B38") : QColor("#E8EEF5"));
            p.drawRect(QRectF(winRect.left() + 3, winRect.top() + 28, 37, winRect.height() - 37));
            for (int i = 0; i < 5; ++i) {
                p.setBrush(dark_ ? QColor("#364357") : QColor("#CBD5E1"));
                p.drawRoundedRect(QRectF(winRect.left() + 6, winRect.top() + 32 + i * 13, 31, 9), 2, 2);
            }
            // 2D Canvas piece outline
            p.setPen(QPen(QColor("#3AA0FF"), 1.5));
            p.setBrush(QColor(58, 160, 255, 36));
            QPolygonF pc;
            pc << QPointF(winRect.left() + 76, winRect.top() + 58)
               << QPointF(winRect.left() + 132, winRect.top() + 56)
               << QPointF(winRect.left() + 146, winRect.top() + 94)
               << QPointF(winRect.left() + 70, winRect.top() + 96);
            p.drawPolygon(pc);
            // Status bar
            p.setPen(Qt::NoPen);
            p.setBrush(dark_ ? QColor("#222B37") : QColor("#DDE5EE"));
            p.drawRect(QRectF(winRect.left() + 3, winRect.bottom() - 8, winRect.width() - 6, 6));
        } else {
            // Modern Ribbon + Floating Tree + CATIA perimeter bars schematic
            p.setPen(Qt::NoPen);
            // Unified title + Ribbon tabs
            p.setBrush(dark_ ? QColor("#182230") : QColor("#D9E5F4"));
            p.drawRoundedRect(QRectF(winRect.left() + 3, winRect.top() + 3, winRect.width() - 6, 10), 2, 2);
            // Ribbon strip
            p.setBrush(dark_ ? QColor("#252F3E") : QColor("#FFFFFF"));
            p.drawRect(QRectF(winRect.left() + 3, winRect.top() + 14, winRect.width() - 6, 20));
            for (int i = 0; i < 6; ++i) {
                p.setBrush(i == 0 ? QColor("#3AA0FF") : (dark_ ? QColor("#38465B") : QColor("#DCE4EE")));
                p.drawRoundedRect(QRectF(winRect.left() + 8 + i * 28, winRect.top() + 17, 22, 14), 3, 3);
            }
            // Floating translucent spec tree
            p.setBrush(dark_ ? QColor(34, 44, 60, 200) : QColor(255, 255, 255, 210));
            p.setPen(QPen(QColor("#3AA0FF"), 0.9));
            p.drawRoundedRect(QRectF(winRect.left() + 8, winRect.top() + 40, 44, 52), 5, 5);
            // Right drawer rail
            p.setPen(Qt::NoPen);
            p.setBrush(dark_ ? QColor("#232B38") : QColor("#E2E8F0"));
            p.drawRect(QRectF(winRect.right() - 12, winRect.top() + 35, 9, winRect.height() - 44));
            // Canvas piece outline
            p.setPen(QPen(QColor("#C084FC"), 1.5));
            p.setBrush(QColor(192, 132, 252, 36));
            QPolygonF pc;
            pc << QPointF(winRect.left() + 82, winRect.top() + 48)
               << QPointF(winRect.left() + 146, winRect.top() + 46)
               << QPointF(winRect.left() + 158, winRect.top() + 92)
               << QPointF(winRect.left() + 74, winRect.top() + 94);
            p.drawPolygon(pc);
        }

        // Title + Badge + Subtitle
        QFont tf = font();
        tf.setPointSizeF(10.0);
        tf.setWeight(QFont::Bold);
        p.setFont(tf);
        p.setPen(dark_ ? QColor("#F0F4F8") : QColor("#0F172A"));
        p.drawText(QRectF(r.left() + 12, r.top() + 130, r.width() - 88, 22), Qt::AlignVCenter | Qt::AlignLeft, title_);

        // Badge pill
        QFont bf = font();
        bf.setPointSizeF(7.8);
        bf.setWeight(QFont::DemiBold);
        p.setFont(bf);
        const QRectF br(r.right() - 74, r.top() + 132, 62, 18);
        p.setPen(Qt::NoPen);
        p.setBrush(sel ? QColor("#3AA0FF") : (dark_ ? QColor("#2D3748") : QColor("#E2E8F0")));
        p.drawRoundedRect(br, 9.0, 9.0);
        p.setPen(sel ? QColor("#FFFFFF") : (dark_ ? QColor("#CBD5E1") : QColor("#475569")));
        p.drawText(br, Qt::AlignCenter, sel ? QStringLiteral("✓ 当前启用") : badge_);

        QFont sf = font();
        sf.setPointSizeF(8.5);
        p.setFont(sf);
        p.setPen(dark_ ? QColor("#94A3B8") : QColor("#64748B"));
        p.drawText(QRectF(r.left() + 12, r.top() + 154, r.width() - 24, 52),
                   Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, subtitle_);
    }

private:
    int mode_ = 0;
    QString title_;
    QString badge_;
    QString subtitle_;
    bool dark_ = true;
};

// ============================================================================
// 1. PreferencesDialog
// ============================================================================
PreferencesDialog::PreferencesDialog(const PreferencesState& initial,
                                     pds::tools::ShortcutProfileManager& shortcuts,
                                     int initialCategory,
                                     QWidget* parent)
    : QDialog(parent), state_(initial), initialState_(initial), shortcuts_(shortcuts) {
    setWindowTitle(QStringLiteral("首选项与双 UI 配置 (\\)"));
    setWindowIcon(PdsIconRegistry::icon("preferences", initial.darkTheme, 20));
    resize(840, 560);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(10);

    auto* body = new QHBoxLayout();
    body->setSpacing(10);

    // Left Navigation Tree
    navList_ = new QListWidget(this);
    navList_->setFixedWidth(182);
    navList_->setIconSize(QSize(18, 18));
    navList_->setSpacing(2);

    auto addNav = [&](const QString& label, const QString& iconId) {
        auto* it = new QListWidgetItem(PdsIconRegistry::icon(iconId, state_.darkTheme, 18), label, navList_);
        it->setSizeHint(QSize(168, 34));
    };
    addNav(QStringLiteral("界面与双 UI 模式"), "ui_classic");
    addNav(QStringLiteral("主题与画布线型"), "line_style");
    addNav(QStringLiteral("快捷键预设与自定义"), "keyboard");
    addNav(QStringLiteral("单位与吸附精度"), "measure");
    addNav(QStringLiteral("工艺参数默认值"), "seam_corner");
    addNav(QStringLiteral("导出与 24 层图层表"), "layer_table");

    pages_ = new QStackedWidget(this);
    pages_->addWidget(buildUiModePage());
    pages_->addWidget(buildThemeLinePage());
    pages_->addWidget(buildShortcutsPage());
    pages_->addWidget(buildUnitsPage());
    pages_->addWidget(buildCraftDefaultsPage());
    pages_->addWidget(buildExportLayersPage());

    connect(navList_, &QListWidget::currentRowChanged, pages_, &QStackedWidget::setCurrentIndex);

    body->addWidget(navList_);
    body->addWidget(pages_, 1);
    root->addLayout(body, 1);

    // Bottom Dialog Button Row
    auto* foot = new QHBoxLayout();
    foot->setSpacing(8);

    auto* rstBtn = new QPushButton(QStringLiteral("恢复全部默认"), this);
    RichTooltipManager::instance().attach(rstBtn, "open_preferences");
    connect(rstBtn, &QPushButton::clicked, this, &PreferencesDialog::resetDefaults);
    foot->addWidget(rstBtn);
    foot->addStretch(1);

    auto* applyBtn = new QPushButton(QStringLiteral("应用"), this);
    RichTooltipManager::instance().attach(applyBtn, "open_preferences");
    connect(applyBtn, &QPushButton::clicked, this, [this]() {
        collectStateFromControls();
        emit applied(state_);
    });
    foot->addWidget(applyBtn);

    auto* okBtn = new QPushButton(QStringLiteral("确定"), this);
    okBtn->setProperty("primary", true);
    RichTooltipManager::instance().attach(okBtn, "open_preferences");
    connect(okBtn, &QPushButton::clicked, this, [this]() {
        collectStateFromControls();
        emit applied(state_);
        accept();
    });
    foot->addWidget(okBtn);

    auto* cancelBtn = new QPushButton(QStringLiteral("取消"), this);
    RichTooltipManager::instance().attach(cancelBtn, "open_preferences");
    connect(cancelBtn, &QPushButton::clicked, this, [this]() {
        // Restore live preview if user cancels
        if (state_.uiMode != initialState_.uiMode) emit uiModePreviewRequested(initialState_.uiMode);
        if (state_.darkTheme != initialState_.darkTheme) emit themePreviewRequested(initialState_.darkTheme);
        reject();
    });
    foot->addWidget(cancelBtn);
    root->addLayout(foot);

    syncControlsFromState();
    selectCategory(std::clamp(initialCategory, 0, pages_->count() - 1));
    attachTooltipsToImplicitButtons(this, "open_preferences");
}

void PreferencesDialog::selectCategory(int idx) {
    if (idx >= 0 && idx < navList_->count()) {
        navList_->setCurrentRow(idx);
    }
}

QWidget* PreferencesDialog::buildUiModePage() {
    auto* page = new QWidget(this);
    auto* vl = new QVBoxLayout(page);
    vl->setContentsMargins(6, 4, 6, 4);
    vl->setSpacing(12);

    auto* hdr = new QLabel(QStringLiteral("选择工作台界面模式（支持无重启实时热切换，文档与撤销历史零丢失）"), page);
    hdr->setStyleSheet("font-weight: 700; font-size: 13px;");
    hdr->setWordWrap(true);
    vl->addWidget(hdr);

    auto* cardRow = new QHBoxLayout();
    cardRow->setSpacing(14);
    classicCard_ = new UiModePreviewCard(
        0, QStringLiteral("经典 PDS 现代重绘版"), QStringLiteral("默认推荐"),
        QStringLiteral("7 项纯 2D 经典菜单 + 9 组双色矢量工具栏 + 顶部裁片缩略栏 + 左侧手风琴工具盒，无缝衔接 Optitex 版师操作习惯。"),
        state_.darkTheme, page);
    modernCard_ = new UiModePreviewCard(
        1, QStringLiteral("现代一体化 Ribbon 版"), QStringLiteral("现代流线"),
        QStringLiteral("一体化顶栏 9 标签 Ribbon + CATIA 环绕工具条 + 透明悬浮结构树 + 右侧属性历史抽屉。"),
        state_.darkTheme, page);

    auto onPickMode = [this](int mode) {
        if (updating_) return;
        state_.uiMode = mode;
        classicCard_->setChecked(mode == 0);
        modernCard_->setChecked(mode == 1);
        if (!shortcuts_.isIndependentOverride()) {
            shortcuts_.setProfile(mode == 0 ? ShortcutProfile::OptitexNative
                                            : ShortcutProfile::PatternStudioHabit);
            syncControlsFromState();
        }
        if (livePreviewChk_ && livePreviewChk_->isChecked()) {
            emit uiModePreviewRequested(mode);
        }
    };
    connect(classicCard_, &QAbstractButton::clicked, this, [onPickMode]() { onPickMode(0); });
    connect(modernCard_, &QAbstractButton::clicked, this, [onPickMode]() { onPickMode(1); });

    cardRow->addWidget(classicCard_);
    cardRow->addWidget(modernCard_);
    cardRow->addStretch(1);
    vl->addLayout(cardRow);

    auto* optBox = new QGroupBox(QStringLiteral("界面行为与联动"), page);
    auto* ol = new QVBoxLayout(optBox);
    ol->setSpacing(8);

    livePreviewChk_ = new QCheckBox(QStringLiteral("点击上方卡片时立即在主窗口热切换预览（< 80ms，取消时自动还原）"), optBox);
    livePreviewChk_->setChecked(true);
    RichTooltipManager::instance().attach(livePreviewChk_, "open_preferences");
    ol->addWidget(livePreviewChk_);

    linkShortcutChk_ = new QCheckBox(QStringLiteral("切换 UI 模式时自动联动切换快捷键预设（经典=Optitex原版 / 现代=PatternStudio习惯）"), optBox);
    RichTooltipManager::instance().attach(linkShortcutChk_, "open_preferences");
    connect(linkShortcutChk_, &QCheckBox::toggled, this, [this](bool linked) {
        if (updating_) return;
        shortcuts_.setIndependentOverride(!linked);
        if (indepOverrideChk_) {
            indepOverrideChk_->blockSignals(true);
            indepOverrideChk_->setChecked(!linked);
            indepOverrideChk_->blockSignals(false);
        }
    });
    ol->addWidget(linkShortcutChk_);

    cursorHintChk_ = new QCheckBox(QStringLiteral("在 2D 画布鼠标旁显示实时交互步骤提示"), optBox);
    RichTooltipManager::instance().attach(cursorHintChk_, "cursor_hint_toggle");
    ol->addWidget(cursorHintChk_);

    vl->addWidget(optBox);
    vl->addStretch(1);
    return page;
}

QWidget* PreferencesDialog::buildThemeLinePage() {
    auto* page = new QWidget(this);
    auto* vl = new QVBoxLayout(page);
    vl->setContentsMargins(6, 4, 6, 4);
    vl->setSpacing(12);

    auto* themeBox = new QGroupBox(QStringLiteral("护眼配色主题"), page);
    auto* tl = new QHBoxLayout(themeBox);
    darkThemeBtn_ = new QPushButton(PdsIconRegistry::icon("theme_dark", state_.darkTheme, 18),
                                    QStringLiteral("  护眼深色主题（推荐长时打版）"), themeBox);
    darkThemeBtn_->setCheckable(true);
    darkThemeBtn_->setMinimumHeight(38);
    RichTooltipManager::instance().attach(darkThemeBtn_, "theme_dark");

    lightThemeBtn_ = new QPushButton(PdsIconRegistry::icon("theme_light", state_.darkTheme, 18),
                                     QStringLiteral("  清透浅色主题（高亮车间环境）"), themeBox);
    lightThemeBtn_->setCheckable(true);
    lightThemeBtn_->setMinimumHeight(38);
    RichTooltipManager::instance().attach(lightThemeBtn_, "theme_light");

    auto pickTheme = [this](bool dark) {
        state_.darkTheme = dark;
        darkThemeBtn_->setChecked(dark);
        lightThemeBtn_->setChecked(!dark);
        if (classicCard_) classicCard_->setDarkTheme(dark);
        if (modernCard_) modernCard_->setDarkTheme(dark);
        if (linePreview_) linePreview_->setDarkTheme(dark);
        emit themePreviewRequested(dark);
    };
    connect(darkThemeBtn_, &QPushButton::clicked, this, [pickTheme]() { pickTheme(true); });
    connect(lightThemeBtn_, &QPushButton::clicked, this, [pickTheme]() { pickTheme(false); });

    tl->addWidget(darkThemeBtn_, 1);
    tl->addWidget(lightThemeBtn_, 1);
    vl->addWidget(themeBox);

    auto* lineBox = new QGroupBox(QStringLiteral("2D 画布线型与线宽"), page);
    auto* ll = new QVBoxLayout(lineBox);
    ll->setSpacing(8);

    linePreview_ = new LineStylePreviewWidget(state_.darkTheme, lineBox);
    linePreview_->setConfig(state_.lineStyle);
    linePreview_->setMinimumHeight(130);
    ll->addWidget(linePreview_);

    auto* btnRow = new QHBoxLayout();
    auto addPreset = [&](const QString& label, const CadLineStyleConfig& cfg) {
        auto* b = new QPushButton(label, lineBox);
        RichTooltipManager::instance().attach(b, "line_style_settings");
        connect(b, &QPushButton::clicked, this, [this, cfg]() {
            state_.lineStyle = cfg;
            linePreview_->setConfig(cfg);
        });
        btnRow->addWidget(b);
    };
    addPreset(QStringLiteral("AutoCAD 精细"), CadLineStyleConfig::autoCadFine());
    addPreset(QStringLiteral("工业标准"), CadLineStyleConfig::standardDefault());
    addPreset(QStringLiteral("演示加粗"), CadLineStyleConfig::presentationBold());

    auto* advBtn = new QPushButton(QStringLiteral("高级线型配置..."), lineBox);
    advBtn->setProperty("primary", true);
    RichTooltipManager::instance().attach(advBtn, "line_style_settings");
    connect(advBtn, &QPushButton::clicked, this, [this]() {
        LineStyleSettingsDialog dlg(state_.lineStyle, state_.darkTheme, this);
        if (dlg.exec() == QDialog::Accepted) {
            state_.lineStyle = dlg.config();
            linePreview_->setConfig(state_.lineStyle);
        }
    });
    btnRow->addWidget(advBtn);
    ll->addLayout(btnRow);

    showGridChk_ = new QCheckBox(QStringLiteral("在 2D 工作区显示背景坐标网格"), lineBox);
    RichTooltipManager::instance().attach(showGridChk_, "panel_view_f10");
    ll->addWidget(showGridChk_);

    vl->addWidget(lineBox);
    vl->addStretch(1);
    return page;
}

QWidget* PreferencesDialog::buildShortcutsPage() {
    auto* page = new QWidget(this);
    auto* vl = new QVBoxLayout(page);
    vl->setContentsMargins(6, 4, 6, 4);
    vl->setSpacing(8);

    auto* topRow = new QHBoxLayout();
    topRow->addWidget(new QLabel(QStringLiteral("快捷键预设："), page));
    shortcutProfileCombo_ = new QComboBox(page);
    shortcutProfileCombo_->addItem(QStringLiteral("Optitex PDS 19 原版习惯（默认经典）"),
                                   static_cast<int>(ShortcutProfile::OptitexNative));
    shortcutProfileCombo_->addItem(QStringLiteral("PatternStudio 现代习惯（默认现代）"),
                                   static_cast<int>(ShortcutProfile::PatternStudioHabit));
    RichTooltipManager::instance().attach(shortcutProfileCombo_, "open_shortcuts");
    connect(shortcutProfileCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (updating_ || idx < 0) return;
        shortcuts_.setProfile(static_cast<ShortcutProfile>(shortcutProfileCombo_->itemData(idx).toInt()));
        refreshShortcutTable(shortcutSearchEdit_->text());
    });
    topRow->addWidget(shortcutProfileCombo_, 1);

    indepOverrideChk_ = new QCheckBox(QStringLiteral("独立覆写（不随双 UI 切换改变）"), page);
    RichTooltipManager::instance().attach(indepOverrideChk_, "open_shortcuts");
    connect(indepOverrideChk_, &QCheckBox::toggled, this, [this](bool indep) {
        if (updating_) return;
        shortcuts_.setIndependentOverride(indep);
        if (linkShortcutChk_) {
            linkShortcutChk_->blockSignals(true);
            linkShortcutChk_->setChecked(!indep);
            linkShortcutChk_->blockSignals(false);
        }
    });
    topRow->addWidget(indepOverrideChk_);
    vl->addLayout(topRow);

    shortcutSearchEdit_ = new QLineEdit(page);
    shortcutSearchEdit_->setPlaceholderText(QStringLiteral("搜索功能名称、分类或按键..."));
    shortcutSearchEdit_->setClearButtonEnabled(true);
    RichTooltipManager::instance().attach(shortcutSearchEdit_, "open_shortcuts");
    connect(shortcutSearchEdit_, &QLineEdit::textChanged, this, &PreferencesDialog::refreshShortcutTable);
    vl->addWidget(shortcutSearchEdit_);

    shortcutTable_ = new QTableWidget(0, 5, page);
    shortcutTable_->setHorizontalHeaderLabels({
        QStringLiteral("分类"), QStringLiteral("命令 / 工具"),
        QStringLiteral("Optitex 键"), QStringLiteral("现代键"), QStringLiteral("当前生效键")
    });
    shortcutTable_->verticalHeader()->setVisible(false);
    shortcutTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    shortcutTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    shortcutTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    vl->addWidget(shortcutTable_, 1);

    auto* editRow = new QHBoxLayout();
    editRow->addWidget(new QLabel(QStringLiteral("自定义按键："), page));
    keySeqEdit_ = new QKeySequenceEdit(page);
    keySeqEdit_->setMaximumWidth(180);
    editRow->addWidget(keySeqEdit_);

    auto* bindBtn = new QPushButton(QStringLiteral("绑定至所选行"), page);
    RichTooltipManager::instance().attach(bindBtn, "open_shortcuts");
    connect(bindBtn, &QPushButton::clicked, this, [this]() {
        const int row = shortcutTable_->currentRow();
        if (row < 0) return;
        const QString aid = shortcutTable_->item(row, 1)->data(Qt::UserRole).toString();
        shortcuts_.setCustomKey(aid.toStdString(), keySeqEdit_->keySequence().toString(QKeySequence::PortableText).toStdString());
        refreshShortcutTable(shortcutSearchEdit_->text());
    });
    editRow->addWidget(bindBtn);

    auto* clrBtn = new QPushButton(QStringLiteral("重置全部自定义"), page);
    RichTooltipManager::instance().attach(clrBtn, "open_shortcuts");
    connect(clrBtn, &QPushButton::clicked, this, [this]() {
        shortcuts_.resetCustomKeys();
        refreshShortcutTable(shortcutSearchEdit_->text());
    });
    editRow->addWidget(clrBtn);
    editRow->addStretch(1);
    vl->addLayout(editRow);

    return page;
}

QWidget* PreferencesDialog::buildUnitsPage() {
    auto* page = new QWidget(this);
    auto* form = new QFormLayout(page);
    form->setContentsMargins(12, 12, 12, 12);
    form->setSpacing(10);

    unitCombo_ = new QComboBox(page);
    unitCombo_->addItem(QStringLiteral("毫米 (mm) — 服装制版工业标准"), static_cast<int>(UnitMode::Mm));
    unitCombo_->addItem(QStringLiteral("厘米 (cm)"), static_cast<int>(UnitMode::Cm));
    unitCombo_->addItem(QStringLiteral("英寸 (inch)"), static_cast<int>(UnitMode::Inch));
    RichTooltipManager::instance().attach(unitCombo_, "open_preferences");
    form->addRow(QStringLiteral("默认计量单位："), unitCombo_);

    precisionSpin_ = new QSpinBox(page);
    precisionSpin_->setRange(0, 4);
    RichTooltipManager::instance().attach(precisionSpin_, "open_preferences");
    form->addRow(QStringLiteral("数值显示小数位："), precisionSpin_);

    gridSpacingSpin_ = new QDoubleSpinBox(page);
    gridSpacingSpin_->setRange(5.0, 200.0);
    gridSpacingSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(gridSpacingSpin_, "open_preferences");
    form->addRow(QStringLiteral("坐标网格间距："), gridSpacingSpin_);

    snapRadiusSpin_ = new QDoubleSpinBox(page);
    snapRadiusSpin_->setRange(4.0, 30.0);
    snapRadiusSpin_->setSuffix(" px");
    RichTooltipManager::instance().attach(snapRadiusSpin_, "open_preferences");
    form->addRow(QStringLiteral("节点捕捉吸附半径："), snapRadiusSpin_);

    return page;
}

QWidget* PreferencesDialog::buildCraftDefaultsPage() {
    auto* page = new QWidget(this);
    auto* form = new QFormLayout(page);
    form->setContentsMargins(12, 12, 12, 12);
    form->setSpacing(9);

    seamSpin_ = new QDoubleSpinBox(page);
    seamSpin_->setRange(0.0, 100.0);
    seamSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(seamSpin_, "seam_allowance");
    form->addRow(QStringLiteral("默认缝份宽度："), seamSpin_);

    cornerCombo_ = new QComboBox(page);
    for (int i = 0; i <= static_cast<int>(CornerType::ChamferBevel); ++i) {
        const auto ct = static_cast<CornerType>(i);
        cornerCombo_->addItem(QString::fromUtf8(pds::geo::cornerTypeNameZh(ct)), i);
    }
    RichTooltipManager::instance().attach(cornerCombo_, "seam_corner");
    form->addRow(QStringLiteral("默认缝角工艺："), cornerCombo_);

    notchTypeCombo_ = new QComboBox(page);
    populateNotchTypeCombo(notchTypeCombo_);
    RichTooltipManager::instance().attach(notchTypeCombo_, "notch_settings");
    form->addRow(QStringLiteral("默认剪口类型："), notchTypeCombo_);

    notchWSpin_ = new QDoubleSpinBox(page);
    notchWSpin_->setRange(0.5, 30.0);
    notchWSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(notchWSpin_, "notch_settings");
    form->addRow(QStringLiteral("默认剪口宽度："), notchWSpin_);

    notchDSpin_ = new QDoubleSpinBox(page);
    notchDSpin_->setRange(0.5, 30.0);
    notchDSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(notchDSpin_, "notch_settings");
    form->addRow(QStringLiteral("默认剪口深度："), notchDSpin_);

    dartWSpin_ = new QDoubleSpinBox(page);
    dartWSpin_->setRange(2.0, 150.0);
    dartWSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(dartWSpin_, "dart_tool");
    form->addRow(QStringLiteral("默认省道开口宽："), dartWSpin_);

    dartDSpin_ = new QDoubleSpinBox(page);
    dartDSpin_->setRange(10.0, 400.0);
    dartDSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(dartDSpin_, "dart_tool");
    form->addRow(QStringLiteral("默认省道深度："), dartDSpin_);

    pleatDSpin_ = new QDoubleSpinBox(page);
    pleatDSpin_->setRange(2.0, 200.0);
    pleatDSpin_->setSuffix(" mm");
    RichTooltipManager::instance().attach(pleatDSpin_, "create_pleat");
    form->addRow(QStringLiteral("默认褶皱单折深："), pleatDSpin_);

    return page;
}

QWidget* PreferencesDialog::buildExportLayersPage() {
    auto* page = new QWidget(this);
    auto* vl = new QVBoxLayout(page);
    vl->setContentsMargins(6, 4, 6, 4);
    vl->setSpacing(8);

    auto* topForm = new QHBoxLayout();
    topForm->addWidget(new QLabel(QStringLiteral("CAD 导出比例："), page));
    exportScaleSpin_ = new QDoubleSpinBox(page);
    exportScaleSpin_->setRange(0.01, 10.0);
    exportScaleSpin_->setDecimals(3);
    RichTooltipManager::instance().attach(exportScaleSpin_, "export_dxf");
    topForm->addWidget(exportScaleSpin_);

    topForm->addSpacing(12);
    topForm->addWidget(new QLabel(QStringLiteral("PDF 默认模板："), page));
    pdfModeCombo_ = new QComboBox(page);
    pdfModeCombo_->addItem(QStringLiteral("A4 工艺单报告 (缩略图+POM+BOM)"), 1);
    pdfModeCombo_->addItem(QStringLiteral("1:1 实寸矢量多页拼接"), 0);
    RichTooltipManager::instance().attach(pdfModeCombo_, "export_pdf");
    topForm->addWidget(pdfModeCombo_, 1);
    vl->addLayout(topForm);

    auto* presetBar = new QHBoxLayout();
    presetBar->addWidget(new QLabel(QStringLiteral("24 层工业 DXF 图层映射表："), page));
    presetBar->addStretch(1);
    auto* aamaBtn = new QPushButton(QStringLiteral("加载 AAMA 标准预设"), page);
    RichTooltipManager::instance().attach(aamaBtn, "layer_table_settings");
    connect(aamaBtn, &QPushButton::clicked, this, [this]() { populateLayerTable(false); });
    presetBar->addWidget(aamaBtn);

    auto* acadBtn = new QPushButton(QStringLiteral("加载 AutoCAD 预设"), page);
    RichTooltipManager::instance().attach(acadBtn, "layer_table_settings");
    connect(acadBtn, &QPushButton::clicked, this, [this]() { populateLayerTable(true); });
    presetBar->addWidget(acadBtn);
    vl->addLayout(presetBar);

    layerTable_ = new QTableWidget(0, 4, page);
    layerTable_->setHorizontalHeaderLabels({
        QStringLiteral("AAMA 层号"), QStringLiteral("图层代码"), QStringLiteral("工业用途说明"), QStringLiteral("色号")
    });
    layerTable_->verticalHeader()->setVisible(false);
    layerTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    populateLayerTable(false);
    vl->addWidget(layerTable_, 1);

    return page;
}

void PreferencesDialog::populateLayerTable(bool autoCadPreset) {
    struct LayerDef { int code; const char* aama; const char* acad; const char* desc; const char* color; };
    static const LayerDef kLayers[24] = {
        {1,  "1",  "BOUNDARY",     "裁片主外轮廓线 (Cut/Boundary)",      "7 (白)"},
        {2,  "2",  "TURN_POINTS",  "轮廓主转角控制点",                    "2 (黄)"},
        {3,  "3",  "CURVE_POINTS", "弧线光滑控制点",                      "3 (绿)"},
        {4,  "4",  "NOTCH_V",      "外轮廓 V/I/T 剪口刀口",               "1 (红)"},
        {5,  "5",  "GRADE_RULE",   "AAMA 标记参考点",                     "6 (品红)"},
        {6,  "6",  "MIRROR_AXIS",  "对称半片镜像轴线",                    "4 (青)"},
        {7,  "7",  "GRAINLINE",    "主布纹基线 (Grainline)",              "3 (绿)"},
        {8,  "8",  "INTERNAL",     "内部草图与工艺参考线",                "5 (蓝)"},
        {9,  "9",  "STRIPE_REF",   "条格对格参考线",                      "8 (灰)"},
        {10, "10", "PLAID_REF",    "格子对格参考线",                      "8 (灰)"},
        {11, "11", "CUTOUT",       "内部闭合挖孔裁剪线",                  "1 (红)"},
        {12, "12", "DRILL_HOLE",   "钻孔 / 省尖止口 / 钮位",              "2 (黄)"},
        {13, "13", "DRILL_MARK",   "内部钻孔标注圆",                      "2 (黄)"},
        {14, "14", "SEW_LINE",     "净样车缝轮廓线 (Sew Line)",           "4 (青)"},
        {15, "15", "ANNOTATION",   "裁片名称/面料/数量文字",              "7 (白)"},
        {16, "16", "DART_LINE",    "省道折线与省帽",                      "6 (品红)"},
        {17, "17", "PLEAT_LINE",   "刀褶/工字褶折痕线",                   "6 (品红)"},
        {18, "18", "FOLD_LINE",    "对折线 / 折边参考线",                 "4 (青)"},
        {19, "19", "BUTTON_HOLE",  "扣眼与钉扣位置",                      "2 (黄)"},
        {20, "20", "TRACK_LINE",   "痕迹线历史对照虚影",                  "8 (灰)"},
        {21, "21", "CONSTRAINT",   "跨片参数化约束标记",                  "3 (绿)"},
        {22, "22", "POM_DIM",      "POM 尺寸标注与测量线",                "3 (绿)"},
        {23, "23", "PLOT_FRAME",   "绘图机分页框与定位十字",              "9 (浅灰)"},
        {24, "24", "NOTES",        "工艺单附加备注图层",                  "7 (白)"}
    };

    layerTable_->setRowCount(24);
    for (int i = 0; i < 24; ++i) {
        layerTable_->setRowHeight(i, 23);
        layerTable_->setItem(i, 0, new QTableWidgetItem(QString::number(kLayers[i].code)));
        layerTable_->setItem(i, 1, new QTableWidgetItem(QString::fromLatin1(autoCadPreset ? kLayers[i].acad : kLayers[i].aama)));
        layerTable_->setItem(i, 2, new QTableWidgetItem(QString::fromUtf8(kLayers[i].desc)));
        layerTable_->setItem(i, 3, new QTableWidgetItem(QString::fromUtf8(kLayers[i].color)));
    }
}

void PreferencesDialog::syncControlsFromState() {
    updating_ = true;
    classicCard_->setChecked(state_.uiMode == 0);
    modernCard_->setChecked(state_.uiMode == 1);
    linkShortcutChk_->setChecked(!shortcuts_.isIndependentOverride());
    cursorHintChk_->setChecked(state_.showCursorHint);

    darkThemeBtn_->setChecked(state_.darkTheme);
    lightThemeBtn_->setChecked(!state_.darkTheme);
    linePreview_->setConfig(state_.lineStyle);
    linePreview_->setDarkTheme(state_.darkTheme);
    showGridChk_->setChecked(state_.showGrid);

    const int profIdx = shortcutProfileCombo_->findData(static_cast<int>(shortcuts_.profile()));
    if (profIdx >= 0) shortcutProfileCombo_->setCurrentIndex(profIdx);
    indepOverrideChk_->setChecked(shortcuts_.isIndependentOverride());
    refreshShortcutTable(shortcutSearchEdit_->text());

    const int uIdx = unitCombo_->findData(static_cast<int>(state_.unit));
    if (uIdx >= 0) unitCombo_->setCurrentIndex(uIdx);
    precisionSpin_->setValue(state_.decimalPrecision);
    gridSpacingSpin_->setValue(state_.gridSpacingMm);
    snapRadiusSpin_->setValue(state_.snapRadiusPx);

    seamSpin_->setValue(state_.defaultSeamMm);
    cornerCombo_->setCurrentIndex(std::clamp(static_cast<int>(state_.defaultCorner), 0, cornerCombo_->count() - 1));
    const int nIdx = notchTypeCombo_->findData(static_cast<int>(state_.defaultNotchType));
    if (nIdx >= 0) notchTypeCombo_->setCurrentIndex(nIdx);
    notchWSpin_->setValue(state_.defaultNotchWidthMm);
    notchDSpin_->setValue(state_.defaultNotchDepthMm);
    dartWSpin_->setValue(state_.defaultDartWidthMm);
    dartDSpin_->setValue(state_.defaultDartDepthMm);
    pleatDSpin_->setValue(state_.defaultPleatDepthMm);

    exportScaleSpin_->setValue(state_.exportScale);
    pdfModeCombo_->setCurrentIndex(state_.exportPdfTechPackA4 ? 0 : 1);
    updating_ = false;
}

void PreferencesDialog::collectStateFromControls() {
    state_.uiMode = modernCard_->isChecked() ? 1 : 0;
    state_.darkTheme = darkThemeBtn_->isChecked();
    state_.showCursorHint = cursorHintChk_->isChecked();
    state_.showGrid = showGridChk_->isChecked();
    state_.unit = static_cast<UnitMode>(unitCombo_->currentData().toInt());
    state_.decimalPrecision = precisionSpin_->value();
    state_.gridSpacingMm = gridSpacingSpin_->value();
    state_.snapRadiusPx = snapRadiusSpin_->value();
    state_.defaultSeamMm = seamSpin_->value();
    state_.defaultCorner = static_cast<CornerType>(cornerCombo_->currentData().toInt());
    state_.defaultNotchType = static_cast<pds::geo::NotchType>(notchTypeCombo_->currentData().toInt());
    state_.defaultNotchWidthMm = notchWSpin_->value();
    state_.defaultNotchDepthMm = notchDSpin_->value();
    state_.defaultDartWidthMm = dartWSpin_->value();
    state_.defaultDartDepthMm = dartDSpin_->value();
    state_.defaultPleatDepthMm = pleatDSpin_->value();
    state_.exportScale = exportScaleSpin_->value();
    state_.exportPdfTechPackA4 = (pdfModeCombo_->currentData().toInt() == 1);
}

void PreferencesDialog::refreshShortcutTable(const QString& filter) {
    const QString q = filter.trimmed();
    const auto& bindings = shortcuts_.allBindings();
    shortcutTable_->setRowCount(0);
    int row = 0;
    for (const auto& b : bindings) {
        const QString cat = QString::fromStdString(b.categoryZh);
        const QString lbl = QString::fromStdString(b.labelZh);
        const QString opt = QString::fromStdString(b.optitexKey);
        const QString mod = QString::fromStdString(b.modernKey);
        const QString eff = QString::fromStdString(shortcuts_.effectiveKey(b.actionId));
        if (!q.isEmpty() &&
            !cat.contains(q, Qt::CaseInsensitive) &&
            !lbl.contains(q, Qt::CaseInsensitive) &&
            !eff.contains(q, Qt::CaseInsensitive)) {
            continue;
        }
        shortcutTable_->insertRow(row);
        shortcutTable_->setRowHeight(row, 24);
        shortcutTable_->setItem(row, 0, new QTableWidgetItem(cat));
        auto* lblIt = new QTableWidgetItem(lbl);
        lblIt->setData(Qt::UserRole, QString::fromStdString(b.actionId));
        shortcutTable_->setItem(row, 1, lblIt);
        shortcutTable_->setItem(row, 2, new QTableWidgetItem(opt));
        shortcutTable_->setItem(row, 3, new QTableWidgetItem(mod));
        auto* effIt = new QTableWidgetItem(eff);
        if (!b.customKey.empty()) effIt->setForeground(QColor("#3AA0FF"));
        shortcutTable_->setItem(row, 4, effIt);
        ++row;
    }
}

void PreferencesDialog::resetDefaults() {
    state_ = PreferencesState{};
    shortcuts_.setIndependentOverride(false);
    shortcuts_.setProfile(ShortcutProfile::OptitexNative);
    shortcuts_.resetCustomKeys();
    syncControlsFromState();
}

// ============================================================================
// 2. BatchRunnerDialog (.btf Batch Workbench)
// ============================================================================
BatchRunnerDialog::BatchRunnerDialog(pds::history::HistoryManager& history,
                                     bool darkTheme,
                                     QWidget* parent)
    : QDialog(parent), history_(history), dark_(darkTheme),
      engine_(std::make_unique<pds::batch::BatchEngine>()) {
    setWindowTitle(QStringLiteral("批处理脚本 (.btf) 执行器"));
    setWindowIcon(PdsIconRegistry::icon("batch_run", dark_, 20));
    resize(820, 560);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);

    auto addBtn = [&](const QString& text, const QString& icon, bool primary, const std::function<void()>& fn) {
        auto* b = new QPushButton(PdsIconRegistry::icon(icon, dark_, 16), text, this);
        if (primary) b->setProperty("primary", true);
        RichTooltipManager::instance().attach(b, "open_batch_runner");
        connect(b, &QPushButton::clicked, this, fn);
        bar->addWidget(b);
        return b;
    };

    addBtn(QStringLiteral("打开 .btf"), "open_file", false, [this]() { openScriptFile(); });
    addBtn(QStringLiteral("保存 .btf"), "save", false, [this]() { saveScriptFile(); });
    addBtn(QStringLiteral("插入模板"), "sample", false, [this]() { insertSampleTemplate(); });
    bar->addSpacing(8);
    addBtn(QStringLiteral("▶ 运行全部"), "batch_run", true, [this]() { runScript(false); });
    addBtn(QStringLiteral("⏭ 跳过继续"), "redo", false, [this]() { runScript(true); });
    addBtn(QStringLiteral("⏹ 停止"), "delete", false, [this]() { stopScript(); });
    bar->addStretch(1);
    addBtn(QStringLiteral("导出日志"), "export_csv", false, [this]() { exportLogReport(); });
    root->addLayout(bar);

    applyToLiveDocChk_ = new QCheckBox(QStringLiteral("直接作用于当前打开的工作区文档（取消勾选则在独立副本沙箱试跑）"), this);
    applyToLiveDocChk_->setChecked(true);
    RichTooltipManager::instance().attach(applyToLiveDocChk_, "open_batch_runner");
    root->addWidget(applyToLiveDocChk_);

    auto* splitter = new QSplitter(Qt::Vertical, this);

    editor_ = new QPlainTextEdit(splitter);
    editor_->setPlaceholderText(QStringLiteral(
        "; PatternStudio .btf 批处理脚本示例（# 或 ; 开头为注释）\n"
        "LOAD_SAMPLE 0\n"
        "SET_SEAM 12 *\n"
        "SET_CORNER Miter *\n"
        "VERIFY_NAMES\n"
        "RECOMPUTE_POM\n"));
    QFont mono(QStringLiteral("Consolas"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSize(10);
    editor_->setFont(mono);
    splitter->addWidget(editor_);

    logTable_ = new QTableWidget(0, 4, splitter);
    logTable_->setHorizontalHeaderLabels({
        QStringLiteral("行号"), QStringLiteral("状态"), QStringLiteral("执行指令"), QStringLiteral("输出信息")
    });
    logTable_->verticalHeader()->setVisible(false);
    logTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    logTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    logTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    logTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    logTable_->setColumnWidth(0, 52);
    logTable_->setColumnWidth(1, 68);
    logTable_->setColumnWidth(2, 230);
    logTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    splitter->addWidget(logTable_);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    root->addWidget(splitter, 1);

    auto* foot = new QHBoxLayout();
    progressBar_ = new QProgressBar(this);
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
    progressBar_->setFixedWidth(180);
    foot->addWidget(progressBar_);

    statusLabel_ = new QLabel(QStringLiteral("就绪 — 支持 OPEN / SAVE / SET_SEAM / SET_CORNER / SCALE / SOLVE_CONSTRAINTS / EXPORT_DXF|SVG|PDF|PLT|CSV / NEST"), this);
    foot->addWidget(statusLabel_, 1);

    auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    RichTooltipManager::instance().attach(closeBtn, "open_batch_runner");
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    foot->addWidget(closeBtn);
    root->addLayout(foot);

    insertSampleTemplate();
    attachTooltipsToImplicitButtons(this, "open_batch_runner");
}

BatchRunnerDialog::~BatchRunnerDialog() = default;

void BatchRunnerDialog::setScriptText(const QString& text) {
    editor_->setPlainText(text);
}

QString BatchRunnerDialog::scriptText() const {
    return editor_->toPlainText();
}

void BatchRunnerDialog::openScriptFile() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开批处理脚本"), currentScriptDir_,
        QStringLiteral("批处理脚本 (*.btf *.txt);;所有文件 (*.*)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        editor_->setPlainText(QString::fromUtf8(f.readAll()));
        currentScriptDir_ = QFileInfo(path).absolutePath();
        statusLabel_->setText(QStringLiteral("已加载脚本：%1").arg(QFileInfo(path).fileName()));
    }
}

void BatchRunnerDialog::saveScriptFile() {
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存批处理脚本"), currentScriptDir_,
        QStringLiteral("批处理脚本 (*.btf)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        f.write(editor_->toPlainText().toUtf8());
        currentScriptDir_ = QFileInfo(path).absolutePath();
        statusLabel_->setText(QStringLiteral("已保存脚本：%1").arg(QFileInfo(path).fileName()));
    }
}

void BatchRunnerDialog::insertSampleTemplate() {
    editor_->setPlainText(QStringLiteral(
        "; PatternStudio 2D 工业批处理脚本 (.btf)\n"
        "ECHO === 开始批量工艺检查与导出 ===\n"
        "SET_SEAM 10 *\n"
        "SET_CORNER Miter *\n"
        "CLEANUP_POINTS 0.25\n"
        "SOLVE_CONSTRAINTS\n"
        "VERIFY_NAMES\n"
        "RECOMPUTE_POM\n"
        "ARRANGE_WORKSPACE 30\n"
        "ECHO === 批处理执行完毕 ===\n"));
}

void BatchRunnerDialog::runScript(bool continueAfterError) {
    stopFlag_.store(false);
    if (!engine_) engine_ = std::make_unique<pds::batch::BatchEngine>();

    pds::history::HistoryManager* target = &history_;
    if (!continueAfterError) {
        engine_->loadScriptText(editor_->toPlainText().toStdString(), currentScriptDir_.toStdString());
        if (!applyToLiveDocChk_->isChecked()) {
            scratchHistory_ = std::make_unique<pds::history::HistoryManager>();
            scratchHistory_->reset(history_.document(), "批处理沙箱副本");
            target = scratchHistory_.get();
        } else {
            scratchHistory_.reset();
        }
    } else if (!applyToLiveDocChk_->isChecked()) {
        if (!scratchHistory_) {
            scratchHistory_ = std::make_unique<pds::history::HistoryManager>();
            scratchHistory_->reset(history_.document(), "批处理沙箱副本");
        }
        target = scratchHistory_.get();
    }

    const auto res = continueAfterError
        ? engine_->continueRun(*target, true, &stopFlag_)
        : engine_->runAll(*target, &stopFlag_);

    logTable_->setRowCount(static_cast<int>(res.logs.size()));
    int okCnt = 0, failCnt = 0;
    for (int i = 0; i < static_cast<int>(res.logs.size()); ++i) {
        const auto& lg = res.logs[static_cast<size_t>(i)];
        logTable_->setRowHeight(i, 24);
        logTable_->setItem(i, 0, new QTableWidgetItem(QString::number(lg.lineNo)));
        auto* stIt = new QTableWidgetItem(lg.ok ? QStringLiteral("✓ OK") : QStringLiteral("✗ FAIL"));
        stIt->setForeground(lg.ok ? QColor("#4EC994") : QColor("#FF6B6B"));
        logTable_->setItem(i, 1, stIt);
        logTable_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(lg.command)));
        logTable_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(lg.message)));
        if (lg.ok) ++okCnt; else ++failCnt;
    }

    progressBar_->setValue(res.totalLines > 0 ? (res.currentLine * 100 / res.totalLines) : 100);
    statusLabel_->setText(QStringLiteral("执行完成：%1 成功 / %2 失败%3")
                              .arg(okCnt).arg(failCnt)
                              .arg(res.stopped ? QStringLiteral("（已停止）") : QString()));
    if (applyToLiveDocChk_->isChecked() && okCnt > 0) {
        emit documentModified();
    }
}

void BatchRunnerDialog::stopScript() {
    stopFlag_.store(true);
    statusLabel_->setText(QStringLiteral("已发送停止信号。"));
}

void BatchRunnerDialog::exportLogReport() {
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出批处理执行日志"), QStringLiteral("batch_log.txt"),
        QStringLiteral("文本日志 (*.txt *.log)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&f);
        for (int r = 0; r < logTable_->rowCount(); ++r) {
            out << "[L" << logTable_->item(r, 0)->text() << "] "
                << logTable_->item(r, 1)->text() << " | "
                << logTable_->item(r, 2)->text() << " -> "
                << logTable_->item(r, 3)->text() << "\n";
        }
        statusLabel_->setText(QStringLiteral("日志已导出至 %1").arg(path));
    }
}

// ============================================================================
// 3. CraftParamDialogs — SeamCornerDialog (13 Industrial Seam Corners + Preview)
// ============================================================================
namespace {

class SeamCornerPreviewCanvas : public QWidget {
public:
    explicit SeamCornerPreviewCanvas(bool dark, QWidget* parent = nullptr)
        : QWidget(parent), dark_(dark) {
        setMinimumSize(170, 130);
    }
    void setCorner(CornerType type, double paramMm) {
        type_ = type;
        paramMm_ = paramMm;
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
        p.setPen(QPen(dark_ ? QColor("#3E4A5C") : QColor("#CBD5E1"), 1.0));
        p.setBrush(dark_ ? QColor("#161C25") : QColor("#FFFFFF"));
        p.drawRoundedRect(r, 8.0, 8.0);

        // Compute real seam corner geometry from pds_geo::computeSeamCornerGeometry
        const pds::geo::Vec2 base{0.0, 0.0};
        const pds::geo::Vec2 prevDir{1.0, 0.0};
        const pds::geo::Vec2 nextDir{0.0, 1.0};
        const double w1 = 14.0, w2 = 18.0;
        const pds::geo::Vec2 prevOff{0.0, -w1};
        const pds::geo::Vec2 nextOff{w2, 0.0};
        const auto pts = pds::geo::computeSeamCornerGeometry(
            base, prevDir, nextDir, prevOff, nextOff, w1, w2, type_, paramMm_);

        const QPointF origin(r.center().x() - 10, r.center().y() + 8);
        const double sc = 2.1;
        auto toPx = [&](const pds::geo::Vec2& v) {
            return QPointF(origin.x() + v.x * sc, origin.y() - v.y * sc);
        };

        // Net sew corner (solid blue)
        p.setPen(QPen(QColor("#3AA0FF"), 2.0));
        p.drawLine(toPx({-30, 0}), toPx({0, 0}));
        p.drawLine(toPx({0, 0}), toPx({0, 26}));

        // Seam corner outline (dashed amber)
        QPolygonF seamPoly;
        seamPoly << toPx({-30, -w1});
        for (const auto& pt : pts) seamPoly << toPx(pt);
        seamPoly << toPx({w2, 26});
        p.setPen(QPen(QColor("#F2B84B"), 1.8, Qt::DashLine));
        p.drawPolyline(seamPoly);

        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#3AA0FF"));
        p.drawEllipse(toPx({0, 0}), 3.2, 3.2);
    }

private:
    bool dark_ = true;
    CornerType type_ = CornerType::Miter;
    double paramMm_ = 0.0;
};

} // namespace

SeamCornerDialog::SeamCornerDialog(CornerType initial, double initialParamMm,
                                   bool darkTheme, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("13 种工业缝角处理 (Alt+S)"));
    setWindowIcon(PdsIconRegistry::icon("seam_corner", darkTheme, 18));
    resize(450, 285);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    auto* top = new QHBoxLayout();
    auto* form = new QFormLayout();
    form->setSpacing(8);

    typeCombo_ = new QComboBox(this);
    for (int i = 0; i <= static_cast<int>(CornerType::ChamferBevel); ++i) {
        const auto ct = static_cast<CornerType>(i);
        typeCombo_->addItem(QStringLiteral("%1. %2").arg(i + 1).arg(QString::fromUtf8(pds::geo::cornerTypeNameZh(ct))), i);
    }
    typeCombo_->setCurrentIndex(static_cast<int>(initial));
    RichTooltipManager::instance().attach(typeCombo_, "seam_corner");
    form->addRow(QStringLiteral("缝角工艺："), typeCombo_);

    paramSpin_ = new QDoubleSpinBox(this);
    paramSpin_->setRange(0.0, 120.0);
    paramSpin_->setSuffix(" mm");
    paramSpin_->setValue(initialParamMm);
    RichTooltipManager::instance().attach(paramSpin_, "seam_corner");
    form->addRow(QStringLiteral("折边 / 倒角参数："), paramSpin_);

    scopeCombo_ = new QComboBox(this);
    scopeCombo_->addItem(QStringLiteral("仅当前选中的转角点"), 0);
    scopeCombo_->addItem(QStringLiteral("当前选中裁片的全部转角"), 1);
    scopeCombo_->addItem(QStringLiteral("全部可见裁片的全部转角"), 2);
    RichTooltipManager::instance().attach(scopeCombo_, "seam_corner");
    form->addRow(QStringLiteral("应用范围："), scopeCombo_);

    descLabel_ = new QLabel(QStringLiteral("自动避让自交蝴蝶结，支持下摆折边反射、信封包角、回折止口与斜切过渡。"), this);
    descLabel_->setWordWrap(true);
    descLabel_->setStyleSheet("color:#94A3B8; font-size:11px;");
    form->addRow(descLabel_);

    auto* preview = new SeamCornerPreviewCanvas(darkTheme, this);
    previewWidget_ = preview;
    preview->setCorner(initial, initialParamMm);

    auto refreshPreview = [this, preview]() {
        preview->setCorner(cornerType(), paramMm());
    };
    connect(typeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, refreshPreview);
    connect(paramSpin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, refreshPreview);

    top->addLayout(form, 1);
    top->addWidget(preview);
    root->addLayout(top, 1);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Ok), "seam_corner");
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Cancel), "seam_corner");
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);
}

CornerType SeamCornerDialog::cornerType() const {
    return static_cast<CornerType>(typeCombo_->currentData().toInt());
}
double SeamCornerDialog::paramMm() const { return paramSpin_->value(); }
int SeamCornerDialog::applyScope() const { return scopeCombo_->currentData().toInt(); }

// ============================================================================
// DartParamDialog
// ============================================================================
DartParamDialog::DartParamDialog(Mode initialMode, double defaultWidthMm,
                                 double defaultDepthMm, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("省道 / 转省与省帽参数"));
    resize(370, 290);

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    form->setSpacing(8);

    modeCombo_ = new QComboBox(this);
    modeCombo_->addItem(QStringLiteral("新建带省帽省道"), SingleWithCap);
    modeCombo_->addItem(QStringLiteral("枢轴刚体转省"), RotateRigid);
    modeCombo_->addItem(QStringLiteral("批量均布多省道"), MultiDart);
    modeCombo_->addItem(QStringLiteral("扇形展省 (FAN)"), FanSpread);
    modeCombo_->setCurrentIndex(static_cast<int>(initialMode));
    RichTooltipManager::instance().attach(modeCombo_, "dart_tool");
    form->addRow(QStringLiteral("省道工艺："), modeCombo_);

    widthSpin_ = new QDoubleSpinBox(this);
    widthSpin_->setRange(2.0, 200.0);
    widthSpin_->setSuffix(" mm");
    widthSpin_->setValue(defaultWidthMm);
    RichTooltipManager::instance().attach(widthSpin_, "dart_tool");
    form->addRow(QStringLiteral("省口宽度 / 展量："), widthSpin_);

    depthSpin_ = new QDoubleSpinBox(this);
    depthSpin_->setRange(10.0, 450.0);
    depthSpin_->setSuffix(" mm");
    depthSpin_->setValue(defaultDepthMm);
    RichTooltipManager::instance().attach(depthSpin_, "dart_tool");
    form->addRow(QStringLiteral("省道深度："), depthSpin_);

    foldCombo_ = new QComboBox(this);
    foldCombo_->addItem(QStringLiteral("向第一腿折倒（顺时针省帽）"), static_cast<int>(DartFoldDir::TowardsLeg1));
    foldCombo_->addItem(QStringLiteral("向第二腿折倒（逆时针省帽）"), static_cast<int>(DartFoldDir::TowardsLeg2));
    foldCombo_->addItem(QStringLiteral("中分居中省帽"), static_cast<int>(DartFoldDir::CenterBalanced));
    RichTooltipManager::instance().attach(foldCombo_, "dart_tool");
    form->addRow(QStringLiteral("省帽折倒方向："), foldCombo_);

    countSpin_ = new QSpinBox(this);
    countSpin_->setRange(1, 12);
    countSpin_->setValue(2);
    RichTooltipManager::instance().attach(countSpin_, "dart_multi");
    form->addRow(QStringLiteral("多省数量："), countSpin_);

    angleSpin_ = new QDoubleSpinBox(this);
    angleSpin_->setRange(1.0, 90.0);
    angleSpin_->setSuffix(" °");
    angleSpin_->setValue(12.0);
    RichTooltipManager::instance().attach(angleSpin_, "dart_pivot");
    form->addRow(QStringLiteral("枢轴旋转张角："), angleSpin_);

    drillChk_ = new QCheckBox(QStringLiteral("省尖自动生成止口钻孔标记"), this);
    drillChk_->setChecked(true);
    RichTooltipManager::instance().attach(drillChk_, "dart_tool");
    form->addRow(drillChk_);

    root->addLayout(form, 1);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Ok), "dart_tool");
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Cancel), "dart_tool");
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);
}

DartParamDialog::Mode DartParamDialog::mode() const { return static_cast<Mode>(modeCombo_->currentData().toInt()); }
double DartParamDialog::widthMm() const { return widthSpin_->value(); }
double DartParamDialog::depthMm() const { return depthSpin_->value(); }
DartFoldDir DartParamDialog::foldDir() const { return static_cast<DartFoldDir>(foldCombo_->currentData().toInt()); }
int DartParamDialog::dartCount() const { return countSpin_->value(); }
double DartParamDialog::pivotAngleDeg() const { return angleSpin_->value(); }
bool DartParamDialog::addApexDrill() const { return drillChk_->isChecked(); }

// ============================================================================
// PleatParamDialog
// ============================================================================
PleatParamDialog::PleatParamDialog(PleatKind initialKind, double defaultDepthMm, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("褶皱与褶帽参数（刀褶 / 工字褶 / 反褶 / 变量褶）"));
    resize(380, 290);

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    form->setSpacing(8);

    kindCombo_ = new QComboBox(this);
    kindCombo_->addItem(QStringLiteral("刀褶 (Knife Pleat)"), static_cast<int>(PleatKind::Knife));
    kindCombo_->addItem(QStringLiteral("工字褶 (Box Pleat)"), static_cast<int>(PleatKind::Box));
    kindCombo_->addItem(QStringLiteral("反工字褶 / 暗褶 (Inverted Box)"), static_cast<int>(PleatKind::InvertedBox));
    kindCombo_->addItem(QStringLiteral("变量褶 (Variable Pleat)"), static_cast<int>(PleatKind::Variable));
    kindCombo_->setCurrentIndex(static_cast<int>(initialKind));
    RichTooltipManager::instance().attach(kindCombo_, "create_pleat");
    form->addRow(QStringLiteral("褶皱类型："), kindCombo_);

    topDepthSpin_ = new QDoubleSpinBox(this);
    topDepthSpin_->setRange(2.0, 250.0);
    topDepthSpin_->setSuffix(" mm");
    topDepthSpin_->setValue(defaultDepthMm);
    RichTooltipManager::instance().attach(topDepthSpin_, "create_pleat");
    form->addRow(QStringLiteral("上口单折深："), topDepthSpin_);

    bottomDepthSpin_ = new QDoubleSpinBox(this);
    bottomDepthSpin_->setRange(0.0, 250.0);
    bottomDepthSpin_->setSuffix(" mm");
    bottomDepthSpin_->setValue(defaultDepthMm);
    RichTooltipManager::instance().attach(bottomDepthSpin_, "create_pleat");
    form->addRow(QStringLiteral("下口单折深（变量褶）："), bottomDepthSpin_);

    auto syncVariable = [this]() {
        const bool isVar = (pleatKind() == PleatKind::Variable);
        bottomDepthSpin_->setEnabled(isVar);
        if (!isVar) bottomDepthSpin_->setValue(topDepthSpin_->value());
    };
    connect(kindCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, syncVariable);
    connect(topDepthSpin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, syncVariable);
    syncVariable();

    countSpin_ = new QSpinBox(this);
    countSpin_->setRange(1, 20);
    countSpin_->setValue(1);
    RichTooltipManager::instance().attach(countSpin_, "pleat_multi");
    form->addRow(QStringLiteral("褶皱数量："), countSpin_);

    spacingSpin_ = new QDoubleSpinBox(this);
    spacingSpin_->setRange(5.0, 300.0);
    spacingSpin_->setSuffix(" mm");
    spacingSpin_->setValue(35.0);
    RichTooltipManager::instance().attach(spacingSpin_, "pleat_multi");
    form->addRow(QStringLiteral("多褶中心间距："), spacingSpin_);

    dirCombo_ = new QComboBox(this);
    dirCombo_->addItem(QStringLiteral("向右倒褶 (顺时针)"), 1);
    dirCombo_->addItem(QStringLiteral("向左倒褶 (逆时针)"), 0);
    RichTooltipManager::instance().attach(dirCombo_, "create_pleat");
    form->addRow(QStringLiteral("刀褶倒向："), dirCombo_);

    openChk_ = new QCheckBox(QStringLiteral("创建后直接处于展开态（自动生成褶帽与折痕刀口）"), this);
    openChk_->setChecked(true);
    RichTooltipManager::instance().attach(openChk_, "pleat_toggle");
    form->addRow(openChk_);

    root->addLayout(form, 1);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Ok), "create_pleat");
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Cancel), "create_pleat");
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);
}

PleatKind PleatParamDialog::pleatKind() const { return static_cast<PleatKind>(kindCombo_->currentData().toInt()); }
double PleatParamDialog::topDepthMm() const { return topDepthSpin_->value(); }
double PleatParamDialog::bottomDepthMm() const { return bottomDepthSpin_->value(); }
int PleatParamDialog::pleatCount() const { return countSpin_->value(); }
double PleatParamDialog::spacingMm() const { return spacingSpin_->value(); }
bool PleatParamDialog::foldRight() const { return dirCombo_->currentData().toInt() == 1; }
bool PleatParamDialog::initiallyOpen() const { return openChk_->isChecked(); }

// ============================================================================
// FullnessParamDialog
// ============================================================================
FullnessParamDialog::FullnessParamDialog(double defaultStartMm, double defaultEndMm, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("双端精确加容位 (Fullness)"));
    resize(340, 190);

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    form->setSpacing(8);

    startSpin_ = new QDoubleSpinBox(this);
    startSpin_->setRange(0.0, 300.0);
    startSpin_->setSuffix(" mm");
    startSpin_->setValue(defaultStartMm);
    RichTooltipManager::instance().attach(startSpin_, "add_fullness");
    form->addRow(QStringLiteral("起点端展宽量："), startSpin_);

    endSpin_ = new QDoubleSpinBox(this);
    endSpin_->setRange(0.0, 300.0);
    endSpin_->setSuffix(" mm");
    endSpin_->setValue(defaultEndMm);
    RichTooltipManager::instance().attach(endSpin_, "add_fullness");
    form->addRow(QStringLiteral("终点端展宽量："), endSpin_);

    symChk_ = new QCheckBox(QStringLiteral("两端平行等量展开（下摆/袖肥整体放宽）"), this);
    RichTooltipManager::instance().attach(symChk_, "add_fullness");
    connect(symChk_, &QCheckBox::toggled, this, [this](bool on) {
        endSpin_->setEnabled(!on);
        if (on) endSpin_->setValue(startSpin_->value());
    });
    connect(startSpin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (symChk_->isChecked()) endSpin_->setValue(v);
    });
    form->addRow(symChk_);
    root->addLayout(form, 1);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Ok), "add_fullness");
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Cancel), "add_fullness");
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);
}

double FullnessParamDialog::spreadStartMm() const { return startSpin_->value(); }
double FullnessParamDialog::spreadEndMm() const { return endSpin_->value(); }

// ============================================================================
// ShrinkageScaleDialog
// ============================================================================
ShrinkageScaleDialog::ShrinkageScaleDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("缩水率与比例缩放"));
    resize(370, 250);

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    form->setSpacing(8);

    scaleXSpin_ = new QDoubleSpinBox(this);
    scaleXSpin_->setRange(10.0, 300.0);
    scaleXSpin_->setDecimals(2);
    scaleXSpin_->setSuffix(" %");
    scaleXSpin_->setValue(102.0);
    RichTooltipManager::instance().attach(scaleXSpin_, "scale_piece");
    form->addRow(QStringLiteral("经向 X 缩放比例："), scaleXSpin_);

    scaleYSpin_ = new QDoubleSpinBox(this);
    scaleYSpin_->setRange(10.0, 300.0);
    scaleYSpin_->setDecimals(2);
    scaleYSpin_->setSuffix(" %");
    scaleYSpin_->setValue(103.0);
    RichTooltipManager::instance().attach(scaleYSpin_, "scale_piece");
    form->addRow(QStringLiteral("纬向 Y 缩放比例："), scaleYSpin_);

    lockAspectChk_ = new QCheckBox(QStringLiteral("锁定经纬等比缩放"), this);
    RichTooltipManager::instance().attach(lockAspectChk_, "scale_piece");
    connect(lockAspectChk_, &QCheckBox::toggled, this, [this](bool on) {
        scaleYSpin_->setEnabled(!on);
        if (on) scaleYSpin_->setValue(scaleXSpin_->value());
    });
    connect(scaleXSpin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (lockAspectChk_->isChecked()) scaleYSpin_->setValue(v);
        hintLabel_->setText(QStringLiteral("提示：100% 为原尺寸；例如洗水缩水 3% 请填 103.0%。"));
    });
    form->addRow(lockAspectChk_);

    preserveNotchesChk_ = new QCheckBox(QStringLiteral("保持剪口宽度与深度物理尺寸不变"), this);
    preserveNotchesChk_->setChecked(true);
    RichTooltipManager::instance().attach(preserveNotchesChk_, "scale_piece");
    form->addRow(preserveNotchesChk_);

    preserveDrillsChk_ = new QCheckBox(QStringLiteral("保持钻孔 / 钮位孔径物理尺寸不变"), this);
    preserveDrillsChk_->setChecked(true);
    RichTooltipManager::instance().attach(preserveDrillsChk_, "scale_piece");
    form->addRow(preserveDrillsChk_);

    scopeCombo_ = new QComboBox(this);
    scopeCombo_->addItem(QStringLiteral("仅当前选中裁片"), 0);
    scopeCombo_->addItem(QStringLiteral("全部可见工作区裁片"), 1);
    RichTooltipManager::instance().attach(scopeCombo_, "scale_piece");
    form->addRow(QStringLiteral("作用范围："), scopeCombo_);

    hintLabel_ = new QLabel(QStringLiteral("提示：100% 为原尺寸；例如洗水缩水 3% 请填 103.0%。"), this);
    hintLabel_->setStyleSheet("color:#94A3B8; font-size:11px;");
    form->addRow(hintLabel_);

    root->addLayout(form, 1);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Ok), "scale_piece");
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Cancel), "scale_piece");
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);
}

double ShrinkageScaleDialog::scaleXPercent() const { return scaleXSpin_->value(); }
double ShrinkageScaleDialog::scaleYPercent() const { return scaleYSpin_->value(); }
bool ShrinkageScaleDialog::preserveNotches() const { return preserveNotchesChk_->isChecked(); }
bool ShrinkageScaleDialog::preserveDrills() const { return preserveDrillsChk_->isChecked(); }
bool ShrinkageScaleDialog::applyToAllVisible() const { return scopeCombo_->currentData().toInt() == 1; }

// ============================================================================
// PrimitivePieceDialog
// ============================================================================
PrimitivePieceDialog::PrimitivePieceDialog(ShapeKind initialKind, double defaultSeamMm, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("参数化原型建片"));
    resize(380, 310);

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    form->setSpacing(8);

    shapeCombo_ = new QComboBox(this);
    shapeCombo_->addItem(QStringLiteral("正多边形裁片 (Polygon)"), Polygon);
    shapeCombo_->addItem(QStringLiteral("扇形裙片 / 领片 (Sector)"), Sector);
    shapeCombo_->addItem(QStringLiteral("弧形腰头 / 领座 (Arc Band)"), ArcBand);
    shapeCombo_->addItem(QStringLiteral("螺旋荷叶边 (Spiral)"), Spiral);
    shapeCombo_->addItem(QStringLiteral("插角片 (Gusset)"), Gusset);
    shapeCombo_->setCurrentIndex(static_cast<int>(initialKind));
    RichTooltipManager::instance().attach(shapeCombo_, "new_polygon_piece");
    form->addRow(QStringLiteral("原型类型："), shapeCombo_);

    nameEdit_ = new QLineEdit(QStringLiteral("新建原型裁片"), this);
    RichTooltipManager::instance().attach(nameEdit_, "new_polygon_piece");
    form->addRow(QStringLiteral("裁片名称："), nameEdit_);

    fabricCombo_ = new QComboBox(this);
    fabricCombo_->setEditable(true);
    fabricCombo_->addItems({QStringLiteral("主布"), QStringLiteral("里布"), QStringLiteral("粘合衬"), QStringLiteral("配料")});
    RichTooltipManager::instance().attach(fabricCombo_, "piece_edit_fabric");
    form->addRow(QStringLiteral("面料分类："), fabricCombo_);

    seamSpin_ = new QDoubleSpinBox(this);
    seamSpin_->setRange(0.0, 100.0);
    seamSpin_->setSuffix(" mm");
    seamSpin_->setValue(defaultSeamMm);
    RichTooltipManager::instance().attach(seamSpin_, "seam_allowance");
    form->addRow(QStringLiteral("默认缝份："), seamSpin_);

    sidesLabel_ = new QLabel(QStringLiteral("边数："), this);
    sidesSpin_ = new QSpinBox(this);
    sidesSpin_->setRange(3, 36);
    sidesSpin_->setValue(6);
    RichTooltipManager::instance().attach(sidesSpin_, "new_polygon_piece");
    form->addRow(sidesLabel_, sidesSpin_);

    paramALabel_ = new QLabel(QStringLiteral("外接半径："), this);
    paramASpin_ = new QDoubleSpinBox(this);
    paramASpin_->setRange(1.0, 3000.0);
    paramASpin_->setValue(120.0);
    RichTooltipManager::instance().attach(paramASpin_, "new_polygon_piece");
    form->addRow(paramALabel_, paramASpin_);

    paramBLabel_ = new QLabel(QStringLiteral("外半径："), this);
    paramBSpin_ = new QDoubleSpinBox(this);
    paramBSpin_->setRange(1.0, 3000.0);
    paramBSpin_->setValue(420.0);
    RichTooltipManager::instance().attach(paramBSpin_, "new_sector_piece");
    form->addRow(paramBLabel_, paramBSpin_);

    paramCLabel_ = new QLabel(QStringLiteral("展开角度："), this);
    paramCSpin_ = new QDoubleSpinBox(this);
    paramCSpin_->setRange(0.0, 3000.0);
    paramCSpin_->setValue(90.0);
    RichTooltipManager::instance().attach(paramCSpin_, "new_sector_piece");
    form->addRow(paramCLabel_, paramCSpin_);

    connect(shapeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PrimitivePieceDialog::updateLabelsForShape);
    updateLabelsForShape(static_cast<int>(initialKind));

    root->addLayout(form, 1);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Ok), "new_polygon_piece");
    RichTooltipManager::instance().attach(bb->button(QDialogButtonBox::Cancel), "new_polygon_piece");
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);
}

void PrimitivePieceDialog::updateLabelsForShape(int kindIdx) {
    const auto k = static_cast<ShapeKind>(kindIdx);
    const bool isPoly = (k == Polygon);
    sidesLabel_->setVisible(isPoly);
    sidesSpin_->setVisible(isPoly);
    paramBLabel_->setVisible(!isPoly);
    paramBSpin_->setVisible(!isPoly);
    paramCLabel_->setVisible(!isPoly);
    paramCSpin_->setVisible(!isPoly);

    if (k == Polygon) {
        nameEdit_->setText(QStringLiteral("正多边形片"));
        paramALabel_->setText(QStringLiteral("外接半径 (mm)："));
        paramASpin_->setValue(120.0);
    } else if (k == Sector) {
        nameEdit_->setText(QStringLiteral("扇形裙片"));
        paramALabel_->setText(QStringLiteral("内腰半径 (mm)："));
        paramASpin_->setValue(140.0);
        paramBLabel_->setText(QStringLiteral("外摆半径 (mm)："));
        paramBSpin_->setValue(540.0);
        paramCLabel_->setText(QStringLiteral("展开张角 (°)："));
        paramCSpin_->setValue(90.0);
    } else if (k == ArcBand) {
        nameEdit_->setText(QStringLiteral("弧形腰头"));
        paramALabel_->setText(QStringLiteral("腰头宽度 (mm)："));
        paramASpin_->setValue(45.0);
        paramBLabel_->setText(QStringLiteral("上口弧长 (mm)："));
        paramBSpin_->setValue(360.0);
        paramCLabel_->setText(QStringLiteral("下口弧长 (mm)："));
        paramCSpin_->setValue(400.0);
    } else if (k == Spiral) {
        nameEdit_->setText(QStringLiteral("螺旋荷叶边"));
        paramALabel_->setText(QStringLiteral("螺旋圈数 (turns)："));
        paramASpin_->setValue(1.5);
        paramBLabel_->setText(QStringLiteral("起始内径 (mm)："));
        paramBSpin_->setValue(40.0);
        paramCLabel_->setText(QStringLiteral("带宽 (mm)："));
        paramCSpin_->setValue(60.0);
    } else {
        nameEdit_->setText(QStringLiteral("插角片"));
        paramALabel_->setText(QStringLiteral("底宽 (mm)："));
        paramASpin_->setValue(80.0);
        paramBLabel_->setText(QStringLiteral("高度 (mm)："));
        paramBSpin_->setValue(180.0);
        paramCLabel_->setText(QStringLiteral("顶弧拱高 (mm)："));
        paramCSpin_->setValue(18.0);
    }
}

PrimitivePieceDialog::ShapeKind PrimitivePieceDialog::shapeKind() const {
    return static_cast<ShapeKind>(shapeCombo_->currentData().toInt());
}
QString PrimitivePieceDialog::pieceName() const { return nameEdit_->text().trimmed(); }
QString PrimitivePieceDialog::fabricType() const { return fabricCombo_->currentText().trimmed(); }
double PrimitivePieceDialog::seamMm() const { return seamSpin_->value(); }
int PrimitivePieceDialog::sides() const { return sidesSpin_->value(); }
double PrimitivePieceDialog::paramA() const { return paramASpin_->value(); }
double PrimitivePieceDialog::paramB() const { return paramBSpin_->value(); }
double PrimitivePieceDialog::paramC() const { return paramCSpin_->value(); }

} // namespace pds::ui
