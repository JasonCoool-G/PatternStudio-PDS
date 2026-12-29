#include "pds_ui/main_window.hpp"
#include "pds_ui/cad_canvas_widget.hpp"
#include "pds_ui/catia_toolbars.hpp"
#include "pds_ui/classic_chrome.hpp"
#include "pds_ui/classic_docks.hpp"
#include "pds_ui/fluent_ribbon.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/left_toolbox.hpp"
#include "pds_ui/line_style_dialog.hpp"
#include "pds_ui/macos_liquid_glass.hpp"
#include "pds_ui/move_point_dialog.hpp"
#include "pds_ui/nesting_dialog.hpp"
#include "pds_ui/notch_dialog.hpp"
#include "pds_ui/panels.hpp"
#include "pds_ui/pds_icons.hpp"
#include "pds_ui/piece_bar_widget.hpp"
#include "pds_ui/preferences_dialog.hpp"
#include "pds_ui/ui_animations.hpp"
#include "pds_ui/walk_options_dialog.hpp"

#include "pds_geo/geo_constraints.hpp"
#include "pds_geo/geo_measure.hpp"
#include "pds_geo/geo_ops.hpp"
#include "pds_geo/geo_seam.hpp"
#include "pds_geo/geo_workspace.hpp"
#include "pds_guide/novice_guide_dialog.hpp"
#include "pds_guide/rich_tooltip.hpp"
#include "pds_history/project_serializer.hpp"
#include "pds_io/csv_report_exporter.hpp"
#include "pds_io/dxf_exporter.hpp"
#include "pds_io/dxf_importer.hpp"
#include "pds_io/pdf_exporter.hpp"
#include "pds_io/plt_exporter.hpp"
#include "pds_io/sample_patterns.hpp"
#include "pds_io/svg_exporter.hpp"

#include <QAbstractButton>
#include <QApplication>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QShowEvent>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <functional>
#include <set>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

namespace pds::ui {

using pds::guide::NoviceGuideDialog;
using pds::guide::OnboardingTourDialog;
using pds::guide::RichTooltipManager;
using pds::io::CsvReportExporter;
using pds::io::DxfExporter;
using pds::io::DxfImporter;
using pds::io::PdfExporter;
using pds::io::PltExporter;
using pds::io::SamplePatterns;
using pds::io::SvgExporter;
using pds::tools::ShortcutProfile;
using pds::tools::ToolId;

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent),
      autosave_(),
      tools_(history_) {
#ifdef Q_OS_MACOS
    setWindowFlags(Qt::Window | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
#else
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint);
#endif
    setWindowIcon(PdsIconRegistry::icon("brand", true, 24));
    resize(1440, 900);
    setMinimumSize(1120, 680);

    loadPersistedSettings();

    FluentTheme::applyToApplication(qApp, darkTheme_);
    UiAnimationManager::instance().installOnApp(qApp);
    RichTooltipManager::instance().setDarkTheme(darkTheme_);
    RichTooltipManager::instance().installOnApp(qApp);
    connect(&RichTooltipManager::instance(), &RichTooltipManager::guideRequested,
            this, [this](const QString&) { openNoviceGuide(0); });

    buildLayout();
    buildClassicChrome();
    loadNotchDefaults();
    loadLineStyleSettings();
    connectSignals();

    // Apply persisted or default UI mode (default = ClassicPds) and theme
    const UiMode startMode = uiMode_;
    // Force initial transition cleanly
    uiMode_ = (startMode == UiMode::ClassicPds) ? UiMode::Modern : UiMode::ClassicPds;
    setUiMode(startMode, false);
    setDarkTheme(darkTheme_, false);

    // Start with empty clean doc ready for user or CLI flags
    pds::geo::PatternDocument emptyDoc;
    emptyDoc.styleName = "未命名款式";
    history_.reset(emptyDoc, "新建空白画布");
    pds::geo::syncInitialLibrary(history_.mutableDocument());
    tools_.rebuildSpatialIndex();
    refreshAllViews(true);
    updateWindowTitle();
}

MainWindow::~MainWindow() = default;

QMenuBar* MainWindow::classicMenuBar() const {
    return classicMenuBuilder_ ? classicMenuBuilder_->menuBar() : nullptr;
}

void MainWindow::loadPersistedSettings() {
    QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
    const int modeVal = settings.value(QStringLiteral("UI/Mode"), static_cast<int>(UiMode::ClassicPds)).toInt();
    uiMode_ = (modeVal == static_cast<int>(UiMode::Modern)) ? UiMode::Modern : UiMode::ClassicPds;
    darkTheme_ = settings.value(QStringLiteral("UI/DarkTheme"), true).toBool();

    const int profVal = settings.value(QStringLiteral("Shortcuts/Profile"),
                                       uiMode_ == UiMode::ClassicPds
                                           ? static_cast<int>(ShortcutProfile::OptitexNative)
                                           : static_cast<int>(ShortcutProfile::PatternStudioHabit)).toInt();
    tools_.shortcuts().setProfile(profVal == static_cast<int>(ShortcutProfile::PatternStudioHabit)
                                      ? ShortcutProfile::PatternStudioHabit
                                      : ShortcutProfile::OptitexNative);
    tools_.shortcuts().setIndependentOverride(
        settings.value(QStringLiteral("Shortcuts/IndependentOverride"), false).toBool());
    const QString scJson = settings.value(QStringLiteral("Shortcuts/StateJson")).toString();
    if (!scJson.isEmpty()) {
        tools_.shortcuts().importStateJson(scJson.toStdString());
    }

    decimalPrecision_ = std::clamp(settings.value(QStringLiteral("Units/Precision"), 2).toInt(), 0, 4);
    gridSpacingMm_ = std::clamp(settings.value(QStringLiteral("Units/GridSpacingMm"), 20.0).toDouble(), 1.0, 200.0);
    snapRadiusPx_ = std::clamp(settings.value(QStringLiteral("Units/SnapRadiusPx"), 10.0).toDouble(), 3.0, 30.0);
    tools_.defaultSeamMm = std::clamp(settings.value(QStringLiteral("Craft/DefaultSeamMm"), 10.0).toDouble(), 0.0, 100.0);
    tools_.defaultDartWidthMm = std::clamp(settings.value(QStringLiteral("Craft/DefaultDartWidthMm"), 24.0).toDouble(), 2.0, 120.0);
    tools_.defaultDartDepthMm = std::clamp(settings.value(QStringLiteral("Craft/DefaultDartDepthMm"), 90.0).toDouble(), 10.0, 350.0);
    tools_.defaultPleatDepthMm = std::clamp(settings.value(QStringLiteral("Craft/DefaultPleatDepthMm"), 20.0).toDouble(), 2.0, 150.0);
    exportScale_ = std::clamp(settings.value(QStringLiteral("Export/Scale"), 1.0).toDouble(), 0.1, 10.0);
    exportPdfTechPackA4_ = settings.value(QStringLiteral("Export/PdfTechPackA4"), true).toBool();
}

void MainWindow::saveShortcutSettings() {
    QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
    settings.setValue(QStringLiteral("Shortcuts/Profile"), static_cast<int>(tools_.shortcuts().profile()));
    settings.setValue(QStringLiteral("Shortcuts/IndependentOverride"), tools_.shortcuts().isIndependentOverride());
    settings.setValue(QStringLiteral("Shortcuts/StateJson"),
                      QString::fromStdString(tools_.shortcuts().exportStateJson()));
    settings.sync();
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
#ifdef Q_OS_WIN
    if (!winStyled_) {
        winStyled_ = true;
        HWND hwnd = reinterpret_cast<HWND>(winId());
        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        style |= (WS_THICKFRAME | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
        SetWindowLongPtrW(hwnd, GWL_STYLE, style);
        MARGINS margins{1, 1, 1, 1};
        DwmExtendFrameIntoClientArea(hwnd, &margins);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
#elif defined(Q_OS_MACOS)
    if (!winStyled_) {
        winStyled_ = true;
        macos::configureLiquidGlassWindow(this, darkTheme_, highContrastGlass_);
    }
#endif
    if (ribbon_) ribbon_->setMaximizedState(isMaximized());
    setClassicTitleMaximizedState(isMaximized());
    if (piecePanel_ && uiMode_ == UiMode::Modern) piecePanel_->adjustOverlayGeometry();
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event && event->type() == QEvent::WindowStateChange) {
        if (ribbon_) ribbon_->setMaximizedState(isMaximized());
        setClassicTitleMaximizedState(isMaximized());
    }
}

bool MainWindow::isClassicTitleDraggableAt(const QPoint& globalPos) const {
    if (!classicTitleBar_ || !classicTitleBar_->isVisible()) return false;
    const QPoint local = classicTitleBar_->mapFromGlobal(globalPos);
    if (!classicTitleBar_->rect().contains(local)) return false;
    QWidget* child = classicTitleBar_->childAt(local);
    while (child && child != classicTitleBar_) {
        if (qobject_cast<QAbstractButton*>(child)) return false;
        child = child->parentWidget();
    }
    return true;
}

void MainWindow::setClassicTitleMaximizedState(bool maximized) {
    if (classicMaxBtn_) {
        classicMaxBtn_->setIcon(FluentTheme::makeSvgIcon(
            maximized ? "win_restore" : "win_max",
            darkTheme_ ? "#DCE3EC" : "#FFFFFF", 12));
    }
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    if (eventType == "windows_generic_MSG" && message) {
        MSG* msg = static_cast<MSG*>(message);
        if (msg->message == WM_NCCALCSIZE && msg->wParam == TRUE) {
            if (IsZoomed(msg->hwnd)) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
                HMONITOR mon = MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(mon, &mi)) {
                    params->rgrc[0] = mi.rcWork;
                }
            }
            if (result) *result = 0;
            return true;
        }
        if (msg->message == WM_NCHITTEST) {
            RECT wr{};
            GetWindowRect(msg->hwnd, &wr);
            const long x = GET_X_LPARAM(msg->lParam);
            const long y = GET_Y_LPARAM(msg->lParam);
            const bool maximized = IsZoomed(msg->hwnd);
            if (!maximized) {
                const long border = 6;
                const bool left   = (x >= wr.left && x < wr.left + border);
                const bool right  = (x <= wr.right && x >= wr.right - border);
                const bool top    = (y >= wr.top && y < wr.top + border);
                const bool bottom = (y <= wr.bottom && y >= wr.bottom - border);
                if (top && left)     { *result = HTTOPLEFT;     return true; }
                if (top && right)    { *result = HTTOPRIGHT;    return true; }
                if (bottom && left)  { *result = HTBOTTOMLEFT;  return true; }
                if (bottom && right) { *result = HTBOTTOMRIGHT; return true; }
                if (left)   { *result = HTLEFT;   return true; }
                if (right)  { *result = HTRIGHT;  return true; }
                if (top)    { *result = HTTOP;    return true; }
                if (bottom) { *result = HTBOTTOM; return true; }
            }
            const QPoint gpos = QCursor::pos();
            if ((uiMode_ == UiMode::Modern && ribbon_ && ribbon_->isHeaderDraggableAt(gpos)) ||
                (uiMode_ == UiMode::ClassicPds && isClassicTitleDraggableAt(gpos))) {
                *result = HTCAPTION;
                return true;
            }
        }
    }
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

#ifndef Q_OS_WIN
bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == ribbon_ && event && ribbon_ && uiMode_ == UiMode::Modern) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && ribbon_->isHeaderDraggableAt(me->globalPosition().toPoint())) {
                if (QWindow* wh = windowHandle()) {
                    if (wh->startSystemMove()) return true;
                }
            }
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && ribbon_->isHeaderDraggableAt(me->globalPosition().toPoint())) {
                if (isMaximized()) showNormal();
                else showMaximized();
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}
#endif

void MainWindow::buildLayout() {
    // Shared top chrome container (prevents Qt setMenuWidget from deleting widgets during hot-switch!)
    topChromeContainer_ = new QWidget(this);
    topChromeContainer_->setObjectName("TopChromeContainer");
    auto* topLay = new QVBoxLayout(topChromeContainer_);
    topLay->setContentsMargins(0, 0, 0, 0);
    topLay->setSpacing(0);

    classicHeaderWrap_ = new QWidget(topChromeContainer_);
    classicHeaderWrap_->setObjectName("ClassicHeaderWrap");
    auto* classicWrapLay = new QVBoxLayout(classicHeaderWrap_);
    classicWrapLay->setContentsMargins(0, 0, 0, 0);
    classicWrapLay->setSpacing(0);

#ifndef Q_OS_MACOS
    // Sleek compact 28px frameless title bar for Classic PDS mode on Windows/Linux
    classicTitleBar_ = new QWidget(classicHeaderWrap_);
    classicTitleBar_->setObjectName("UnifiedTitleBar");
    classicTitleBar_->setAttribute(Qt::WA_StyledBackground, true);
    classicTitleBar_->setFixedHeight(28);
    auto* ctb = new QHBoxLayout(classicTitleBar_);
    ctb->setContentsMargins(8, 0, 0, 0);
    ctb->setSpacing(6);

    auto* cLogo = new QLabel(classicTitleBar_);
    cLogo->setPixmap(PdsIconRegistry::icon("brand", true, 16).pixmap(16, 16));
    cLogo->setFixedSize(18, 18);
    ctb->addWidget(cLogo);

    classicTitleLabel_ = new QLabel(QStringLiteral("PatternStudio 2D PDS — 经典模式"), classicTitleBar_);
    classicTitleLabel_->setObjectName("DocTitleLabel");
    ctb->addWidget(classicTitleLabel_);
    ctb->addStretch(1);

    auto addWinBtn = [&](const QString& icon, const QString& helpId, bool isClose) -> QToolButton* {
        auto* b = new QToolButton(classicTitleBar_);
        b->setIcon(FluentTheme::makeSvgIcon(icon, "#DCE3EC", 12));
        b->setIconSize(QSize(12, 12));
        b->setFixedSize(36, 28);
        b->setProperty(isClose ? "winClose" : "winCtrl", true);
        RichTooltipManager::instance().attach(b, helpId.toStdString());
        ctb->addWidget(b);
        return b;
    };
    classicMinBtn_ = addWinBtn("win_min", "win_minimize", false);
    classicMaxBtn_ = addWinBtn("win_max", "win_maximize", false);
    classicCloseBtn_ = addWinBtn("win_close", "win_close", true);
    connect(classicMinBtn_, &QToolButton::clicked, this, &QWidget::showMinimized);
    connect(classicMaxBtn_, &QToolButton::clicked, this, [this]() {
        if (isMaximized()) showNormal(); else showMaximized();
    });
    connect(classicCloseBtn_, &QToolButton::clicked, this, &QWidget::close);
    classicWrapLay->addWidget(classicTitleBar_);
#endif
    topLay->addWidget(classicHeaderWrap_);

    // Modern Unified Title Bar + QAT + Inline 9-Tab Bar + Collapsible Ribbon Strip
    ribbon_ = new FluentRibbon(topChromeContainer_);
#ifndef Q_OS_WIN
    ribbon_->installEventFilter(this);
#endif
    topLay->addWidget(ribbon_);
    setMenuWidget(topChromeContainer_);

    // 12 Independent CATIA-style movable/floatable/dockable perimeter QToolBars (Modern Mode)
    catiaBars_ = new CatiaToolbarManager(this);
    if (ribbon_->catiaToolbarsMenu()) {
        catiaBars_->populateVisibilityMenu(ribbon_->catiaToolbarsMenu());
    }
    modernCatiaVisState_.clear();
    for (QToolBar* tb : catiaBars_->toolbars()) {
        modernCatiaVisState_.push_back(tb && !tb->isHidden());
    }

    auto* central = new QWidget(this);
    auto* centralVBox = new QVBoxLayout(central);
    centralVBox->setContentsMargins(0, 0, 0, 0);
    centralVBox->setSpacing(0);

    // Top horizontal Piece Thumbnail Bar (Classic PDS Mode, shortcut '1')
    pieceBar_ = new PieceBarWidget(history_, tools_, central);
    centralVBox->addWidget(pieceBar_);

    auto* workspaceRow = new QWidget(central);
    auto* root = new QHBoxLayout(workspaceRow);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    canvas_ = new CadCanvasWidget(history_, tools_, workspaceRow);
    canvas_->setDarkCanvas(darkTheme_);
    root->addWidget(canvas_, 1);

    // CATIA-style Transparent Floating Specification Tree overlaid on canvas_ (Modern Mode)
    piecePanel_ = new PieceListPanel(history_, tools_, canvas_);
    piecePanel_->move(12, 24);
    piecePanel_->show();

    // Slim Right Drawer Rail (28px, Modern Mode): 属性 / 历史 toggle buttons
    rightDrawerRail_ = new QWidget(workspaceRow);
    rightDrawerRail_->setObjectName("RightDrawerRail");
    rightDrawerRail_->setAttribute(Qt::WA_StyledBackground, true);
    rightDrawerRail_->setFixedWidth(28);
    auto* railLay = new QVBoxLayout(rightDrawerRail_);
    railLay->setContentsMargins(0, 8, 0, 8);
    railLay->setSpacing(6);

    railPropsBtn_ = new QToolButton(rightDrawerRail_);
    railPropsBtn_->setText(QStringLiteral("属\n性"));
    railPropsBtn_->setProperty("drawerBtn", true);
    railPropsBtn_->setCheckable(true);
    railPropsBtn_->setChecked(false);
    railPropsBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    railPropsBtn_->setFixedHeight(56);
    RichTooltipManager::instance().attach(railPropsBtn_, "toggle_inspector_drawer");
    connect(railPropsBtn_, &QToolButton::clicked, this, [this]() {
        if (rightDrawerExpanded_ && rightDrawerTab_ == 0) setRightDrawerExpanded(false, -1, true);
        else setRightDrawerExpanded(true, 0, true);
    });
    railLay->addWidget(railPropsBtn_);

    railHistoryBtn_ = new QToolButton(rightDrawerRail_);
    railHistoryBtn_->setText(QStringLiteral("历\n史"));
    railHistoryBtn_->setProperty("drawerBtn", true);
    railHistoryBtn_->setCheckable(true);
    railHistoryBtn_->setChecked(false);
    railHistoryBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    railHistoryBtn_->setFixedHeight(56);
    RichTooltipManager::instance().attach(railHistoryBtn_, "toggle_history_drawer");
    connect(railHistoryBtn_, &QToolButton::clicked, this, [this]() {
        if (rightDrawerExpanded_ && rightDrawerTab_ == 1) setRightDrawerExpanded(false, -1, true);
        else setRightDrawerExpanded(true, 1, true);
    });
    railLay->addWidget(railHistoryBtn_);
    railLay->addStretch(1);
    root->addWidget(rightDrawerRail_);

    // Right Inspector & History Panel (Modern Mode) — COLLAPSED by default
    rightPanel_ = new InspectorHistoryPanel(history_, tools_, workspaceRow);
    rightPanel_->setMinimumWidth(0);
    rightPanel_->setMaximumWidth(0);
    rightPanel_->hide();
    rightDrawerExpanded_ = false;
    rightDrawerTab_ = 0;
    root->addWidget(rightPanel_);

    centralVBox->addWidget(workspaceRow, 1);
    setCentralWidget(central);

    // Full-width bottom FilterStatusBar (shared seamlessly across Classic & Modern UI)
    statusBar_ = new FilterStatusBar(tools_, this);
    auto* sb = statusBar();
    sb->setSizeGripEnabled(false);
    sb->setContentsMargins(0, 0, 0, 0);
    sb->addWidget(statusBar_, 1);
}

void MainWindow::buildClassicChrome() {
    // 1. Strict 7-menu Classic PDS Menu Bar inside classicHeaderWrap_
    classicMenuBuilder_ = new ClassicMenuBarBuilder(this, this);
    if (auto* lay = qobject_cast<QVBoxLayout*>(classicHeaderWrap_->layout())) {
        lay->addWidget(classicMenuBuilder_->menuBar());
    }

    // 2. 9 toggleable Classic PDS Toolbars
    classicToolbars_ = new ClassicToolbarManager(this, this);
    if (classicMenuBuilder_->toolbarsSubMenu()) {
        classicToolbars_->populateVisibilityMenu(classicMenuBuilder_->toolbarsSubMenu());
    }

    // 3. Professional Classic Dock Widgets
    auto makeDock = [this](const QString& title, const QString& objName,
                           QWidget* body, Qt::DockWidgetArea area, bool defaultVisible) -> QDockWidget* {
        auto* dock = new QDockWidget(title, this);
        dock->setObjectName(objName);
        dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea);
        dock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
        dock->setWidget(body);
        addDockWidget(area, dock);
        dock->setVisible(defaultVisible);
        classicDockStates_.push_back({dock, defaultVisible});
        connect(dock, &QDockWidget::visibilityChanged, this, [this](bool) {
            updateClassicMenuStates();
        });
        return dock;
    };

    classicToolbox_ = new ClassicToolboxDock(this);
    dockToolbox_ = makeDock(QStringLiteral("工具盒 (3)"), QStringLiteral("DockClassicToolbox"),
                            classicToolbox_, Qt::LeftDockWidgetArea, true);
    dockToolbox_->setMinimumWidth(216);
    dockToolbox_->setMaximumWidth(272);

    viewF10Panel_ = new ViewSelectionPanel(tools_, this);
    dockViewF10_ = makeDock(QStringLiteral("视图与选择过滤 (F10)"), QStringLiteral("DockViewF10"),
                            viewF10Panel_, Qt::RightDockWidgetArea, false);

    comparePanel_ = new CompareLengthPanel(history_, tools_, this);
    dockCompare_ = makeDock(QStringLiteral("长度比对表 (5)"), QStringLiteral("DockCompareLength"),
                            comparePanel_, Qt::RightDockWidgetArea, false);

    pomPanel_ = new PomTablePanel(history_, tools_, this);
    dockPom_ = makeDock(QStringLiteral("单码 POM 测量表 (7)"), QStringLiteral("DockPomTable"),
                        pomPanel_, Qt::BottomDockWidgetArea, false);

    pieceTablePanel_ = new PieceSummaryTablePanel(history_, tools_, this);
    dockPieceTable_ = makeDock(QStringLiteral("裁片总表 BOM (6)"), QStringLiteral("DockPieceSummary"),
                               pieceTablePanel_, Qt::BottomDockWidgetArea, false);

    constraintPanel_ = new ConstraintManagerPanel(history_, tools_, this);
    dockConstraints_ = makeDock(QStringLiteral("跨片约束管理 (8)"), QStringLiteral("DockConstraints"),
                                constraintPanel_, Qt::RightDockWidgetArea, false);

    classicInspectorPanel_ = new InspectorHistoryPanel(history_, tools_, this);
    dockClassicInspector_ = makeDock(QStringLiteral("属性与操作历史 (2)"), QStringLiteral("DockClassicInspector"),
                                     classicInspectorPanel_, Qt::RightDockWidgetArea, false);

    // Ensure Qt internal helper buttons (QLineEdit clear button & QTableWidget corner button)
    // carry clear Chinese tooltips so RichTooltipManager::auditWidgetTree achieves 0 missing.
    for (QAbstractButton* btn : findChildren<QAbstractButton*>()) {
        if (!btn) continue;
        if (!btn->property("pdsHelpId").toString().trimmed().isEmpty() || !btn->toolTip().trimmed().isEmpty()) {
            continue;
        }
        const char* cls = btn->metaObject()->className();
        if (qstrcmp(cls, "QLineEditIconButton") == 0) {
            btn->setToolTip(QStringLiteral("清空当前搜索关键字"));
        } else if (qstrcmp(cls, "QTableCornerButton") == 0) {
            btn->setToolTip(QStringLiteral("全选当前表格全部行"));
        }
    }
}

void MainWindow::syncClassicDockVisibility(bool showClassic) {
    if (!showClassic) {
        for (auto& entry : classicDockStates_) {
            if (entry.first) {
                entry.second = !entry.first->isHidden();
                entry.first->hide();
            }
        }
    } else {
        for (auto& entry : classicDockStates_) {
            if (entry.first) {
                entry.first->setVisible(entry.second);
            }
        }
    }
}

void MainWindow::setUiMode(UiMode mode, bool persist) {
    const bool modeChanged = (uiMode_ != mode);
    const bool toClassic = (mode == UiMode::ClassicPds);

    setUpdatesEnabled(false);

    // 1. Save outgoing mode visibility states
    if (modeChanged) {
        if (uiMode_ == UiMode::ClassicPds) {
            if (pieceBar_) classicPieceBarVisible_ = !pieceBar_->isHidden();
            syncClassicDockVisibility(false);
        } else {
            if (catiaBars_) {
                const auto& bars = catiaBars_->toolbars();
                modernCatiaVisState_.resize(bars.size(), false);
                for (size_t i = 0; i < bars.size(); ++i) {
                    modernCatiaVisState_[i] = (bars[i] && !bars[i]->isHidden());
                }
            }
        }
    }

    uiMode_ = mode;

    // 2. Toggle top chrome (zero deletion, < 15ms swap!)
    if (classicHeaderWrap_) classicHeaderWrap_->setVisible(toClassic);
    if (ribbon_) ribbon_->setVisible(!toClassic);

    // 3. Toggle Classic 9 Toolbars vs Modern 12 CATIA Toolbars
    if (classicToolbars_) classicToolbars_->setClassicModeVisible(toClassic);
    if (catiaBars_) {
        const auto& bars = catiaBars_->toolbars();
        for (size_t i = 0; i < bars.size(); ++i) {
            if (!bars[i]) continue;
            if (toClassic) {
                bars[i]->hide();
            } else {
                const bool vis = (i < modernCatiaVisState_.size()) ? modernCatiaVisState_[i] : false;
                bars[i]->setVisible(vis);
            }
        }
    }

    // 4. Toggle Classic PieceBar + Docks vs Modern Floating SpecTree + Right Drawer
    if (pieceBar_) pieceBar_->setVisible(toClassic && classicPieceBarVisible_);
    if (toClassic) {
        syncClassicDockVisibility(true);
        if (piecePanel_) piecePanel_->hide();
        if (rightDrawerRail_) rightDrawerRail_->hide();
        if (rightPanel_) rightPanel_->hide();
    } else {
        syncClassicDockVisibility(false);
        if (piecePanel_) {
            piecePanel_->show();
            piecePanel_->adjustOverlayGeometry();
        }
        if (rightDrawerRail_) rightDrawerRail_->show();
        if (rightPanel_) {
            rightPanel_->setVisible(rightDrawerExpanded_);
            rightPanel_->setMaximumWidth(rightDrawerExpanded_ ? 292 : 0);
        }
    }

    // 5. Auto-link ShortcutProfile unless user enabled Independent Override
    if (!tools_.shortcuts().isIndependentOverride()) {
        tools_.shortcuts().setProfile(toClassic ? ShortcutProfile::OptitexNative
                                                : ShortcutProfile::PatternStudioHabit);
    }

    // 6. Persist to QSettings if requested
    if (persist) {
        QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
        settings.setValue(QStringLiteral("UI/Mode"), static_cast<int>(uiMode_));
        settings.sync();
        saveShortcutSettings();
    }

    updateWindowTitle();
    updateClassicMenuStates();
    setUpdatesEnabled(true);
    if (canvas_) canvas_->update();
}

void MainWindow::updateDrawerRailChecks() {
    if (railPropsBtn_) {
        railPropsBtn_->blockSignals(true);
        railPropsBtn_->setChecked(rightDrawerExpanded_ && rightDrawerTab_ == 0);
        railPropsBtn_->blockSignals(false);
    }
    if (railHistoryBtn_) {
        railHistoryBtn_->blockSignals(true);
        railHistoryBtn_->setChecked(rightDrawerExpanded_ && rightDrawerTab_ == 1);
        railHistoryBtn_->blockSignals(false);
    }
}

void MainWindow::setRightDrawerExpanded(bool expanded, int tabIndex, bool animate) {
    if (!rightPanel_) return;
    if (tabIndex >= 0) {
        rightDrawerTab_ = tabIndex;
        rightPanel_->setCurrentTab(tabIndex);
    }
    const bool stateChanged = (rightDrawerExpanded_ != expanded);
    rightDrawerExpanded_ = expanded;
    updateDrawerRailChecks();
    if (uiMode_ != UiMode::Modern) return;
    if (!stateChanged && rightPanel_->isVisible() == expanded &&
        rightPanel_->maximumWidth() == (expanded ? 292 : 0)) {
        return;
    }

    const int targetW = expanded ? 292 : 0;
    if (animate) {
        const int fromW = rightPanel_->isVisible() ? rightPanel_->width() : 0;
        if (expanded) rightPanel_->show();
        UiAnimationManager::animateMaxWidth(rightPanel_, fromW, targetW, 180, [this]() {
            if (!rightDrawerExpanded_) rightPanel_->hide();
            if (piecePanel_) piecePanel_->adjustOverlayGeometry();
        });
    } else {
        rightPanel_->setMaximumWidth(targetW);
        rightPanel_->setVisible(expanded);
        if (expanded) rightPanel_->resize(targetW, rightPanel_->height());
        if (piecePanel_) piecePanel_->adjustOverlayGeometry();
    }
}

bool MainWindow::isSpecTreeCollapsed() const {
    return piecePanel_ ? piecePanel_->isCollapsed() : true;
}

ToolboxAccordionWidget* MainWindow::toolboxAccordion() const {
    if (!toolboxAccordion_) {
        auto* self = const_cast<MainWindow*>(this);
        toolboxAccordion_ = new ToolboxAccordionWidget(self);
        toolboxAccordion_->setWindowFlags(Qt::Tool);
        toolboxAccordion_->setWindowTitle(QStringLiteral("工具盒 (12 分类)"));
        toolboxAccordion_->resize(258, 620);
        toolboxAccordion_->hide();
        connect(toolboxAccordion_, &ToolboxAccordionWidget::toolSelected, self,
                [self](ToolId id) { self->handleToolSelected(id); });
        connect(toolboxAccordion_, &ToolboxAccordionWidget::actionTriggered, self,
                [self](const QString& act) { self->onActionTriggered(act); });
    }
    return toolboxAccordion_;
}

void MainWindow::handleToolSelected(ToolId id) {
    // Handle dialog-backed primitive creation tools cleanly
    if (id == ToolId::NewRectPiece) { onActionTriggered("new_rect_piece"); return; }
    if (id == ToolId::NewCirclePiece) { onActionTriggered("new_circle_piece"); return; }
    if (id == ToolId::NewPolygonPiece) { onActionTriggered("new_polygon_piece"); return; }
    if (id == ToolId::NewSectorPiece) { onActionTriggered("new_sector_piece"); return; }
    if (id == ToolId::NewArcPiece) { onActionTriggered("new_arc_piece"); return; }
    if (id == ToolId::NewSpiralPiece) { onActionTriggered("new_spiral_piece"); return; }
    if (id == ToolId::GussetTool) { onActionTriggered("gusset_tool"); return; }
    if (id == ToolId::ArrangeWorkspace) { onActionTriggered("arrange_workspace"); return; }
    if (id == ToolId::CleanupPoints) { onActionTriggered("cleanup_points"); return; }
    if (id == ToolId::RestorePiecePos) { onActionTriggered("restore_piece_pos"); return; }
    if (id == ToolId::VerticalGrainline) { onActionTriggered("vertical_grainline"); return; }

    tools_.setActiveTool(id);
    if (ribbon_) ribbon_->setActiveTool(id);
    if (catiaBars_) catiaBars_->setActiveTool(id);
    if (classicToolbars_) classicToolbars_->setActiveTool(id);
    if (classicToolbox_) classicToolbox_->setActiveTool(id);
    if (leftToolbox_) leftToolbox_->setActiveTool(id);
    if (toolboxAccordion_) toolboxAccordion_->setActiveTool(id);

    if (const auto* desc = pds::tools::findToolDescriptor(id)) {
        statusBar_->setToolHint(QString::fromUtf8(desc->hintZh));
    }

    auto notifyIfChanged = [this](bool changed) {
        if (changed) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
    };

    if (id == ToolId::DeleteEntity) {
        notifyIfChanged(tools_.deleteSelection(false));
    } else if (id == ToolId::RemoveSeam) {
        notifyIfChanged(tools_.removeSelectedSeam());
    } else if (id == ToolId::SwapSewCut) {
        notifyIfChanged(tools_.swapSewCutOnSelection());
    } else if (id == ToolId::CutByInternal) {
        notifyIfChanged(tools_.cutSelectedPieceByInternal());
    } else if (id == ToolId::JoinPieces) {
        notifyIfChanged(tools_.joinSelectedSegments());
    } else if (id == ToolId::HalfUnfold) {
        notifyIfChanged(tools_.unfoldSelectedHalfPiece());
    } else if (id == ToolId::BuildPiece) {
        notifyIfChanged(tools_.buildPieceFromSelectedInternal());
    } else if (id == ToolId::CloseDart) {
        notifyIfChanged(tools_.closeSelectedDart());
    } else if (id == ToolId::CreatePleat) {
        notifyIfChanged(tools_.createPleatOnSelection());
    } else if (id == ToolId::PleatLine) {
        notifyIfChanged(tools_.addPleatLineOnSelection());
    } else if (id == ToolId::HalfClose) {
        notifyIfChanged(tools_.closeSelectedHalfPiece());
    } else if (id == ToolId::ConvertInternalToSeam) {
        notifyIfChanged(tools_.convertSelectedInternalToSeam());
    } else if (id == ToolId::MirrorInternals) {
        notifyIfChanged(tools_.mirrorSelectedInternals());
    } else if (id == ToolId::MatchSeam) {
        notifyIfChanged(tools_.matchSeamOnSelection());
    } else if (id == ToolId::PleatToggle) {
        notifyIfChanged(tools_.toggleSelectedPleat());
    } else if (id == ToolId::TrimInternal) {
        notifyIfChanged(tools_.trimSelectedInternal());
    } else if (id == ToolId::TrackLineTool) {
        notifyIfChanged(tools_.saveTrackLineOnSelection());
    } else if (id == ToolId::EqualSegments && tools_.selection().segments.size() >= 2) {
        notifyIfChanged(tools_.addEqualSegmentsConstraintFromSelection());
    } else if (id == ToolId::ScalePiece && !tools_.selection().pieceIds.empty()) {
        onActionTriggered("scale_piece_dlg");
        return;
    }

    // Update floating precision numeric bar hints for active tool
    if (id == ToolId::SeamAllowance) {
        canvas_->setNumericBarHint(QStringLiteral("缝份:"), QString(), tools_.defaultSeamMm);
    } else if (id == ToolId::RoundCorner) {
        canvas_->setNumericBarHint(QStringLiteral("圆角:"), QString(), tools_.defaultFilletRadiusMm);
    } else if (id == ToolId::ChamferCorner) {
        canvas_->setNumericBarHint(QStringLiteral("切角:"), QString(), tools_.defaultChamferDistMm);
    } else if (id == ToolId::ParallelInternal) {
        canvas_->setNumericBarHint(QStringLiteral("偏移:"), QString(), tools_.defaultParallelOffsetMm);
    } else if (id == ToolId::DartTool || id == ToolId::DartPivot || id == ToolId::DartMulti) {
        canvas_->setNumericBarHint(QStringLiteral("省宽:"), QStringLiteral("省深:"),
                                   tools_.defaultDartWidthMm, tools_.defaultDartDepthMm);
    } else if (id == ToolId::SegmentLength) {
        canvas_->setNumericBarHint(QStringLiteral("目标长:"), QString(), tools_.defaultTargetSegLengthMm);
    } else if (id == ToolId::ScalePiece) {
        canvas_->setNumericBarHint(QStringLiteral("X%:"), QStringLiteral("Y%:"),
                                   tools_.defaultScaleXPercent, tools_.defaultScaleYPercent);
    } else {
        canvas_->setNumericBarHint(QStringLiteral("ΔX:"), QStringLiteral("ΔY:"), 0.0, 0.0);
    }

    if (id == ToolId::SelectSegment || id == ToolId::SelectInternal) {
        statusBar_->syncFromFilter();
        if (viewF10Panel_) viewF10Panel_->syncFromToolsFilter();
    }

    canvas_->update();
}

void MainWindow::handleLibraryAction(const QString& actionId, pds::geo::EntityId pieceId) {
    if (actionId == "lib_move_all_in") {
        if (history_.executeMutation("lib_move_all", "纸样库全部调入工作区", {},
                [](pds::geo::PatternDocument& d) {
                    return pds::geo::moveAllLibraryToWorkspace(d) > 0;
                })) {
            autosave_.notifyStep(history_);
            refreshAllViews(true);
            statusBar_->setToolHint(QStringLiteral("已将纸样库中全部裁片调入当前工作区。"));
        }
        return;
    }

    pds::geo::EntityId targetId = pieceId;
    if (targetId == pds::geo::kInvalidId && !tools_.selection().pieceIds.empty()) {
        targetId = *tools_.selection().pieceIds.begin();
    }
    if (targetId == pds::geo::kInvalidId) {
        statusBar_->setToolHint(QStringLiteral("请先选中一张裁片再执行纸样库更新操作。"));
        return;
    }

    bool changed = false;
    QString msg;
    if (actionId == "lib_replace") {
        changed = history_.executeMutation("lib_replace", "回存覆盖纸样库", {targetId},
            [targetId](pds::geo::PatternDocument& d) {
                return pds::geo::replaceLibraryFromWorkspace(d, targetId, false);
            });
        msg = QStringLiteral("已将工作区修改回存覆盖至纸样库。");
    } else if (actionId == "lib_refresh") {
        changed = history_.executeMutation("lib_refresh", "刷新纸样库副本", {targetId},
            [targetId](pds::geo::PatternDocument& d) {
                return pds::geo::refreshLibraryFromWorkspace(d, targetId);
            });
        msg = QStringLiteral("已刷新纸样库中的对应副本。");
    } else if (actionId == "lib_revert") {
        changed = history_.executeMutation("lib_revert", "从纸样库还原工作区裁片", {targetId},
            [targetId](pds::geo::PatternDocument& d) {
                return pds::geo::revertWorkspaceFromLibrary(d, targetId);
            });
        msg = QStringLiteral("已从纸样库母片还原该工作区裁片。");
    } else if (actionId == "lib_save_new") {
        changed = history_.executeMutation("lib_save_new", "另存为新纸样库裁片", {targetId},
            [targetId](pds::geo::PatternDocument& d) {
                return pds::geo::saveWorkspaceAsNewLibraryPiece(d, targetId) != pds::geo::kInvalidId;
            });
        msg = QStringLiteral("已另存为新的纸样库独立裁片。");
    } else if (actionId == "lib_separate") {
        changed = history_.executeMutation("lib_separate", "从纸样库分离裁片 (F9)", {targetId},
            [targetId](pds::geo::PatternDocument& d) {
                return pds::geo::separatePieceFromLibrary(d, targetId);
            });
        msg = QStringLiteral("已断开与纸样库母片的关联，设为独立裁片。");
    } else if (actionId == "lib_remove_workspace") {
        changed = history_.executeMutation("lib_remove_ws", "移出工作区至纸样库", {targetId},
            [targetId](pds::geo::PatternDocument& d) {
                return pds::geo::togglePieceInWorkspace(d, targetId, false);
            });
        msg = QStringLiteral("已将该裁片收起至顶部缩略栏纸样库（双击可随时调回）。");
    } else if (actionId == "lib_bring_workspace") {
        changed = history_.executeMutation("lib_bring_ws", "调入工作区", {targetId},
            [targetId](pds::geo::PatternDocument& d) {
                return pds::geo::togglePieceInWorkspace(d, targetId, true);
            });
        msg = QStringLiteral("已调入 2D 工作区。");
    }

    if (changed) {
        autosave_.notifyStep(history_);
        refreshAllViews(false);
        statusBar_->setToolHint(msg);
    }
}

void MainWindow::connectSignals() {
    connect(ribbon_, &FluentRibbon::toolSelected, this, &MainWindow::handleToolSelected);
    connect(ribbon_, &FluentRibbon::actionTriggered, this, &MainWindow::onActionTriggered);
    connect(ribbon_, &FluentRibbon::windowMinimizeRequested, this, &QWidget::showMinimized);
    connect(ribbon_, &FluentRibbon::windowMaximizeToggleRequested, this, [this]() {
        if (isMaximized()) showNormal(); else showMaximized();
    });
    connect(ribbon_, &FluentRibbon::windowCloseRequested, this, &QWidget::close);

    if (catiaBars_) {
        connect(catiaBars_, &CatiaToolbarManager::toolSelected, this, &MainWindow::handleToolSelected);
        connect(catiaBars_, &CatiaToolbarManager::actionTriggered, this, &MainWindow::onActionTriggered);
    }
    if (classicMenuBuilder_) {
        connect(classicMenuBuilder_, &ClassicMenuBarBuilder::toolSelected, this, &MainWindow::handleToolSelected);
        connect(classicMenuBuilder_, &ClassicMenuBarBuilder::actionTriggered, this, &MainWindow::onActionTriggered);
    }
    if (classicToolbars_) {
        connect(classicToolbars_, &ClassicToolbarManager::toolSelected, this, &MainWindow::handleToolSelected);
        connect(classicToolbars_, &ClassicToolbarManager::actionTriggered, this, &MainWindow::onActionTriggered);
    }
    if (classicToolbox_) {
        connect(classicToolbox_, &ClassicToolboxDock::toolSelected, this, &MainWindow::handleToolSelected);
        connect(classicToolbox_, &ClassicToolboxDock::actionTriggered, this, &MainWindow::onActionTriggered);
    }
    if (pieceBar_) {
        connect(pieceBar_, &PieceBarWidget::pieceSelected, this, [this](pds::geo::EntityId pid, bool multi) {
            if (!multi) tools_.selection().clear();
            tools_.selection().pieceIds.insert(pid);
            if (piecePanel_) piecePanel_->syncSelectionFromTools();
            if (pieceTablePanel_) pieceTablePanel_->syncSelection();
            if (rightPanel_) rightPanel_->refresh();
            if (classicInspectorPanel_) classicInspectorPanel_->refresh();
            statusBar_->setSelectionCount(tools_.selection().totalCount());
            updateClassicMenuStates();
            canvas_->update();
        });
        connect(pieceBar_, &PieceBarWidget::pieceActivated, this, [this](pds::geo::EntityId pid) {
            const auto* pc = history_.document().findPiece(pid);
            if (pc && !pc->inWorkspace) {
                handleLibraryAction("lib_bring_workspace", pid);
            }
            if (pc && pc->visible == tools_.viewingHiddenSpace()) {
                setViewingHiddenSpace(!pc->visible);
            }
            tools_.selection().clear();
            tools_.selection().pieceIds.insert(pid);
            canvas_->focusPiece(pid);
            refreshAllViews(false);
        });
        connect(pieceBar_, &PieceBarWidget::libraryActionRequested, this, &MainWindow::handleLibraryAction);
        connect(pieceBar_, &PieceBarWidget::actionTriggered, this, &MainWindow::onActionTriggered);
    }
    if (viewF10Panel_) {
        connect(viewF10Panel_, &ViewSelectionPanel::visibilityChanged, this, [this](const ViewVisibilityFlags& flags) {
            showSeamAllowance_ = flags.showSeam;
            showSegmentLengths_ = flags.showSegmentLengths;
            canvas_->setViewVisibilityFlags(flags);
            if (ribbon_) {
                ribbon_->setToggleState("toggle_seam", flags.showSeam);
                ribbon_->setToggleState("toggle_lengths", flags.showSegmentLengths);
            }
            updateClassicMenuStates();
        });
        connect(viewF10Panel_, &ViewSelectionPanel::filterChanged, this, [this]() {
            statusBar_->syncFromFilter();
            canvas_->update();
        });
    }
    if (comparePanel_) {
        connect(comparePanel_, &CompareLengthPanel::documentModified, this, [this]() {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        });
        connect(comparePanel_, &CompareLengthPanel::highlightSegmentsRequested, this,
                [this](const std::vector<pds::geo::SegmentTarget>& targets) {
                    canvas_->setHighlightedSegments(targets);
                });
    }
    if (pomPanel_) {
        connect(pomPanel_, &PomTablePanel::documentModified, this, [this]() {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        });
        connect(pomPanel_, &PomTablePanel::exportCsvRequested, this, [this]() { onExportCsv(); });
        connect(pomPanel_, &PomTablePanel::exportPdfRequested, this, [this]() { onExportPdf(true); });
    }
    if (pieceTablePanel_) {
        connect(pieceTablePanel_, &PieceSummaryTablePanel::documentModified, this, [this]() {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        });
        connect(pieceTablePanel_, &PieceSummaryTablePanel::pieceSelected, this, [this](pds::geo::EntityId pid) {
            tools_.selection().clear();
            tools_.selection().pieceIds.insert(pid);
            if (pieceBar_) pieceBar_->syncSelection();
            if (piecePanel_) piecePanel_->syncSelectionFromTools();
            if (rightPanel_) rightPanel_->refresh();
            if (classicInspectorPanel_) classicInspectorPanel_->refresh();
            statusBar_->setSelectionCount(tools_.selection().totalCount());
            updateClassicMenuStates();
            canvas_->update();
        });
        connect(pieceTablePanel_, &PieceSummaryTablePanel::focusPieceRequested, this, [this](pds::geo::EntityId pid) {
            canvas_->focusPiece(pid);
        });
        connect(pieceTablePanel_, &PieceSummaryTablePanel::exportBomCsvRequested, this, [this]() { onExportCsv(); });
    }
    if (constraintPanel_) {
        connect(constraintPanel_, &ConstraintManagerPanel::documentModified, this, [this]() {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        });
        connect(constraintPanel_, &ConstraintManagerPanel::toolSelected, this, &MainWindow::handleToolSelected);
        connect(constraintPanel_, &ConstraintManagerPanel::constraintsSolved, this, [this](bool converged, double maxRes) {
            statusBar_->setToolHint(converged
                ? QStringLiteral("跨片约束全部收敛（最大残差 %1 mm）。").arg(maxRes, 0, 'f', 3)
                : QStringLiteral("跨片约束求解完成，仍有残差 %1 mm。").arg(maxRes, 0, 'f', 2));
        });
    }
    if (classicInspectorPanel_) {
        connect(classicInspectorPanel_, &InspectorHistoryPanel::historyJumped, this, [this]() { refreshAllViews(false); });
        connect(classicInspectorPanel_, &InspectorHistoryPanel::originalDiffToggled, this, [this](bool on) {
            showOriginalDiff_ = on;
            canvas_->setShowOriginalDiff(on);
            if (ribbon_) ribbon_->setToggleState("toggle_diff", on);
            if (rightPanel_) rightPanel_->setOriginalDiffChecked(on);
            updateClassicMenuStates();
        });
        connect(classicInspectorPanel_, &InspectorHistoryPanel::toolParamsChanged, this, [this]() { saveNotchDefaults(); });
    }

    if (leftToolbox_) {
        connect(leftToolbox_, &LeftToolboxBar::toolSelected, this, &MainWindow::handleToolSelected);
        connect(leftToolbox_, &LeftToolboxBar::actionTriggered, this, &MainWindow::onActionTriggered);
    }

    connect(canvas_, &CadCanvasWidget::cursorWorldMoved, statusBar_, &FilterStatusBar::setCursorCoords);
    connect(canvas_, &CadCanvasWidget::statusHintChanged, statusBar_, &FilterStatusBar::setToolHint);
    connect(canvas_, &CadCanvasWidget::frameRendered, statusBar_, &FilterStatusBar::setFrameMs);
    connect(canvas_, &CadCanvasWidget::numericSubmitted, this, &MainWindow::onNumericSubmit);
    connect(canvas_, &CadCanvasWidget::contextActionRequested, this, &MainWindow::onActionTriggered);
    connect(canvas_, &CadCanvasWidget::toolChangeRequested, this, &MainWindow::handleToolSelected);
    connect(canvas_, &CadCanvasWidget::walkStateChanged, this, [this]() {
        if (walkDlg_ && walkDlg_->isVisible()) walkDlg_->refreshFromTools();
        updateClassicMenuStates();
    });
    connect(canvas_, &CadCanvasWidget::moveConfirmRequested, this, [this]() {
        const auto pm = tools_.pendingMoveConfirm();
        if (!pm.active || tools_.skipMovePointDialog) return;
        MovePointDialog dlg(pm.dxMm, pm.dyMm, this);
        if (dlg.exec() == QDialog::Accepted) {
            if (dlg.skipFutureDialogs()) tools_.skipMovePointDialog = true;
            tools_.adjustLastPointMove(dlg.dxMm(), dlg.dyMm());
            autosave_.notifyStep(history_);
        } else {
            tools_.cancelLastPointMove();
        }
        tools_.clearPendingMoveConfirm();
        refreshAllViews(false);
    });
    connect(canvas_, &CadCanvasWidget::notchConfirmRequested, this, [this]() {
        const auto pn = tools_.pendingNotchConfirm();
        if (!pn.active || tools_.skipNotchDialog) return;
        AddNotchDialog dlg(pn, this);
        if (dlg.exec() == QDialog::Accepted) {
            if (dlg.skipFutureDialogs()) {
                tools_.skipNotchDialog = true;
                saveNotchDefaults();
            }
            if (dlg.saveAsDefault()) {
                tools_.defaultNotchType = dlg.notchType();
                tools_.defaultNotchWidthMm = dlg.widthMm();
                tools_.defaultNotchDepthMm = dlg.depthMm();
                tools_.defaultNotchInsertPoint = pn.isOnExistingPoint ? tools_.defaultNotchInsertPoint : dlg.insertPointFirst();
                saveNotchDefaults();
            }
            tools_.adjustLastNotchPlacement(dlg.distFromPrevMm(),
                                            dlg.insertPointFirst(),
                                            dlg.notchType(),
                                            dlg.depthMm(),
                                            dlg.widthMm());
            autosave_.notifyStep(history_);
        } else {
            tools_.cancelLastNotchPlacement();
        }
        tools_.clearPendingNotchConfirm();
        refreshAllViews(false);
    });
    connect(rightPanel_, &InspectorHistoryPanel::toolParamsChanged, this, [this]() {
        saveNotchDefaults();
    });
    connect(canvas_, &CadCanvasWidget::selectionChanged, this, [this]() {
        if (piecePanel_) piecePanel_->syncSelectionFromTools();
        if (pieceBar_) pieceBar_->syncSelection();
        if (pieceTablePanel_) pieceTablePanel_->syncSelection();
        if (rightPanel_) rightPanel_->refresh();
        if (classicInspectorPanel_) classicInspectorPanel_->refresh();
        statusBar_->setSelectionCount(tools_.selection().totalCount());
        updateClassicMenuStates();
    });
    connect(canvas_, &CadCanvasWidget::documentModified, this, [this]() {
        autosave_.notifyStep(history_);
        refreshAllViews(false);
    });

    connect(piecePanel_, &PieceListPanel::documentModified, this, [this]() {
        autosave_.notifyStep(history_);
        refreshAllViews(false);
    });
    connect(piecePanel_, &PieceListPanel::focusPieceRequested, this, [this](pds::geo::EntityId pid) {
        const auto* pc = history_.document().findPiece(pid);
        if (!pc) return;
        if (pc->visible == tools_.viewingHiddenSpace()) {
            setViewingHiddenSpace(!pc->visible);
        }
        canvas_->focusPiece(pid);
    });
    connect(piecePanel_, &PieceListPanel::pieceSelected, this, [this](pds::geo::EntityId) {
        if (pieceBar_) pieceBar_->syncSelection();
        if (pieceTablePanel_) pieceTablePanel_->syncSelection();
        if (rightPanel_) rightPanel_->refresh();
        if (classicInspectorPanel_) classicInspectorPanel_->refresh();
        statusBar_->setSelectionCount(tools_.selection().totalCount());
        updateClassicMenuStates();
        canvas_->update();
    });
    connect(piecePanel_, &PieceListPanel::internalSelected, this, [this](pds::geo::EntityId, pds::geo::EntityId) {
        if (rightPanel_) rightPanel_->refresh();
        if (classicInspectorPanel_) classicInspectorPanel_->refresh();
        statusBar_->setSelectionCount(tools_.selection().totalCount());
        updateClassicMenuStates();
        canvas_->update();
    });
    connect(piecePanel_, &PieceListPanel::fabricColorChangeRequested, this, [this](const std::string& fab) {
        if (FabricColorPalette::isUnassigned(fab)) return;
        const QColor cur = FabricColorPalette::resolve(history_.document(), fab);
        const QColor picked = QColorDialog::getColor(cur, this,
            QStringLiteral("选择面料颜色 — %1").arg(QString::fromStdString(fab)));
        if (picked.isValid()) {
            if (tools_.setFabricColor(fab, picked.name().toStdString())) {
                autosave_.notifyStep(history_);
                refreshAllViews(false);
            }
        }
    });

    connect(rightPanel_, &InspectorHistoryPanel::historyJumped, this, [this]() {
        refreshAllViews(false);
    });
    connect(rightPanel_, &InspectorHistoryPanel::originalDiffToggled, this, [this](bool on) {
        showOriginalDiff_ = on;
        canvas_->setShowOriginalDiff(on);
        if (ribbon_) ribbon_->setToggleState("toggle_diff", on);
        if (classicInspectorPanel_) classicInspectorPanel_->setOriginalDiffChecked(on);
        updateClassicMenuStates();
    });

    connect(statusBar_, &FilterStatusBar::filterChanged, this, [this]() {
        if (viewF10Panel_) viewF10Panel_->syncFromToolsFilter();
        canvas_->update();
    });
    connect(statusBar_, &FilterStatusBar::seamModeToggleRequested, this, [this]() {
        onActionTriggered("toggle_sew_cut_f5");
    });
    connect(statusBar_, &FilterStatusBar::spaceSwapRequested, this, [this]() {
        setViewingHiddenSpace(!tools_.viewingHiddenSpace());
    });
    connect(statusBar_, &FilterStatusBar::spaceManagerRequested, this, [this]() {
        openSpaceManagerDialog();
    });

    // Global shortcuts (profile-aware for F3, \, F10, Ctrl+Alt+U, etc.)
    auto bindKey = [this](const QKeySequence& seq, const std::function<void()>& fn) {
        auto* sc = new QShortcut(seq, this);
        sc->setContext(Qt::WindowShortcut);
        connect(sc, &QShortcut::activated, this, fn);
    };
    bindKey(QKeySequence(Qt::Key_F1), [this]() { openNoviceGuide(0); });
    bindKey(QKeySequence(Qt::Key_F3), [this]() {
        const std::string act = tools_.shortcuts().resolveActionForKey("F3");
        if (!act.empty() && dispatchShortcutAction(act)) return;
        if (uiMode_ == UiMode::ClassicPds) onActionTriggered("toggle_lock_piece");
        else if (piecePanel_) piecePanel_->setCollapsed(!piecePanel_->isCollapsed(), true);
    });
    bindKey(QKeySequence(Qt::Key_F5), [this]() { onActionTriggered("toggle_sew_cut_f5"); });
    bindKey(QKeySequence(QStringLiteral("Shift+F5")), [this]() { onActionTriggered("swap_sew_cut"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+F5")), [this]() { onActionTriggered("convert_all_cut_f5"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+F6")), [this]() { onActionTriggered("toggle_seam"); });
    bindKey(QKeySequence(Qt::Key_F8), [this]() { onActionTriggered("toggle_lengths"); });
    bindKey(QKeySequence(Qt::Key_F9), [this]() { onActionTriggered("lib_separate"); });
    bindKey(QKeySequence(Qt::Key_F10), [this]() { onActionTriggered("panel_view_f10"); });
    bindKey(QKeySequence(Qt::Key_F11), [this]() { onActionTriggered("walk_direction"); });
    bindKey(QKeySequence(QStringLiteral("Shift+F11")), [this]() {
        if (tools_.pivotWalkPiece(+5.0)) {
            if (walkDlg_) walkDlg_->refreshFromTools();
            canvas_->update();
        }
    });
    bindKey(QKeySequence(QStringLiteral("Ctrl+F11")), [this]() {
        if (tools_.pivotWalkPiece(-5.0)) {
            if (walkDlg_) walkDlg_->refreshFromTools();
            canvas_->update();
        }
    });
    bindKey(QKeySequence(Qt::Key_F12), [this]() { onActionTriggered("walk_notch_f12"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+F12")), [this]() { onActionTriggered("walk_notch_stat"); });
    bindKey(QKeySequence(QStringLiteral("Shift+F12")), [this]() { onActionTriggered("walk_notch_walk"); });
    bindKey(QKeySequence(Qt::Key_Backslash), [this]() { openPreferencesDialog(0); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+Alt+U")), [this]() {
        setUiMode(uiMode_ == UiMode::ClassicPds ? UiMode::Modern : UiMode::ClassicPds, true);
    });
    bindKey(QKeySequence(QStringLiteral("Ctrl+Alt+S")), [this]() { onActionTriggered("solve_constraints"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+W")), [this]() { openWalkOptionsDialog(); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+C")), [this]() { onActionTriggered("edit_copy"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+V")), [this]() { onActionTriggered("edit_paste"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+A")), [this]() { onActionTriggered("edit_select_all"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+K")), [this]() { onActionTriggered("arrange_workspace"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+Q")), [this]() { onActionTriggered("cleanup_points"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+H")), [this]() { onActionTriggered("half_close"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+Alt+R")), [this]() { onActionTriggered("restore_piece_pos"); });
    bindKey(QKeySequence(Qt::Key_Home), [this]() { canvas_->fitAll(); });
    bindKey(QKeySequence::Undo, [this]() { onActionTriggered("edit_undo"); });
    bindKey(QKeySequence::Redo, [this]() { onActionTriggered("edit_redo"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+Shift+Z")), [this]() { onActionTriggered("edit_redo"); });
    bindKey(QKeySequence::Save, [this]() { onQuickSaveProject(false); });
    bindKey(QKeySequence::Open, [this]() { onQuickOpenProject(); });
    bindKey(QKeySequence(Qt::Key_Escape), [this]() {
        if (tools_.isWalkPairActive()) {
            const auto btn = QMessageBox::question(
                this, QStringLiteral("步行完成确认"),
                QStringLiteral("您想要回复步行前纸样位置?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            tools_.finishWalkAndRestore(btn == QMessageBox::No);
            if (walkDlg_) walkDlg_->refreshFromTools();
            refreshAllViews(false);
            return;
        }
        onActionTriggered("escape_select");
    });
}

bool MainWindow::dispatchShortcutAction(const std::string& resolvedAction) {
    if (resolvedAction.empty()) return false;
    if (resolvedAction.rfind("tool:", 0) == 0) {
        const std::string key = resolvedAction.substr(5);
        if (const auto* td = pds::tools::findToolByKey(key)) {
            handleToolSelected(td->id);
            return true;
        }
        return false;
    }
    if (resolvedAction == "cmd:preferences") { openPreferencesDialog(0); return true; }
    if (resolvedAction == "cmd:lock_piece") { onActionTriggered("toggle_lock_piece"); return true; }
    if (resolvedAction == "cmd:flip_h") { onActionTriggered("flip_h"); return true; }
    if (resolvedAction == "cmd:flip_v") { onActionTriggered("flip_v"); return true; }
    if (resolvedAction == "cmd:rot_seg_h") { onActionTriggered("seg_horiz"); return true; }
    if (resolvedAction == "cmd:rot_seg_v") { onActionTriggered("seg_vert"); return true; }
    if (resolvedAction == "cmd:rotate_ccw_90") { if (tools_.rotateSelectedPieces(-90.0)) refreshAllViews(false); return true; }
    if (resolvedAction == "cmd:rotate_cw_90") { if (tools_.rotateSelectedPieces(90.0)) refreshAllViews(false); return true; }
    if (resolvedAction == "cmd:rotate_ccw_1") { if (tools_.rotateSelectedPieces(-1.0)) refreshAllViews(false); return true; }
    if (resolvedAction == "cmd:rotate_ccw_5") { if (tools_.rotateSelectedPieces(-5.0)) refreshAllViews(false); return true; }
    if (resolvedAction == "cmd:rotate_cw_1") { if (tools_.rotateSelectedPieces(1.0)) refreshAllViews(false); return true; }
    if (resolvedAction == "cmd:rotate_cw_5") { if (tools_.rotateSelectedPieces(5.0)) refreshAllViews(false); return true; }
    if (resolvedAction == "cmd:switch_ui_mode") {
        setUiMode(uiMode_ == UiMode::ClassicPds ? UiMode::Modern : UiMode::ClassicPds, true);
        return true;
    }
    if (resolvedAction == "cmd:batch_runner") { openBatchRunnerDialog(); return true; }
    if (resolvedAction == "cmd:solve_constraints") { onActionTriggered("solve_constraints"); return true; }
    if (resolvedAction == "cmd:separate_library") { onActionTriggered("lib_separate"); return true; }
    if (resolvedAction == "cmd:fit_all") { canvas_->fitAll(); return true; }
    if (resolvedAction == "cmd:help_guide") { openNoviceGuide(0); return true; }
    if (resolvedAction == "panel:piece_bar") { onActionTriggered("panel_piece_bar"); return true; }
    if (resolvedAction == "panel:piece_tree") {
        if (uiMode_ == UiMode::Modern && piecePanel_) {
            piecePanel_->setCollapsed(!piecePanel_->isCollapsed(), true);
        } else {
            onActionTriggered("panel_inspector");
        }
        return true;
    }
    if (resolvedAction == "panel:toolbox") { onActionTriggered("panel_toolbox"); return true; }
    if (resolvedAction == "panel:compare_length") { onActionTriggered("panel_compare"); return true; }
    if (resolvedAction == "panel:piece_summary") { onActionTriggered("panel_piece_table"); return true; }
    if (resolvedAction == "panel:pom_table") { onActionTriggered("panel_pom"); return true; }
    if (resolvedAction == "panel:constraints") { onActionTriggered("panel_constraints"); return true; }
    if (resolvedAction == "panel:view_selection") { onActionTriggered("panel_view_f10"); return true; }
    return false;
}

void MainWindow::onActionTriggered(const QString& actionId) {
    // 1. Dual UI Hot Switch
    if (actionId == "switch_ui_modern") {
        setUiMode(UiMode::Modern, true);
        statusBar_->setToolHint(QStringLiteral("已切换至现代一体化 Ribbon 模式（文档与历史 100% 保留）。"));
        return;
    }
    if (actionId == "switch_ui_classic") {
        setUiMode(UiMode::ClassicPds, true);
        statusBar_->setToolHint(QStringLiteral("已切换至经典 PDS 模式（7 菜单 + 9 工具栏 + 顶部缩略栏 + 专业停靠面板）。"));
        return;
    }

    // 2. Classic Dock & Panel Toggles
    auto toggleDock = [this](QDockWidget* dock) {
        if (!dock) return;
        const bool next = !dock->isVisible();
        dock->setVisible(next);
        if (next) dock->raise();
        for (auto& entry : classicDockStates_) {
            if (entry.first == dock) entry.second = next;
        }
        updateClassicMenuStates();
    };
    if (actionId == "panel_piece_bar") {
        if (pieceBar_) {
            classicPieceBarVisible_ = !pieceBar_->isVisible();
            pieceBar_->setVisible(classicPieceBarVisible_);
            updateClassicMenuStates();
        }
        return;
    }
    if (actionId == "panel_toolbox") { toggleDock(dockToolbox_); return; }
    if (actionId == "panel_view_f10") { toggleDock(dockViewF10_); return; }
    if (actionId == "panel_compare") { toggleDock(dockCompare_); return; }
    if (actionId == "panel_pom") { toggleDock(dockPom_); return; }
    if (actionId == "panel_piece_table") { toggleDock(dockPieceTable_); return; }
    if (actionId == "panel_constraints") { toggleDock(dockConstraints_); return; }
    if (actionId == "panel_inspector") {
        if (uiMode_ == UiMode::ClassicPds) toggleDock(dockClassicInspector_);
        else setRightDrawerExpanded(!rightDrawerExpanded_, 0, true);
        return;
    }

    // 3. Preferences, Batch Runner & Export Suite
    if (actionId == "open_preferences") { openPreferencesDialog(0); return; }
    if (actionId == "layer_table_settings") { openPreferencesDialog(5); return; }
    if (actionId == "open_batch_runner") { openBatchRunnerDialog(); return; }
    if (actionId == "export_svg") { onExportSvg(); return; }
    if (actionId == "export_pdf") { onExportPdf(false); return; }
    if (actionId == "export_techpack_pdf") { onExportPdf(true); return; }
    if (actionId == "export_csv") { onExportCsv(); return; }
    if (actionId == "file_quit") { close(); return; }

    // 4. M24 Dual-Buffer Library Actions
    if (actionId == "lib_replace" || actionId == "lib_refresh" || actionId == "lib_revert" ||
        actionId == "lib_save_new" || actionId == "lib_separate" || actionId == "lib_remove_workspace" ||
        actionId == "lib_move_all_in") {
        handleLibraryAction(actionId, pds::geo::kInvalidId);
        return;
    }

    // 5. File / Sample / Edit
    if (actionId == "file_new") {
        pds::geo::PatternDocument doc;
        doc.styleName = "未命名款式";
        history_.reset(doc, "新建空白画布");
        pds::geo::syncInitialLibrary(history_.mutableDocument());
        currentFilePath_.clear();
        refreshAllViews(true);
    } else if (actionId == "file_import_dxf") {
        onQuickImportDxf();
    } else if (actionId == "file_open") {
        onQuickOpenProject();
    } else if (actionId == "file_save") {
        onQuickSaveProject(false);
    } else if (actionId == "file_save_as") {
        onQuickSaveProject(true);
    } else if (actionId == "file_sample_menu") {
        QMenu menu(this);
        for (const auto& s : SamplePatterns::listSamples()) {
            auto* act = menu.addAction(QString::fromStdString(s.title));
            connect(act, &QAction::triggered, this, [this, idx = s.index]() { loadSamplePattern(idx); });
        }
        menu.exec(QCursor::pos());
    } else if (actionId == "load_sample_0") {
        loadSamplePattern(0);
    } else if (actionId == "load_sample_1") {
        loadSamplePattern(1);
    } else if (actionId == "load_sample_2") {
        loadSamplePattern(2);
    } else if (actionId == "edit_undo") {
        if (history_.undo()) refreshAllViews(false);
    } else if (actionId == "edit_redo") {
        if (history_.redo()) refreshAllViews(false);
    } else if (actionId == "edit_select_all") {
        tools_.selection().clear();
        const bool showHid = tools_.viewingHiddenSpace();
        for (const auto& pc : history_.document().pieces) {
            if (pc.visible != showHid && (showHid || pc.inWorkspace)) {
                tools_.selection().pieceIds.insert(pc.id);
            }
        }
        refreshAllViews(false);
    } else if (actionId == "edit_invert_selection") {
        const auto prev = tools_.selection().pieceIds;
        tools_.selection().clear();
        const bool showHid = tools_.viewingHiddenSpace();
        for (const auto& pc : history_.document().pieces) {
            if (pc.visible != showHid && (showHid || pc.inWorkspace) && !prev.count(pc.id)) {
                tools_.selection().pieceIds.insert(pc.id);
            }
        }
        refreshAllViews(false);
    } else if (actionId == "view_fit") {
        canvas_->fitAll();
    } else if (actionId == "view_zoom_in") {
        canvas_->zoomAt(QPointF(canvas_->width() * 0.5, canvas_->height() * 0.5), 1.25);
    } else if (actionId == "view_zoom_out") {
        canvas_->zoomAt(QPointF(canvas_->width() * 0.5, canvas_->height() * 0.5), 0.8);
    } else if (actionId == "toggle_seam") {
        showSeamAllowance_ = !showSeamAllowance_;
        canvas_->setShowSeamAllowance(showSeamAllowance_);
        if (ribbon_) ribbon_->setToggleState("toggle_seam", showSeamAllowance_);
        if (viewF10Panel_) {
            auto vf = viewF10Panel_->visibilityFlags();
            vf.showSeam = showSeamAllowance_;
            viewF10Panel_->setVisibilityFlags(vf);
        }
        updateClassicMenuStates();
    } else if (actionId == "toggle_lengths") {
        showSegmentLengths_ = !showSegmentLengths_;
        canvas_->setShowSegmentLengths(showSegmentLengths_);
        if (ribbon_) ribbon_->setToggleState("toggle_lengths", showSegmentLengths_);
        if (viewF10Panel_) {
            auto vf = viewF10Panel_->visibilityFlags();
            vf.showSegmentLengths = showSegmentLengths_;
            viewF10Panel_->setVisibilityFlags(vf);
        }
        updateClassicMenuStates();
    } else if (actionId == "toggle_diff") {
        showOriginalDiff_ = !showOriginalDiff_;
        canvas_->setShowOriginalDiff(showOriginalDiff_);
        if (ribbon_) ribbon_->setToggleState("toggle_diff", showOriginalDiff_);
        if (rightPanel_) rightPanel_->setOriginalDiffChecked(showOriginalDiff_);
        if (classicInspectorPanel_) classicInspectorPanel_->setOriginalDiffChecked(showOriginalDiff_);
        if (showOriginalDiff_ && uiMode_ == UiMode::Modern) setRightDrawerExpanded(true, 1, true);
        updateClassicMenuStates();
    } else if (actionId == "toggle_piece_panel") {
        if (piecePanel_) {
            const bool nextCollapsed = !piecePanel_->isCollapsed();
            piecePanel_->setCollapsed(nextCollapsed, true);
            if (leftToolbox_) leftToolbox_->setPiecePanelExpanded(!nextCollapsed);
        }
    } else if (actionId == "toggle_hidden_space") {
        setViewingHiddenSpace(!tools_.viewingHiddenSpace());
    } else if (actionId == "open_space_manager") {
        openSpaceManagerDialog();
    } else if (actionId == "toggle_lock_piece") {
        if (tools_.toggleLockSelectedPieces()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "piece_props") {
        if (uiMode_ == UiMode::ClassicPds) {
            if (dockClassicInspector_) {
                dockClassicInspector_->show();
                dockClassicInspector_->raise();
                classicInspectorPanel_->setCurrentTab(0);
            }
        } else {
            setRightDrawerExpanded(true, 0, true);
        }
    } else if (actionId == "toggle_sew_cut_f5") {
        if (tools_.toggleSewCutModeOnSelection()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "swap_sew_cut") {
        if (tools_.swapSewCutOnSelection()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "convert_all_cut_f5") {
        if (tools_.convertAllPiecesToCutLine()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "seam_to_internal") {
        if (tools_.convertSelectedSeamToInternal()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "recalc_all_seams") {
        const int n = tools_.recalculateAllDocumentSeams();
        if (n > 0) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QStringLiteral("已重新计算 %1 片裁片缝份轮廓与工业缝角。").arg(n));
    } else if (actionId == "seam_corner_dlg") {
        SeamCornerDialog dlg(tools_.defaultCornerType, tools_.defaultSeamCornerParamMm, darkTheme_, this);
        if (dlg.exec() == QDialog::Accepted) {
            tools_.defaultCornerType = dlg.cornerType();
            tools_.defaultSeamCornerParamMm = dlg.paramMm();
            const int scope = dlg.applyScope();
            if (scope == 2) {
                for (const auto& pc : history_.document().pieces) {
                    if (pc.visible) tools_.selection().pieceIds.insert(pc.id);
                }
            }
            if (tools_.applySeamCorner(dlg.cornerType(), dlg.paramMm())) {
                autosave_.notifyStep(history_);
                refreshAllViews(false);
            }
            statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
        }
    } else if (actionId == "dart_param_dlg") {
        DartParamDialog dlg(DartParamDialog::SingleWithCap, tools_.defaultDartWidthMm, tools_.defaultDartDepthMm, this);
        if (dlg.exec() == QDialog::Accepted) {
            tools_.defaultDartWidthMm = dlg.widthMm();
            tools_.defaultDartDepthMm = dlg.depthMm();
            tools_.defaultDartFoldDir = dlg.foldDir();
            tools_.defaultMultiDartCount = dlg.dartCount();
            tools_.defaultDartOpenAngleDeg = dlg.pivotAngleDeg();
            bool ok = false;
            if (dlg.mode() == DartParamDialog::SingleWithCap) {
                ok = tools_.createDartWithCapOnSelection(dlg.widthMm(), dlg.depthMm(), dlg.foldDir());
            } else if (dlg.mode() == DartParamDialog::MultiDart) {
                ok = tools_.createMultipleDartsOnSelection(dlg.dartCount(), dlg.widthMm(), dlg.depthMm(), dlg.foldDir());
            } else if (dlg.mode() == DartParamDialog::RotateRigid) {
                handleToolSelected(ToolId::DartPivot);
                return;
            } else if (dlg.mode() == DartParamDialog::FanSpread) {
                handleToolSelected(ToolId::DartFan);
                return;
            }
            if (ok) { autosave_.notifyStep(history_); refreshAllViews(false); }
            statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
        }
    } else if (actionId == "pleat_param_dlg") {
        PleatParamDialog dlg(tools_.defaultPleatKind, tools_.defaultPleatDepthMm, this);
        if (dlg.exec() == QDialog::Accepted) {
            tools_.defaultPleatKind = dlg.pleatKind();
            tools_.defaultPleatDepthMm = dlg.topDepthMm();
            tools_.defaultPleatBottomDepthMm = dlg.bottomDepthMm();
            tools_.defaultMultiPleatCount = dlg.pleatCount();
            tools_.defaultPleatSpacingMm = dlg.spacingMm();
            tools_.defaultPleatFoldRight = dlg.foldRight();
            bool ok = false;
            if (dlg.pleatCount() > 1) {
                ok = tools_.createMultiplePleatsOnSelection(dlg.pleatCount(), dlg.pleatKind(),
                                                            dlg.topDepthMm(), dlg.spacingMm(), dlg.foldRight());
            } else {
                ok = tools_.createPleatWithCapOnSelection(dlg.pleatKind(), dlg.topDepthMm(),
                                                          dlg.bottomDepthMm(), dlg.foldRight());
            }
            if (ok) { autosave_.notifyStep(history_); refreshAllViews(false); }
            statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
        }
    } else if (actionId == "fullness_param_dlg") {
        FullnessParamDialog dlg(tools_.defaultFullnessSpreadMm, 0.0, this);
        if (dlg.exec() == QDialog::Accepted) {
            tools_.defaultFullnessSpreadMm = dlg.spreadStartMm();
            if (tools_.addFullnessOnSelection(dlg.spreadStartMm())) {
                autosave_.notifyStep(history_);
                refreshAllViews(false);
            } else {
                handleToolSelected(ToolId::AddFullness);
            }
        }
    } else if (actionId == "scale_piece_dlg") {
        ShrinkageScaleDialog dlg(this);
        if (dlg.exec() == QDialog::Accepted) {
            if (dlg.applyToAllVisible()) {
                for (const auto& pc : history_.document().pieces) {
                    if (pc.visible) tools_.selection().pieceIds.insert(pc.id);
                }
            }
            if (tools_.scaleSelectedPieces(dlg.scaleXPercent(), dlg.scaleYPercent(),
                                           dlg.preserveNotches(), dlg.preserveDrills())) {
                autosave_.notifyStep(history_);
                refreshAllViews(false);
            }
            statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
        }
    } else if (actionId == "new_polygon_piece" || actionId == "new_sector_piece" ||
               actionId == "new_arc_piece" || actionId == "new_spiral_piece" || actionId == "gusset_tool") {
        PrimitivePieceDialog::ShapeKind sk = PrimitivePieceDialog::Polygon;
        if (actionId == "new_sector_piece") sk = PrimitivePieceDialog::Sector;
        else if (actionId == "new_arc_piece") sk = PrimitivePieceDialog::ArcBand;
        else if (actionId == "new_spiral_piece") sk = PrimitivePieceDialog::Spiral;
        else if (actionId == "gusset_tool") sk = PrimitivePieceDialog::Gusset;

        PrimitivePieceDialog dlg(sk, tools_.defaultSeamMm, this);
        if (dlg.exec() == QDialog::Accepted) {
            bool ok = false;
            const std::string nm = dlg.pieceName().toStdString();
            const std::string fb = dlg.fabricType().toStdString();
            const double sm = dlg.seamMm();
            switch (dlg.shapeKind()) {
                case PrimitivePieceDialog::Polygon:
                    ok = tools_.addNewPolygonPiece(nm, dlg.sides(), dlg.paramA(), fb, sm);
                    break;
                case PrimitivePieceDialog::Sector:
                    ok = tools_.addNewSectorPiece(nm, dlg.paramA(), dlg.paramB(), dlg.paramC(), fb, sm);
                    break;
                case PrimitivePieceDialog::ArcBand:
                    ok = tools_.addNewArcPiece(nm, dlg.paramA(), dlg.paramB(), dlg.paramC(), fb, sm);
                    break;
                case PrimitivePieceDialog::Spiral:
                    ok = tools_.addNewSpiralPiece(nm, dlg.paramA(), dlg.paramB(), dlg.paramC(), fb, sm);
                    break;
                case PrimitivePieceDialog::Gusset:
                    ok = tools_.addNewGussetPiece(dlg.paramA(), dlg.paramB(), dlg.paramC(), fb);
                    break;
            }
            if (ok) {
                autosave_.notifyStep(history_);
                refreshAllViews(true);
            }
        }
    } else if (actionId == "save_placement") {
        if (history_.executeMutation("save_placement", "保存工作区固定摆放位置", {},
                [](pds::geo::PatternDocument& d) {
                    return pds::geo::savePlacementBookmark(d, "固定位置") != pds::geo::kInvalidId;
                })) {
            autosave_.notifyStep(history_);
            statusBar_->setToolHint(QStringLiteral("已保存当前工作区裁片固定摆放位置。"));
        }
    } else if (actionId == "restore_placement") {
        if (history_.executeMutation("restore_placement", "恢复已保存摆放位置", {},
                [](pds::geo::PatternDocument& d) {
                    return pds::geo::restorePlacementBookmark(d);
                })) {
            autosave_.notifyStep(history_);
            refreshAllViews(true);
            statusBar_->setToolHint(QStringLiteral("已恢复工作区已保存的摆放位置。"));
        }
    } else if (actionId == "spread_pieces") {
        if (history_.executeMutation("spread_pieces", "散开工作区裁片", {},
                [](pds::geo::PatternDocument& d) {
                    return pds::geo::spreadWorkspacePieces(d, 65.0) > 0;
                })) {
            autosave_.notifyStep(history_);
            refreshAllViews(true);
        }
    } else if (actionId == "gather_pieces") {
        if (history_.executeMutation("gather_pieces", "聚拢工作区裁片", {},
                [](pds::geo::PatternDocument& d) {
                    return pds::geo::gatherWorkspacePieces(d, 15.0) > 0;
                })) {
            autosave_.notifyStep(history_);
            refreshAllViews(true);
        }
    } else if (actionId == "verify_piece_names") {
        const auto audit = pds::geo::verifyPieceNames(history_.document());
        if (audit.ok()) {
            QMessageBox::information(this, QStringLiteral("裁片命名校验"),
                                     QStringLiteral("全部 %1 片裁片命名唯一且规范，无空名或重名冲突！").arg(history_.document().pieces.size()));
        } else {
            QString detail = QStringLiteral("发现命名问题：\n");
            if (!audit.emptyNameIds.empty()) {
                detail += QStringLiteral("- 空名称裁片：%1 片\n").arg(audit.emptyNameIds.size());
            }
            for (const auto& dup : audit.duplicateNames) {
                detail += QStringLiteral("- 重名「%1」：%2 片\n").arg(QString::fromStdString(dup.first)).arg(dup.second.size());
            }
            QMessageBox::warning(this, QStringLiteral("裁片命名校验发现冲突"), detail);
        }
    } else if (actionId == "remove_numeric_prefixes") {
        int removed = 0;
        if (history_.executeMutation("rm_num_prefix", "批量去除裁片数字前缀", {},
                [&removed](pds::geo::PatternDocument& d) {
                    removed = pds::geo::removeNumericPrefixes(d);
                    return removed > 0;
                })) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
            statusBar_->setToolHint(QStringLiteral("已清理 %1 片裁片名称前的数字编号前缀。").arg(removed));
        }
    } else if (actionId == "optimize_cut_order") {
        std::vector<pds::geo::EntityId> ids(tools_.selection().pieceIds.begin(), tools_.selection().pieceIds.end());
        if (ids.empty()) {
            for (const auto& pc : history_.document().pieces) if (pc.visible) ids.push_back(pc.id);
        }
        if (history_.executeMutation("opt_cut_order", "优化内部裁切顺序", ids,
                [ids](pds::geo::PatternDocument& d) {
                    bool any = false;
                    for (auto id : ids) {
                        if (auto* p = d.findPiece(id)) any |= pds::geo::optimizeInternalCuttingOrder(*p);
                    }
                    return any;
                })) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
            statusBar_->setToolHint(QStringLiteral("已按最近邻路径优化裁片内部裁切顺序。"));
        }
    } else if (actionId == "add_spline_points") {
        if (tools_.addSplineSupportPointsOnSelection(2.0)) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "track_line_save") {
        if (tools_.saveTrackLineOnSelection()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "clear_track_lines") {
        if (tools_.clearTrackLinesOnSelection()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "solve_constraints") {
        if (tools_.solveAllConstraints()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "walk_options_ctrl_w") {
        openWalkOptionsDialog();
    } else if (actionId == "walk_direction") {
        tools_.toggleWalkDirection();
        if (walkDlg_) walkDlg_->refreshFromTools();
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
        canvas_->update();
    } else if (actionId == "walk_notch_f12") {
        if (tools_.addWalkNotch(true, true)) { autosave_.notifyStep(history_); refreshAllViews(false); }
        if (walkDlg_) walkDlg_->refreshFromTools();
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "walk_notch_stat") {
        if (tools_.addWalkNotch(true, false)) { autosave_.notifyStep(history_); refreshAllViews(false); }
        if (walkDlg_) walkDlg_->refreshFromTools();
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "walk_notch_walk") {
        if (tools_.addWalkNotch(false, true)) { autosave_.notifyStep(history_); refreshAllViews(false); }
        if (walkDlg_) walkDlg_->refreshFromTools();
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "walk_commit") {
        if (tools_.commitWalkPiecePosition()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        if (walkDlg_) walkDlg_->refreshFromTools();
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "walk_cancel") {
        tools_.cancelCurrentWalkPair();
        if (walkDlg_) walkDlg_->refreshFromTools();
        canvas_->update();
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "delete_selection") {
        if (tools_.deleteSelection(false)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "escape_select") {
        tools_.escapeToSelect();
        if (ribbon_) ribbon_->setActiveTool(ToolId::Select);
        if (catiaBars_) catiaBars_->setActiveTool(ToolId::Select);
        if (classicToolbars_) classicToolbars_->setActiveTool(ToolId::Select);
        if (classicToolbox_) classicToolbox_->setActiveTool(ToolId::Select);
        if (leftToolbox_) leftToolbox_->setActiveTool(ToolId::Select);
        if (toolboxAccordion_) toolboxAccordion_->setActiveTool(ToolId::Select);
        canvas_->update();
    } else if (actionId == "edit_copy") {
        if (tools_.copySelectedPieces()) {
            hasClipboardPieces_ = true;
            updateClassicMenuStates();
            statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
        }
    } else if (actionId == "edit_paste") {
        if (tools_.pastePieces()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "arrange_workspace") {
        if (tools_.arrangeWorkspace()) { autosave_.notifyStep(history_); refreshAllViews(true); }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "cleanup_points") {
        if (tools_.cleanupSelectedPoints()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "half_close") {
        if (tools_.closeSelectedHalfPiece()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "restore_piece_pos") {
        if (tools_.restoreSelectedPiecePosition()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "vertical_grainline") {
        if (tools_.setSelectedVerticalGrainline()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    } else if (actionId == "rotate_ccw_step") {
        if (tools_.rotateSelectedPieces(-15.0)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "rotate_cw_step") {
        if (tools_.rotateSelectedPieces(15.0)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "seg_horiz") {
        if (tools_.rotateSelectedSegmentAxis(true)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "seg_vert") {
        if (tools_.rotateSelectedSegmentAxis(false)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "align_points_h") {
        if (tools_.alignSelectedPoints(true)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "align_points_v") {
        if (tools_.alignSelectedPoints(false)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "new_rect_piece") {
        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("新建矩形裁片"));
        auto* form = new QFormLayout(&dlg);
        auto* nameEdit = new QLineEdit(QStringLiteral("新建矩形片"), &dlg);
        auto* wSpin = new QDoubleSpinBox(&dlg); wSpin->setRange(10, 5000); wSpin->setSuffix(" mm"); wSpin->setValue(240);
        auto* hSpin = new QDoubleSpinBox(&dlg); hSpin->setRange(10, 5000); hSpin->setSuffix(" mm"); hSpin->setValue(320);
        auto* fCombo = new QComboBox(&dlg); fCombo->setEditable(true);
        fCombo->addItems({QStringLiteral("主布"), QStringLiteral("里布"), QStringLiteral("粘合衬"), QStringLiteral("配料")});
        auto* sSpin = new QDoubleSpinBox(&dlg); sSpin->setRange(0, 100); sSpin->setSuffix(" mm"); sSpin->setValue(tools_.defaultSeamMm);
        form->addRow(QStringLiteral("名称:"), nameEdit);
        form->addRow(QStringLiteral("宽度:"), wSpin);
        form->addRow(QStringLiteral("高度:"), hSpin);
        form->addRow(QStringLiteral("面料:"), fCombo);
        form->addRow(QStringLiteral("缝份:"), sSpin);
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(bb);
        if (dlg.exec() == QDialog::Accepted) {
            if (tools_.addNewRectanglePiece(nameEdit->text().toStdString(), wSpin->value(), hSpin->value(),
                                            fCombo->currentText().toStdString(), sSpin->value())) {
                autosave_.notifyStep(history_);
                refreshAllViews(true);
            }
        }
    } else if (actionId == "new_circle_piece") {
        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("新建圆形裁片"));
        auto* form = new QFormLayout(&dlg);
        auto* nameEdit = new QLineEdit(QStringLiteral("新建圆形片"), &dlg);
        auto* rSpin = new QDoubleSpinBox(&dlg); rSpin->setRange(10, 2500); rSpin->setSuffix(" mm"); rSpin->setValue(120);
        auto* fCombo = new QComboBox(&dlg); fCombo->setEditable(true);
        fCombo->addItems({QStringLiteral("主布"), QStringLiteral("里布"), QStringLiteral("粘合衬"), QStringLiteral("配料")});
        auto* sSpin = new QDoubleSpinBox(&dlg); sSpin->setRange(0, 100); sSpin->setSuffix(" mm"); sSpin->setValue(tools_.defaultSeamMm);
        form->addRow(QStringLiteral("名称:"), nameEdit);
        form->addRow(QStringLiteral("半径:"), rSpin);
        form->addRow(QStringLiteral("面料:"), fCombo);
        form->addRow(QStringLiteral("缝份:"), sSpin);
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(bb);
        if (dlg.exec() == QDialog::Accepted) {
            if (tools_.addNewCirclePiece(nameEdit->text().toStdString(), rSpin->value(),
                                         fCombo->currentText().toStdString(), sSpin->value())) {
                autosave_.notifyStep(history_);
                refreshAllViews(true);
            }
        }
    } else if (actionId == "basic_seam_dlg") {
        QDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("建立基本缝份于同一纸样"));
        auto* form = new QFormLayout(&dlg);
        auto* sSpin = new QDoubleSpinBox(&dlg); sSpin->setRange(0, 100); sSpin->setSuffix(" mm"); sSpin->setValue(tools_.defaultSeamMm);
        auto* cCombo = new QComboBox(&dlg);
        for (int ci = 0; ci <= static_cast<int>(pds::geo::CornerType::ChamferBevel); ++ci) {
            auto ct = static_cast<pds::geo::CornerType>(ci);
            cCombo->addItem(QString::fromUtf8(pds::geo::cornerTypeNameZh(ct)), ci);
        }
        auto* scopeCombo = new QComboBox(&dlg);
        scopeCombo->addItem(QStringLiteral("选中裁片 (无选中则全部)"), 0);
        scopeCombo->addItem(QStringLiteral("全部可见裁片"), 1);
        form->addRow(QStringLiteral("缝份宽度:"), sSpin);
        form->addRow(QStringLiteral("转角方式:"), cCombo);
        form->addRow(QStringLiteral("应用范围:"), scopeCombo);
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(bb);
        if (dlg.exec() == QDialog::Accepted) {
            tools_.defaultSeamMm = sSpin->value();
            const auto corner = static_cast<pds::geo::CornerType>(cCombo->currentData().toInt());
            if (scopeCombo->currentData().toInt() == 1 || tools_.selection().pieceIds.empty()) {
                for (const auto& pc : history_.document().pieces) {
                    if (pc.visible) tools_.selection().pieceIds.insert(pc.id);
                }
            }
            if (tools_.applySeamAllowance(sSpin->value(), corner)) {
                autosave_.notifyStep(history_);
                refreshAllViews(false);
            }
        }
    } else if (actionId == "flip_h") {
        if (tools_.flipSelectedPieces(true)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "flip_v") {
        if (tools_.flipSelectedPieces(false)) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "align_grain") {
        if (tools_.alignSelectedPieceToGrainline()) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "reset_grain") {
        if (tools_.resetSelectedGrainlineCenter()) { autosave_.notifyStep(history_); refreshAllViews(false); }
    } else if (actionId == "export_dxf") {
        onExportDxf();
    } else if (actionId == "export_plt") {
        onExportPlt();
    } else if (actionId == "open_nesting") {
        openNestingDialog();
    } else if (actionId == "open_guide") {
        openNoviceGuide(0);
    } else if (actionId == "open_tour") {
        openOnboardingTour();
    } else if (actionId == "open_shortcuts") {
        openNoviceGuide(7);
    } else if (actionId == "open_about") {
        QMessageBox::about(
            this, QStringLiteral("关于 PatternStudio 2D CAD"),
            QStringLiteral("<h3>PatternStudio — 现代工业级纯 2D 服装制版 CAD</h3>"
                           "<p>支持经典 PDS 风格与现代一体化 Ribbon 风格<b>零重启实时热切换</b>。</p>"
                           "<p>核心能力：76 项 2D 制版工艺工具、13 种工业缝角、刚体转省与省帽、"
                           "刀/工字/反/变量褶帽、M05 跨片约束、M24 纸样库双缓冲、单码 POM 测量表、"
                           "纯 C++20 矢量 SVG/PDF/CSV/DXF/PLT 导出、分面料自动排料与 .btf 批处理引擎。</p>"));
    } else if (actionId == "theme_light") {
        setDarkTheme(false, true);
    } else if (actionId == "theme_dark") {
        setDarkTheme(true, true);
    } else if (actionId == "toggle_glass_clarity") {
        highContrastGlass_ = !highContrastGlass_;
        if (ribbon_) ribbon_->setToggleState("toggle_glass_clarity", highContrastGlass_);
#ifdef Q_OS_MACOS
        macos::updateLiquidGlassAppearance(this, darkTheme_, highContrastGlass_);
#endif
    } else if (actionId == "cursor_hint_toggle") {
        const bool next = !canvas_->showCursorToolHint();
        canvas_->setShowCursorToolHint(next);
        if (ribbon_) ribbon_->setToggleState("cursor_hint_toggle", next);
        updateClassicMenuStates();
    } else if (actionId == "catia_reset_layout") {
        if (catiaBars_) {
            catiaBars_->resetLayout();
            catiaBars_->populateVisibilityMenu(ribbon_->catiaToolbarsMenu());
        }
    } else if (actionId == "fabric_color_mgr") {
        openFabricColorDialog();
    } else if (actionId == "notch_settings") {
        openNotchSettingsDialog();
    } else if (actionId == "line_style_settings") {
        openLineStyleSettingsDialog();
    } else if (actionId == "hide_selected_pieces" || actionId == "show_selected_pieces") {
        const bool toVisible = (actionId == "show_selected_pieces");
        std::vector<pds::geo::EntityId> ids(tools_.selection().pieceIds.begin(), tools_.selection().pieceIds.end());
        if (!ids.empty() && history_.executeMutation("piece_vis_batch",
                toVisible ? "移回显示空间" : "移入隐藏空间", ids,
                [ids, toVisible](pds::geo::PatternDocument& d) {
                    bool changed = false;
                    for (auto id : ids) {
                        if (auto* p = d.findPiece(id)) {
                            if (p->visible != toVisible) { p->visible = toVisible; changed = true; }
                        }
                    }
                    return changed;
                })) {
            tools_.selection().clear();
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
    } else if (actionId == "toggle_internal_seam_f5") {
        if (tools_.toggleInternalSeamModeOnSelection()) {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        }
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    }
}

void MainWindow::setDarkTheme(bool dark, bool persist) {
    darkTheme_ = dark;
    FluentTheme::applyToApplication(qApp, dark);
    RichTooltipManager::instance().setDarkTheme(dark);
#ifdef Q_OS_MACOS
    macos::updateLiquidGlassAppearance(this, dark, highContrastGlass_);
#endif
    if (canvas_) canvas_->setDarkCanvas(dark);
    if (ribbon_) {
        ribbon_->setDarkTheme(dark);
        ribbon_->setToggleState("theme_dark", dark);
        ribbon_->setToggleState("theme_light", !dark);
    }
    if (piecePanel_) piecePanel_->setDarkTheme(dark);
    if (catiaBars_) catiaBars_->setDarkTheme(dark);
    if (classicMenuBuilder_) classicMenuBuilder_->setDarkTheme(dark);
    if (classicToolbars_) classicToolbars_->setDarkTheme(dark);
    if (pieceBar_) pieceBar_->setDarkTheme(dark);
    if (classicToolbox_) classicToolbox_->setDarkTheme(dark);
    if (viewF10Panel_) viewF10Panel_->setDarkTheme(dark);
    if (comparePanel_) comparePanel_->setDarkTheme(dark);
    if (pomPanel_) pomPanel_->setDarkTheme(dark);
    if (pieceTablePanel_) pieceTablePanel_->setDarkTheme(dark);
    if (constraintPanel_) constraintPanel_->setDarkTheme(dark);
    if (classicMinBtn_) classicMinBtn_->setIcon(FluentTheme::makeSvgIcon("win_min", dark ? "#DCE3EC" : "#FFFFFF", 12));
    setClassicTitleMaximizedState(isMaximized());
    if (classicCloseBtn_) classicCloseBtn_->setIcon(FluentTheme::makeSvgIcon("win_close", dark ? "#DCE3EC" : "#FFFFFF", 12));

    if (persist) {
        QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
        settings.setValue(QStringLiteral("UI/DarkTheme"), darkTheme_);
        settings.sync();
    }
    updateClassicMenuStates();
    refreshAllViews(false);
}

void MainWindow::openPreferencesDialog(int initialCategory) {
    PreferencesState st;
    st.uiMode = static_cast<int>(uiMode_);
    st.darkTheme = darkTheme_;
    st.showCursorHint = canvas_ ? canvas_->showCursorToolHint() : true;
    st.showGrid = canvas_ ? canvas_->viewVisibilityFlags().showGrid : true;
    if (canvas_) st.lineStyle = canvas_->lineStyleConfig();
    st.unit = history_.document().unit;
    st.decimalPrecision = decimalPrecision_;
    st.gridSpacingMm = gridSpacingMm_;
    st.snapRadiusPx = snapRadiusPx_;
    st.defaultSeamMm = tools_.defaultSeamMm;
    st.defaultCorner = tools_.defaultCornerType;
    st.defaultNotchType = tools_.defaultNotchType;
    st.defaultNotchWidthMm = tools_.defaultNotchWidthMm;
    st.defaultNotchDepthMm = tools_.defaultNotchDepthMm;
    st.defaultDartWidthMm = tools_.defaultDartWidthMm;
    st.defaultDartDepthMm = tools_.defaultDartDepthMm;
    st.defaultPleatDepthMm = tools_.defaultPleatDepthMm;
    st.exportScale = exportScale_;
    st.exportPdfTechPackA4 = exportPdfTechPackA4_;

    const UiMode beforeMode = uiMode_;
    const bool beforeDark = darkTheme_;

    PreferencesDialog dlg(st, tools_.shortcuts(), initialCategory, this);
    connect(&dlg, &PreferencesDialog::uiModePreviewRequested, this, [this](int m) {
        setUiMode(m == 1 ? UiMode::Modern : UiMode::ClassicPds, false);
    });
    connect(&dlg, &PreferencesDialog::themePreviewRequested, this, [this](bool d) {
        setDarkTheme(d, false);
    });

    auto applyState = [this](const PreferencesState& s) {
        setUiMode(s.uiMode == 1 ? UiMode::Modern : UiMode::ClassicPds, true);
        setDarkTheme(s.darkTheme, true);
        if (canvas_) {
            canvas_->setShowCursorToolHint(s.showCursorHint);
            canvas_->setLineStyleConfig(s.lineStyle);
            auto vf = canvas_->viewVisibilityFlags();
            vf.showGrid = s.showGrid;
            canvas_->setViewVisibilityFlags(vf);
            if (viewF10Panel_) viewF10Panel_->setVisibilityFlags(vf);
        }
        history_.mutableDocument().unit = s.unit;
        decimalPrecision_ = s.decimalPrecision;
        gridSpacingMm_ = s.gridSpacingMm;
        snapRadiusPx_ = s.snapRadiusPx;
        tools_.defaultSeamMm = s.defaultSeamMm;
        tools_.defaultCornerType = s.defaultCorner;
        tools_.defaultNotchType = s.defaultNotchType;
        tools_.defaultNotchWidthMm = s.defaultNotchWidthMm;
        tools_.defaultNotchDepthMm = s.defaultNotchDepthMm;
        tools_.defaultDartWidthMm = s.defaultDartWidthMm;
        tools_.defaultDartDepthMm = s.defaultDartDepthMm;
        tools_.defaultPleatDepthMm = s.defaultPleatDepthMm;
        exportScale_ = s.exportScale;
        exportPdfTechPackA4_ = s.exportPdfTechPackA4;

        saveNotchDefaults();
        saveLineStyleSettings();
        saveShortcutSettings();

        QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
        settings.setValue(QStringLiteral("Units/Precision"), decimalPrecision_);
        settings.setValue(QStringLiteral("Units/GridSpacingMm"), gridSpacingMm_);
        settings.setValue(QStringLiteral("Units/SnapRadiusPx"), snapRadiusPx_);
        settings.setValue(QStringLiteral("Craft/DefaultSeamMm"), tools_.defaultSeamMm);
        settings.setValue(QStringLiteral("Craft/DefaultDartWidthMm"), tools_.defaultDartWidthMm);
        settings.setValue(QStringLiteral("Craft/DefaultDartDepthMm"), tools_.defaultDartDepthMm);
        settings.setValue(QStringLiteral("Craft/DefaultPleatDepthMm"), tools_.defaultPleatDepthMm);
        settings.setValue(QStringLiteral("Export/Scale"), exportScale_);
        settings.setValue(QStringLiteral("Export/PdfTechPackA4"), exportPdfTechPackA4_);
        settings.sync();
        refreshAllViews(false);
    };
    connect(&dlg, &PreferencesDialog::applied, this, applyState);

    if (dlg.exec() == QDialog::Accepted) {
        applyState(dlg.state());
        statusBar_->setToolHint(QStringLiteral("已保存并应用全部首选项与快捷键配置。"));
    } else {
        if (uiMode_ != beforeMode) setUiMode(beforeMode, false);
        if (darkTheme_ != beforeDark) setDarkTheme(beforeDark, false);
    }
}

void MainWindow::openBatchRunnerDialog() {
    BatchRunnerDialog dlg(history_, darkTheme_, this);
    connect(&dlg, &BatchRunnerDialog::documentModified, this, [this]() {
        autosave_.notifyStep(history_);
        refreshAllViews(true);
    });
    dlg.exec();
}

void MainWindow::loadNotchDefaults() {
    QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
    const int typeVal = settings.value(QStringLiteral("notch/defaultType"),
                                       static_cast<int>(tools_.defaultNotchType)).toInt();
    if (typeVal >= static_cast<int>(pds::geo::NotchType::Slit) &&
        typeVal <= static_cast<int>(pds::geo::NotchType::LNotch)) {
        tools_.defaultNotchType = static_cast<pds::geo::NotchType>(typeVal);
    }
    tools_.defaultNotchWidthMm = std::clamp(
        settings.value(QStringLiteral("notch/defaultWidthMm"), tools_.defaultNotchWidthMm).toDouble(), 0.5, 30.0);
    tools_.defaultNotchDepthMm = std::clamp(
        settings.value(QStringLiteral("notch/defaultDepthMm"), tools_.defaultNotchDepthMm).toDouble(), 0.5, 30.0);
    tools_.defaultNotchInsertPoint = settings.value(QStringLiteral("notch/insertPointFirst"),
                                                    tools_.defaultNotchInsertPoint).toBool();
    tools_.skipNotchDialog = settings.value(QStringLiteral("notch/skipConfirmDialog"),
                                            tools_.skipNotchDialog).toBool();
}

void MainWindow::saveNotchDefaults() {
    QSettings settings(QStringLiteral("PatternStudio"), QStringLiteral("PatternStudio"));
    settings.setValue(QStringLiteral("notch/defaultType"), static_cast<int>(tools_.defaultNotchType));
    settings.setValue(QStringLiteral("notch/defaultWidthMm"), tools_.defaultNotchWidthMm);
    settings.setValue(QStringLiteral("notch/defaultDepthMm"), tools_.defaultNotchDepthMm);
    settings.setValue(QStringLiteral("notch/insertPointFirst"), tools_.defaultNotchInsertPoint);
    settings.setValue(QStringLiteral("notch/skipConfirmDialog"), tools_.skipNotchDialog);
    settings.sync();
}

void MainWindow::openNotchSettingsDialog() {
    NotchSettingsDialog dlg(tools_.defaultNotchType,
                            tools_.defaultNotchWidthMm,
                            tools_.defaultNotchDepthMm,
                            tools_.defaultNotchInsertPoint,
                            !tools_.skipNotchDialog,
                            this);
    if (dlg.exec() == QDialog::Accepted) {
        tools_.defaultNotchType = dlg.notchType();
        tools_.defaultNotchWidthMm = dlg.widthMm();
        tools_.defaultNotchDepthMm = dlg.depthMm();
        tools_.defaultNotchInsertPoint = dlg.insertPointFirst();
        tools_.skipNotchDialog = !dlg.showConfirmDialog();
        saveNotchDefaults();
        refreshAllViews(false);
        statusBar_->setToolHint(QStringLiteral("已更新默认剪口设置（W %1 × D %2 mm）。")
                                    .arg(tools_.defaultNotchWidthMm, 0, 'f', 1)
                                    .arg(tools_.defaultNotchDepthMm, 0, 'f', 1));
    }
}

void MainWindow::loadLineStyleSettings() {
    if (!canvas_) return;
    CadLineStyleConfig cfg = CadLineStyleConfig::autoCadFine();
    cfg.loadFromSettings();
    canvas_->setLineStyleConfig(cfg);
}

void MainWindow::saveLineStyleSettings() {
    if (!canvas_) return;
    canvas_->lineStyleConfig().saveToSettings();
}

void MainWindow::openLineStyleSettingsDialog() {
    if (!canvas_) return;
    LineStyleSettingsDialog dlg(canvas_->lineStyleConfig(), darkTheme_, this);
    if (dlg.exec() == QDialog::Accepted) {
        canvas_->setLineStyleConfig(dlg.config());
        saveLineStyleSettings();
        statusBar_->setToolHint(QStringLiteral("已更新工作区线型与线宽（主线 %1 px · 缝边 %2 px · 虚线密度 %3x）。")
                                    .arg(dlg.config().primaryOutline.widthPx, 0, 'f', 2)
                                    .arg(dlg.config().seamLine.widthPx, 0, 'f', 2)
                                    .arg(dlg.config().dashScale, 0, 'f', 2));
    }
}

void MainWindow::setViewingHiddenSpace(bool hidden) {
    tools_.setViewingHiddenSpace(hidden);
    refreshAllViews(true);
    statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
}

void MainWindow::openSpaceManagerDialog() {
    if (!spaceDlg_) {
        auto* dlg = new SpaceManagerDialog(history_, tools_, this);
        connect(dlg, &SpaceManagerDialog::documentModified, this, [this]() {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        });
        connect(dlg, &SpaceManagerDialog::spaceSwitchRequested, this, [this](bool hidden) {
            setViewingHiddenSpace(hidden);
        });
        connect(dlg, &SpaceManagerDialog::focusPieceRequested, this, [this](pds::geo::EntityId pid) {
            canvas_->focusPiece(pid);
        });
        spaceDlg_ = dlg;
    }
    static_cast<SpaceManagerDialog*>(spaceDlg_)->refreshLists();
    spaceDlg_->show();
    spaceDlg_->raise();
    spaceDlg_->activateWindow();
}

void MainWindow::openFabricColorDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("面料颜色管理"));
    dlg.resize(400, 320);
    auto* vl = new QVBoxLayout(&dlg);
    auto* info = new QLabel(QStringLiteral("未分配面料默认显示为灰白色 (#C8CDD4)；可自定义各面料颜色并随 .pdsx 保存。"), &dlg);
    info->setWordWrap(true);
    info->setStyleSheet("color:#9AA7B8;font-size:11px;");
    vl->addWidget(info);

    std::set<std::string> fabrics;
    for (const auto& pc : history_.document().pieces) {
        fabrics.insert(FabricColorPalette::isUnassigned(pc.fabricType) ? "未分配" : pc.fabricType);
    }
    for (const auto& fab : fabrics) {
        auto* row = new QHBoxLayout();
        const QColor col = FabricColorPalette::resolve(history_.document(), fab);
        auto* swatch = new QLabel(&dlg);
        swatch->setFixedSize(20, 20);
        swatch->setStyleSheet(QString("background:%1;border:1px solid #888;border-radius:4px;").arg(col.name()));
        row->addWidget(swatch);

        auto* lbl = new QLabel(QString::fromStdString(fab), &dlg);
        row->addWidget(lbl, 1);

        auto* editBtn = new QPushButton(QStringLiteral("修改颜色"), &dlg);
        editBtn->setEnabled(!FabricColorPalette::isUnassigned(fab));
        RichTooltipManager::instance().attach(editBtn, "fabric_color_mgr");
        connect(editBtn, &QPushButton::clicked, &dlg, [this, fab, swatch]() {
            const QColor cur = FabricColorPalette::resolve(history_.document(), fab);
            const QColor picked = QColorDialog::getColor(cur, this,
                QStringLiteral("选择面料颜色 — %1").arg(QString::fromStdString(fab)));
            if (picked.isValid()) {
                tools_.setFabricColor(fab, picked.name().toStdString());
                swatch->setStyleSheet(QString("background:%1;border:1px solid #888;border-radius:4px;").arg(picked.name()));
                autosave_.notifyStep(history_);
                refreshAllViews(false);
            }
        });
        row->addWidget(editBtn);

        auto* rstBtn = new QPushButton(QStringLiteral("默认"), &dlg);
        rstBtn->setEnabled(!FabricColorPalette::isUnassigned(fab));
        RichTooltipManager::instance().attach(rstBtn, "fabric_color_mgr");
        connect(rstBtn, &QPushButton::clicked, &dlg, [this, fab, swatch]() {
            tools_.resetFabricColor(fab);
            const QColor def = FabricColorPalette::defaultColor(fab);
            swatch->setStyleSheet(QString("background:%1;border:1px solid #888;border-radius:4px;").arg(def.name()));
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        });
        row->addWidget(rstBtn);
        vl->addLayout(row);
    }
    vl->addStretch(1);
    auto* closeBtn = new QPushButton(QStringLiteral("关闭"), &dlg);
    closeBtn->setProperty("primary", true);
    RichTooltipManager::instance().attach(closeBtn, "fabric_color_mgr");
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    vl->addWidget(closeBtn, 0, Qt::AlignRight);
    dlg.exec();
}

void MainWindow::onNumericSubmit(double v1, double v2) {
    if (tools_.applyNumericInput(v1, v2)) {
        autosave_.notifyStep(history_);
        refreshAllViews(false);
    }
    statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
}

void MainWindow::updateClassicMenuStates() {
    if (!classicMenuBuilder_) return;
    ClassicMenuContextState st;
    st.canUndo = history_.canUndo();
    st.canRedo = history_.canRedo();
    st.hasDocumentPieces = !history_.document().pieces.empty();
    st.hasPieceSelection = !tools_.selection().pieceIds.empty();
    st.hasSegmentSelection = !tools_.selection().segments.empty();
    st.hasPointSelection = !tools_.selection().points.empty();
    st.hasInternalSelection = !tools_.selection().internals.empty();
    st.hasClipboard = hasClipboardPieces_;
    st.walkActive = tools_.isWalkPairActive();
    st.viewingHiddenSpace = tools_.viewingHiddenSpace();
    st.showSeamAllowance = showSeamAllowance_;
    st.showSegmentLengths = showSegmentLengths_;
    st.showOriginalDiff = showOriginalDiff_;
    st.showCursorHint = canvas_ ? canvas_->showCursorToolHint() : true;
    st.darkTheme = darkTheme_;
    st.pieceBarVisible = pieceBar_ && !pieceBar_->isHidden();
    st.toolboxVisible = dockToolbox_ && !dockToolbox_->isHidden();
    st.compareVisible = dockCompare_ && !dockCompare_->isHidden();
    st.pieceTableVisible = dockPieceTable_ && !dockPieceTable_->isHidden();
    st.viewF10Visible = dockViewF10_ && !dockViewF10_->isHidden();
    st.pomVisible = dockPom_ && !dockPom_->isHidden();
    st.constraintsVisible = dockConstraints_ && !dockConstraints_->isHidden();
    st.inspectorVisible = dockClassicInspector_ && !dockClassicInspector_->isHidden();
    classicMenuBuilder_->updateContextStates(st);
    if (classicToolbars_) {
        classicToolbars_->setUndoRedoEnabled(st.canUndo, st.canRedo);
        classicToolbars_->setActionChecked("toggle_seam", st.showSeamAllowance);
        classicToolbars_->setActionChecked("toggle_lengths", st.showSegmentLengths);
        classicToolbars_->setActionChecked("toggle_diff", st.showOriginalDiff);
        classicToolbars_->setActionChecked("panel_piece_bar", st.pieceBarVisible);
        classicToolbars_->setActionChecked("panel_view_f10", st.viewF10Visible);
    }
}

void MainWindow::refreshAllViews(bool fitView) {
    tools_.rebuildSpatialIndex();
    canvas_->invalidateCache();
    if (piecePanel_) piecePanel_->refresh();
    if (pieceBar_) pieceBar_->refresh();
    if (rightPanel_) rightPanel_->refresh();
    if (classicInspectorPanel_) classicInspectorPanel_->refresh();
    if (comparePanel_) comparePanel_->refresh();
    if (pomPanel_) pomPanel_->refresh();
    if (pieceTablePanel_) pieceTablePanel_->refresh();
    if (constraintPanel_) constraintPanel_->refresh();
    if (ribbon_) ribbon_->setUndoRedoEnabled(history_.canUndo(), history_.canRedo());
    statusBar_->setSelectionCount(tools_.selection().totalCount());
    const bool anyCutPrimary = std::any_of(
        history_.document().pieces.begin(), history_.document().pieces.end(),
        [](const pds::geo::Piece& pc) { return pc.visible && pc.isCutLinePrimary; });
    statusBar_->setCutLinePrimaryMode(anyCutPrimary);
    size_t visCount = 0, hidCount = 0;
    for (const auto& pc : history_.document().pieces) {
        if (pc.visible) ++visCount; else ++hidCount;
    }
    statusBar_->setSpaceState(tools_.viewingHiddenSpace(), visCount, hidCount);
    if (spaceDlg_ && spaceDlg_->isVisible()) {
        static_cast<SpaceManagerDialog*>(spaceDlg_)->refreshLists();
    }
    if (walkDlg_ && walkDlg_->isVisible()) walkDlg_->refreshFromTools();
    if (fitView) canvas_->fitAll();
    updateWindowTitle();
    updateClassicMenuStates();
}

void MainWindow::updateWindowTitle() {
    const QString dirty = history_.isDirty() ? QStringLiteral(" *") : QString();
    const QString style = QString::fromStdString(history_.document().styleName);
    const QString file = currentFilePath_.isEmpty() ? QString() : QString(" [%1]").arg(QFileInfo(currentFilePath_).fileName());
    const QString modeTag = (uiMode_ == UiMode::ClassicPds) ? QStringLiteral("经典 PDS") : QStringLiteral("现代 Ribbon");
    const QString fullTitle = QStringLiteral("PatternStudio (%1) — %2%3%4").arg(modeTag, style, file, dirty);
    setWindowTitle(fullTitle);
    if (ribbon_) {
        ribbon_->setDocumentTitle(QStringLiteral("%1%2%3").arg(style, file, dirty));
    }
    if (classicTitleLabel_) {
        classicTitleLabel_->setText(fullTitle);
    }
}

void MainWindow::loadSamplePattern(int index) {
    auto doc = SamplePatterns::loadSample(index);
    pds::geo::syncInitialLibrary(doc);
    history_.reset(doc, "加载内置示例样板");
    tools_.selection().clear();
    currentFilePath_.clear();
    refreshAllViews(true);
    statusBar_->setToolHint(QStringLiteral("已加载示例：%1（按 Home 全图适配，按 \\ 打开首选项，点击顶栏一键热切换双 UI）")
                                .arg(QString::fromStdString(doc.styleName)));
}

void MainWindow::importDxfAsync(const QString& filePath) {
    auto* progress = new QProgressDialog(QStringLiteral("正在后台解析 DXF 图纸..."), QString(), 0, 0, this);
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(120);
    progress->setAttribute(Qt::WA_DeleteOnClose);

    auto* watcher = new QFutureWatcher<pds::io::DxfImportResult>(this);
    connect(watcher, &QFutureWatcher<pds::io::DxfImportResult>::finished, this, [this, watcher, progress, filePath]() {
        progress->close();
        auto res = watcher->result();
        watcher->deleteLater();
        if (!res.ok) {
            QMessageBox::warning(this, QStringLiteral("DXF 导入失败"), QString::fromStdString(res.error));
            return;
        }
        pds::geo::syncInitialLibrary(res.doc);
        history_.reset(res.doc, "导入 DXF 底板");
        tools_.selection().clear();
        currentFilePath_.clear();
        refreshAllViews(true);
        statusBar_->setToolHint(QStringLiteral("成功导入 DXF：%1（%2 片）")
                                    .arg(QFileInfo(filePath).fileName())
                                    .arg(res.doc.pieces.size()));
    });
    watcher->setFuture(QtConcurrent::run([path = filePath.toStdString()]() {
        return DxfImporter::importFile(path);
    }));
}

bool MainWindow::importDxfSync(const QString& filePath, QString* outError) {
    auto res = DxfImporter::importFile(filePath.toStdString());
    if (!res.ok) {
        if (outError) *outError = QString::fromStdString(res.error);
        return false;
    }
    pds::geo::syncInitialLibrary(res.doc);
    history_.reset(res.doc, "导入 DXF 底板");
    tools_.selection().clear();
    currentFilePath_.clear();
    refreshAllViews(true);
    return true;
}

bool MainWindow::saveProject(const QString& filePath) {
    const QString ext = QFileInfo(filePath).suffix().toLower();
    std::string err;
    if (ext == "dxf") {
        if (!DxfExporter::exportDocument(filePath.toStdString(), history_.document(), pds::io::DxfExportFormat::Aama, &err)) {
            QMessageBox::warning(this, QStringLiteral("导出 DXF 失败"), QString::fromStdString(err));
            return false;
        }
        statusBar_->setToolHint(QStringLiteral("已另存为 AAMA DXF：%1").arg(QFileInfo(filePath).fileName()));
        return true;
    }
    if (!pds::history::ProjectSerializer::saveProject(filePath.toStdString(), history_, "", &err)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"), QString::fromStdString(err));
        return false;
    }
    currentFilePath_ = filePath;
    history_.clearDirty();
    autosave_.clearRecovery();
    updateWindowTitle();
    statusBar_->setToolHint(QStringLiteral("已保存：%1").arg(QFileInfo(filePath).fileName()));
    return true;
}

bool MainWindow::openProject(const QString& filePath) {
    const QFileInfo fi(filePath);
    const QString ext = fi.suffix().toLower();
    if (ext == "dxf") {
        QString err;
        if (!importDxfSync(filePath, &err)) {
            QMessageBox::warning(this, QStringLiteral("DXF 打开失败"), err);
            return false;
        }
        statusBar_->setToolHint(QStringLiteral("已打开 DXF：%1（%2 片）")
                                    .arg(fi.fileName())
                                    .arg(history_.document().pieces.size()));
        return true;
    }

    auto res = pds::history::ProjectSerializer::loadProjectAuto(filePath.toStdString(), history_);
    if (res.ok) {
        if (history_.document().libraryPieces.empty()) {
            pds::geo::syncInitialLibrary(history_.mutableDocument());
        }
        currentFilePath_ = filePath;
        tools_.selection().clear();
        refreshAllViews(true);
        statusBar_->setToolHint(QStringLiteral("已打开工程：%1").arg(fi.fileName()));
        return true;
    }

    if (ext == "pds") {
        QFile f(filePath);
        if (f.size() > 0 && f.size() <= 64LL * 1024 * 1024 && f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = f.readAll();
            f.close();
            if (raw.contains("SECTION") && raw.contains("ENTITIES") && raw.contains("EOF")) {
                auto dxfRes = DxfImporter::importString(raw.toStdString(), fi.completeBaseName().toStdString());
                if (dxfRes.ok) {
                    pds::geo::syncInitialLibrary(dxfRes.doc);
                    history_.reset(dxfRes.doc, "打开 .pds 样板");
                    currentFilePath_ = filePath;
                    tools_.selection().clear();
                    refreshAllViews(true);
                    statusBar_->setToolHint(QStringLiteral("已兼容打开 .pds（DXF 几何数据）：%1（%2 片）")
                                                .arg(fi.fileName())
                                                .arg(dxfRes.doc.pieces.size()));
                    return true;
                }
            }
        }
        QMessageBox::warning(
            this,
            QStringLiteral("无法直接解析专有 .pds 文件"),
            QStringLiteral("该文件「%1」可能是 Optitex 原生专有/加密二进制 .pds 格式，目前尚无公开规范可直接解析。\n\n"
                           "推荐互通流程：\n"
                           "1. 在 Optitex 中将样板导出为 AAMA/ASTM DXF（.dxf）；\n"
                           "2. 在 PatternStudio 中直接打开/导入该 .dxf 文件；\n"
                           "3. 编辑完成后可另存为 .pds / .pdsx，或导出 AAMA DXF 回传至 Optitex。")
                .arg(fi.fileName()));
        return false;
    }

    QMessageBox::warning(this, QStringLiteral("打开失败"), QString::fromStdString(res.error));
    return false;
}

void MainWindow::onQuickImportDxf() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("导入 DXF 样板"), QString(), QStringLiteral("DXF 图纸 (*.dxf);;所有文件 (*.*)"));
    if (!path.isEmpty()) importDxfAsync(path);
}

void MainWindow::onQuickOpenProject() {
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("打开 PatternStudio 工程 / 样板"),
        QString(),
        QStringLiteral("样板与工程文件 (*.pds *.pdsx *.dxf);;PDS 样板工程 (*.pds);;PatternStudio 工程 (*.pdsx);;DXF 图纸 (*.dxf);;所有文件 (*.*)"));
    if (!path.isEmpty()) openProject(path);
}

void MainWindow::onQuickSaveProject(bool saveAs) {
    QString path = currentFilePath_;
    if (saveAs || path.isEmpty()) {
        const QString defaultName = !currentFilePath_.isEmpty()
            ? currentFilePath_
            : (QString::fromStdString(history_.document().styleName) + ".pds");
        QString selectedFilter;
        path = QFileDialog::getSaveFileName(
            this,
            saveAs ? QStringLiteral("另存为") : QStringLiteral("保存工程"),
            defaultName,
            QStringLiteral("PDS 样板工程 (*.pds);;PatternStudio 工程 (*.pdsx);;AAMA DXF 互通文件 (*.dxf)"),
            &selectedFilter);
        if (!path.isEmpty() && QFileInfo(path).suffix().isEmpty()) {
            if (selectedFilter.contains("*.pdsx")) path += ".pdsx";
            else if (selectedFilter.contains("*.dxf")) path += ".dxf";
            else path += ".pds";
        }
    }
    if (!path.isEmpty()) saveProject(path);
}

void MainWindow::onExportDxf() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出 DXF"),
                                                      QString::fromStdString(history_.document().styleName) + ".dxf",
                                                      QStringLiteral("DXF 文件 (*.dxf)"));
    if (path.isEmpty()) return;
    std::string err;
    if (!DxfExporter::exportDocument(path.toStdString(), history_.document(), pds::io::DxfExportFormat::Aama, &err)) {
        QMessageBox::warning(this, QStringLiteral("导出 DXF 失败"), QString::fromStdString(err));
    } else {
        statusBar_->setToolHint(QStringLiteral("已导出 DXF：%1").arg(QFileInfo(path).fileName()));
    }
}

void MainWindow::onExportPlt() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出 HPGL PLT"),
                                                      QString::fromStdString(history_.document().styleName) + ".plt",
                                                      QStringLiteral("PLT 绘图仪文件 (*.plt)"));
    if (path.isEmpty()) return;
    std::string err;
    if (!PltExporter::exportDocument(path.toStdString(), history_.document(), {}, &err)) {
        QMessageBox::warning(this, QStringLiteral("导出 PLT 失败"), QString::fromStdString(err));
    } else {
        statusBar_->setToolHint(QStringLiteral("已导出 PLT：%1").arg(QFileInfo(path).fileName()));
    }
}

void MainWindow::onExportSvg() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出纯矢量 SVG"),
                                                      QString::fromStdString(history_.document().styleName) + ".svg",
                                                      QStringLiteral("矢量图 (*.svg)"));
    if (path.isEmpty()) return;
    pds::io::SvgExportOptions opts;
    opts.scale = exportScale_;
    std::string err;
    if (!SvgExporter::exportDocument(path.toStdString(), history_.document(), opts, &err)) {
        QMessageBox::warning(this, QStringLiteral("导出 SVG 失败"), QString::fromStdString(err));
    } else {
        statusBar_->setToolHint(QStringLiteral("已导出纯矢量 SVG：%1").arg(QFileInfo(path).fileName()));
    }
}

void MainWindow::onExportPdf(bool techPack) {
    const QString suffix = techPack ? QStringLiteral("_工艺单.pdf") : QStringLiteral("_1to1.pdf");
    const QString title = techPack ? QStringLiteral("导出 A4 工艺单 PDF 报告") : QStringLiteral("导出 1:1 矢量 PDF 纸样");
    const QString path = QFileDialog::getSaveFileName(this, title,
                                                      QString::fromStdString(history_.document().styleName) + suffix,
                                                      QStringLiteral("PDF 文件 (*.pdf)"));
    if (path.isEmpty()) return;
    std::string err;
    bool ok = false;
    if (techPack) {
        pds::io::PdfTechPackOptions opts;
        ok = PdfExporter::exportTechPackPdf(path.toStdString(), history_.document(), opts, &err);
    } else {
        pds::io::PdfPatternOptions opts;
        opts.trueScale1To1 = true;
        ok = PdfExporter::exportPatternPdf(path.toStdString(), history_.document(), opts, &err);
    }
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("导出 PDF 失败"), QString::fromStdString(err));
    } else {
        statusBar_->setToolHint(QStringLiteral("已导出矢量 PDF：%1").arg(QFileInfo(path).fileName()));
    }
}

void MainWindow::onExportCsv() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出 BOM / POM 工艺单 CSV"),
                                                      QString::fromStdString(history_.document().styleName) + "_工艺单.csv",
                                                      QStringLiteral("CSV 表格 (*.csv)"));
    if (path.isEmpty()) return;
    std::string err;
    if (!CsvReportExporter::exportFullTechPackCsv(path.toStdString(), history_.document(), &err)) {
        QMessageBox::warning(this, QStringLiteral("导出 CSV 失败"), QString::fromStdString(err));
    } else {
        statusBar_->setToolHint(QStringLiteral("已导出 UTF-8 BOM 工艺单 CSV：%1").arg(QFileInfo(path).fileName()));
    }
}

void MainWindow::openNestingDialog() {
    NestingDialog dlg(history_.document(), this);
    dlg.exec();
}

void MainWindow::openWalkOptionsDialog() {
    if (!walkDlg_) {
        walkDlg_ = new WalkOptionsDialog(tools_, this);
        connect(walkDlg_, &WalkOptionsDialog::walkChanged, this, [this]() {
            canvas_->update();
            statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
        });
        connect(walkDlg_, &WalkOptionsDialog::documentModified, this, [this]() {
            autosave_.notifyStep(history_);
            refreshAllViews(false);
        });
    }
    walkDlg_->refreshFromTools();
    walkDlg_->show();
    walkDlg_->raise();
}

void MainWindow::openNoviceGuide(int chapter) {
    NoviceGuideDialog dlg(this);
    dlg.openSection(chapter);
    connect(&dlg, &NoviceGuideDialog::tryToolRequested, this, [this](const QString& key) {
        if (const auto* td = pds::tools::findToolByKey(key.toStdString())) {
            handleToolSelected(td->id);
        }
    });
    connect(&dlg, &NoviceGuideDialog::loadSampleRequested, this, [this](int idx) {
        loadSamplePattern(idx);
    });
    dlg.exec();
}

void MainWindow::openOnboardingTour() {
    OnboardingTourDialog dlg(this);
    connect(&dlg, &OnboardingTourDialog::loadSampleRequested, this, [this](int idx) { loadSamplePattern(idx); });
    connect(&dlg, &OnboardingTourDialog::openNestingRequested, this, [this]() { openNestingDialog(); });
    connect(&dlg, &OnboardingTourDialog::openGuideRequested, this, [this]() { openNoviceGuide(0); });
    dlg.exec();
}

void MainWindow::checkCrashRecovery() {
    if (!autosave_.hasRecoveryFile()) return;
    auto btn = QMessageBox::question(this, QStringLiteral("发现未保存的自动恢复文件"),
                                     QStringLiteral("检测到上次意外关闭时的自动备份，是否恢复？"));
    if (btn == QMessageBox::Yes) {
        auto res = autosave_.recover(history_);
        if (res.ok) refreshAllViews(true);
    } else {
        autosave_.clearRecovery();
    }
}

void MainWindow::keyPressEvent(QKeyEvent* event) {
    const int k = event->key();
    QString keyText;
    if (event->modifiers() & Qt::ControlModifier) keyText += "Ctrl+";
    if (event->modifiers() & Qt::AltModifier) keyText += "Alt+";
    if (event->modifiers() & Qt::ShiftModifier) keyText += "Shift+";
    if (k == Qt::Key_Backspace) keyText += "Backspace";
    else if (k == Qt::Key_Delete) keyText += "Del";
    else if (k == Qt::Key_Slash) keyText += "/";
    else if (k == Qt::Key_Backslash) keyText += "\\";
    else if (k == Qt::Key_BracketLeft) keyText += "[";
    else if (k == Qt::Key_BracketRight) keyText += "]";
    else if (k == Qt::Key_Minus || k == Qt::Key_Underscore) keyText += "-";
    else if (k == Qt::Key_Equal || k == Qt::Key_Plus) keyText += "=";
    else if (k >= Qt::Key_F1 && k <= Qt::Key_F12) keyText += QString("F%1").arg(k - Qt::Key_F1 + 1);
    else if (k >= Qt::Key_A && k <= Qt::Key_Z) keyText += QChar(k);
    else if (k >= Qt::Key_0 && k <= Qt::Key_9) keyText += QChar(k);

    if (!keyText.isEmpty()) {
        const std::string resolved = tools_.shortcuts().resolveActionForKey(keyText.toStdString());
        if (!resolved.empty() && dispatchShortcutAction(resolved)) {
            event->accept();
            return;
        }
        if (tools_.handleKeyPress(keyText.toStdString())) {
            const ToolId active = tools_.activeTool();
            if (ribbon_) ribbon_->setActiveTool(active);
            if (catiaBars_) catiaBars_->setActiveTool(active);
            if (classicToolbars_) classicToolbars_->setActiveTool(active);
            if (classicToolbox_) classicToolbox_->setActiveTool(active);
            if (leftToolbox_) leftToolbox_->setActiveTool(active);
            statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
            refreshAllViews(false);
            event->accept();
            return;
        }
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (classicToolbars_) classicToolbars_->saveLayout();
    if (catiaBars_) catiaBars_->saveLayout();
    if (history_.isDirty()) {
        autosave_.saveSnapshot(history_);
    }
    QMainWindow::closeEvent(event);
}

bool MainWindow::saveClassicUiScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    setUiMode(UiMode::ClassicPds, false);
    if (pieceBar_) {
        classicPieceBarVisible_ = true;
        pieceBar_->show();
    }
    if (dockToolbox_) dockToolbox_->show();
    show();
    resize(1440, 900);
    refreshAllViews(true);
    QApplication::processEvents();
    canvas_->fitAll();
    QApplication::processEvents();
    QPixmap pm = grab();
    return pm.save(pngPath, "PNG");
}

bool MainWindow::saveModernUiScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    setUiMode(UiMode::Modern, false);
    setRightDrawerExpanded(false, -1, false);
    if (piecePanel_) piecePanel_->setCollapsed(false, false);
    show();
    resize(1440, 900);
    refreshAllViews(true);
    QApplication::processEvents();
    canvas_->fitAll();
    QApplication::processEvents();
    QPixmap pm = grab();
    return pm.save(pngPath, "PNG");
}

bool MainWindow::savePreferencesScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    PreferencesState st;
    st.uiMode = static_cast<int>(uiMode_);
    st.darkTheme = darkTheme_;
    if (canvas_) st.lineStyle = canvas_->lineStyleConfig();
    PreferencesDialog dlg(st, tools_.shortcuts(), 0, this);
    dlg.show();
    QApplication::processEvents();
    QPixmap pm = dlg.grab();
    dlg.close();
    return pm.save(pngPath, "PNG");
}

bool MainWindow::saveWindowScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    show();
    resize(1440, 900);
    canvas_->fitAll();
    QApplication::processEvents();
    QPixmap pm = grab();
    return pm.save(pngPath, "PNG");
}

bool MainWindow::saveNestingScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    NestingDialog dlg(history_.document(), this);
    dlg.runNestingSyncForTest();
    dlg.show();
    QApplication::processEvents();
    QPixmap pm = dlg.grab();
    dlg.close();
    return pm.save(pngPath, "PNG");
}

bool MainWindow::saveF5Screenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    setUiMode(UiMode::Modern, false);
    show();
    resize(1380, 860);
    ribbon_->setTabIndex(2);
    tools_.toggleSewCutModeOnSelection();
    statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    refreshAllViews(true);
    QApplication::processEvents();
    QPixmap pm = grab();
    return pm.save(pngPath, "PNG");
}

bool MainWindow::saveWalkScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    setUiMode(UiMode::Modern, false);
    show();
    resize(1380, 860);
    ribbon_->setTabIndex(5);
    handleToolSelected(ToolId::WalkPiece);
    canvas_->fitAll();
    QApplication::processEvents();

    const auto& pieces = history_.document().pieces;
    if (pieces.size() >= 2) {
        const auto bbW = pds::geo::pieceWorldBBox(pieces[0]);
        const auto bbS = pds::geo::pieceWorldBBox(pieces[1]);
        tools_.onMousePress({bbW.maxX - 10.0, bbW.minY + bbW.height() * 0.72}, 45.0, false, false);
        tools_.onMousePress({bbS.minX + 10.0, bbS.minY + bbS.height() * 0.72}, 45.0, false, false);
        tools_.onMousePress({bbS.minX + 10.0, bbS.minY + bbS.height() * 0.48}, 45.0, false, false);
    }
    statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
    canvas_->update();
    QApplication::processEvents();
    QPixmap pm = grab();
    return pm.save(pngPath, "PNG");
}

bool MainWindow::saveCtrlWScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    setUiMode(UiMode::Modern, false);
    show();
    resize(1440, 900);
    ribbon_->setTabIndex(5);
    handleToolSelected(ToolId::WalkPiece);
    canvas_->fitAll();
    QApplication::processEvents();

    const auto& pieces = history_.document().pieces;
    if (pieces.size() >= 2) {
        const auto bbW = pds::geo::pieceWorldBBox(pieces[0]);
        const auto bbS = pds::geo::pieceWorldBBox(pieces[1]);
        tools_.onMousePress({bbW.maxX - 10.0, bbW.minY + bbW.height() * 0.72}, 45.0, false, false);
        tools_.onMousePress({bbS.minX + 10.0, bbS.minY + bbS.height() * 0.72}, 45.0, false, false);
        tools_.onMousePress({bbS.minX + 10.0, bbS.minY + bbS.height() * 0.48}, 45.0, false, false);
    }

    openWalkOptionsDialog();
    walkDlg_->triggerDualNotch();
    walkDlg_->adjustSize();
    const QPoint topRight = mapToGlobal(QPoint(width() - walkDlg_->width() - 28, 175));
    walkDlg_->move(topRight);
    walkDlg_->show();
    refreshAllViews(false);
    QApplication::processEvents();

    QPixmap base = grab();
    QPixmap dlgPm = walkDlg_->grab();
    const double dpr = base.devicePixelRatio();
    QPainter p(&base);
    const QPoint relPos = mapFromGlobal(walkDlg_->pos());
    p.fillRect(QRectF(relPos.x() + 4, relPos.y() + 6,
                      dlgPm.width() / dpr, dlgPm.height() / dpr),
               QColor(0, 0, 0, 38));
    p.drawPixmap(QRectF(relPos.x(), relPos.y(),
                        dlgPm.width() / dpr, dlgPm.height() / dpr),
                 dlgPm, dlgPm.rect());
    p.end();
    return base.save(pngPath, "PNG");
}

void MainWindow::selectLeftDockTab(int idx) {
    if (idx == 0 && piecePanel_) {
        piecePanel_->setCollapsed(false, false);
    } else if (idx == 1) {
        toolboxAccordion();
    }
}

void MainWindow::expandToolboxCategories(const QList<int>& indices) {
    if (auto* acc = toolboxAccordion()) {
        acc->setCategoriesExpanded(indices);
    }
}

bool MainWindow::saveToolboxScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    show();
    resize(1380, 860);
    auto* acc = toolboxAccordion();
    expandToolboxCategories({5, 7});
    refreshAllViews(true);
    const QPoint gp = canvas_->mapToGlobal(QPoint(12, 10));
    acc->move(gp);
    acc->resize(258, std::min(640, canvas_->height() - 40));
    acc->show();
    QApplication::processEvents();
    QPixmap base = grab();
    QPixmap tbPm = acc->grab();
    const double dpr = base.devicePixelRatio();
    QPainter p(&base);
    const QPoint rel = mapFromGlobal(gp);
    p.drawPixmap(QRectF(rel.x(), rel.y(), tbPm.width() / dpr, tbPm.height() / dpr), tbPm, tbPm.rect());
    p.end();
    acc->hide();
    return base.save(pngPath, "PNG");
}

bool MainWindow::saveBizDiffScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    setUiMode(UiMode::Modern, false);
    show();
    resize(1380, 860);
    const auto& doc0 = history_.document();
    if (!doc0.pieces.empty()) {
        const auto pid0 = doc0.pieces[0].id;
        history_.executeMutation("move_point", "前片胸围/侧缝 +15mm", {pid0},
            [pid0](pds::geo::PatternDocument& d) {
                auto* pc = d.findPiece(pid0);
                if (!pc) return false;
                for (auto& pt : pc->boundary) {
                    if (pt.pos.x > 150.0) pt.pos.x += 15.0;
                }
                pds::geo::rebuildSeamOutline(*pc);
                return true;
            });
        tools_.selection().clear();
        tools_.selection().segments.insert({pid0, 2});
        tools_.createDartOnSelection(18.0, 75.0);
        if (doc0.pieces.size() >= 2) {
            const auto pid1 = doc0.pieces[1].id;
            tools_.selection().clear();
            tools_.selection().segments.insert({pid1, 0});
            tools_.createPleatOnSelection(22.0, true);
        }
        tools_.selection().clear();
        tools_.selection().pieceIds.insert(pid0);
        tools_.copySelectedPieces();
        tools_.pastePieces();
        if (doc0.pieces.size() >= 6) {
            tools_.selection().clear();
            tools_.selection().pieceIds.insert(doc0.pieces[5].id);
            tools_.rotateSelectedPieces(8.0);
        }
        tools_.selection().clear();
        tools_.selection().pieceIds.insert(pid0);
        tools_.toggleSewCutModeOnSelection();
        tools_.selection().clear();
    }

    showOriginalDiff_ = true;
    canvas_->setShowOriginalDiff(true);
    ribbon_->setToggleState("toggle_diff", true);
    rightPanel_->setOriginalDiffChecked(true);
    setRightDrawerExpanded(true, 1, false);
    refreshAllViews(true);
    statusBar_->setToolHint(QStringLiteral("实战调版完成：含胸围+15mm/省道/工字褶/复制粘贴/旋转/F5内缝，橙色虚线为原版对比"));
    QApplication::processEvents();
    QPixmap pm = grab();
    return pm.save(pngPath, "PNG");
}

bool MainWindow::saveCatiaAutoCadScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    setUiMode(UiMode::Modern, false);
    show();
    resize(1440, 900);
    setDarkTheme(true, false);
    setRightDrawerExpanded(false, -1, false);
    if (piecePanel_) piecePanel_->setCollapsed(false, false);

    for (auto& pc : history_.mutableDocument().pieces) {
        if (pc.name.find("胸袋") != std::string::npos) {
            pc.fabricType = "未分配";
        }
    }
    tools_.setFabricColor("里布", "#22C55E");
    handleToolSelected(ToolId::MovePoint);
    ribbon_->setTabIndex(7);
    refreshAllViews(true);
    QApplication::processEvents();

    if (!history_.document().pieces.empty()) {
        const auto bb = pds::geo::pieceWorldBBox(history_.document().pieces[0]);
        const QPointF sp = canvas_->worldToScreen(pds::geo::Vec2{bb.center().x, bb.center().y + 80.0});
        canvas_->setSyntheticCursorPos(sp);
    }
    QApplication::processEvents();

    QToolButton* tipTarget = ribbon_->actionButton("toggle_internal_seam_f5");
    std::string tipHelpId = "toggle_internal_seam_f5";
    if (!tipTarget) {
        tipTarget = ribbon_->actionButton("cursor_hint_toggle");
        tipHelpId = "cursor_hint_toggle";
    }
    if (tipTarget) {
        RichTooltipManager::instance().showTooltipFor(tipTarget, tipHelpId);
        QElapsedTimer wt;
        wt.start();
        while (wt.elapsed() < 260) {
            QApplication::processEvents();
        }
    }

    QPixmap base = grab();
    if (QWidget* pop = RichTooltipManager::instance().popupWidget(); pop && pop->isVisible()) {
        QPixmap popPm = pop->grab();
        const double dpr = base.devicePixelRatio();
        const QPoint rel = mapFromGlobal(pop->pos());
        QPainter p(&base);
        p.drawPixmap(QRectF(rel.x(), rel.y(), popPm.width() / dpr, popPm.height() / dpr),
                     popPm, popPm.rect());
        p.end();
    }
    RichTooltipManager::instance().hideTooltip();
    return base.save(pngPath, "PNG");
}

bool MainWindow::saveDrawerMenuScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    setUiMode(UiMode::Modern, false);
    show();
    resize(1440, 900);
    setDarkTheme(true, false);
    ribbon_->setTabIndex(7);
    setRightDrawerExpanded(true, 1, false);
    refreshAllViews(true);
    QApplication::processEvents();

    QMenu* menu = ribbon_->catiaToolbarsMenu();
    if (menu) {
        const QPoint globalPos = mapToGlobal(QPoint(560, 118));
        menu->popup(globalPos);
        QElapsedTimer wt;
        wt.start();
        while (wt.elapsed() < 220) {
            QApplication::processEvents();
        }
    }

    QPixmap base = grab();
    if (menu && menu->isVisible()) {
        QPixmap menuPm = menu->grab();
        const double dpr = base.devicePixelRatio();
        const QPoint rel = mapFromGlobal(menu->pos());
        QPainter p(&base);
        p.drawPixmap(QRectF(rel.x(), rel.y(), menuPm.width() / dpr, menuPm.height() / dpr),
                     menuPm, menuPm.rect());
        p.end();
        menu->close();
    }
    return base.save(pngPath, "PNG");
}

bool MainWindow::saveInternalF5Screenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    show();
    resize(1200, 760);
    setDarkTheme(true, false);
    const bool prevTreeVis = piecePanel_ ? piecePanel_->isVisible() : false;
    if (piecePanel_) piecePanel_->hide();

    pds::geo::EntityId pid = pds::geo::kInvalidId;
    pds::geo::EntityId iid = pds::geo::kInvalidId;
    pds::geo::BBox zoomBox;
    for (const auto& pc : history_.document().pieces) {
        for (const auto& in : pc.internals) {
            if (in.closed && in.seamVisible) {
                pid = pc.id;
                iid = in.id;
                for (const auto& cp : in.points) zoomBox.expand(pc.transform.apply(cp.pos));
                break;
            }
        }
        if (iid != pds::geo::kInvalidId) break;
    }
    if (!zoomBox.valid()) {
        zoomBox.expand(pds::geo::Vec2{0, 0});
        zoomBox.expand(pds::geo::Vec2{200, 200});
    }
    zoomBox = zoomBox.inflated(22.0);

    tools_.selection().clear();
    if (pid != pds::geo::kInvalidId && iid != pds::geo::kInvalidId) {
        tools_.selection().internals.insert({pid, iid});
    }
    refreshAllViews(false);
    canvas_->zoomToWorldRect(zoomBox, 26.0);
    QApplication::processEvents();
    QPixmap leftPm = canvas_->grab();

    if (pid != pds::geo::kInvalidId && iid != pds::geo::kInvalidId) {
        tools_.toggleInternalSeamModeOnSelection();
    }
    refreshAllViews(false);
    canvas_->zoomToWorldRect(zoomBox, 26.0);
    QApplication::processEvents();
    QPixmap rightPm = canvas_->grab();
    if (piecePanel_) piecePanel_->setVisible(prevTreeVis);

    leftPm.setDevicePixelRatio(1.0);
    rightPm.setDevicePixelRatio(1.0);
    const int pad = 16, hdrH = 54;
    const int pw = leftPm.width(), ph = leftPm.height();
    QImage out(pw * 2 + pad * 3, ph + hdrH + pad * 2, QImage::Format_ARGB32);
    out.fill(QColor("#1B2028"));
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    QFont hf = font();
    hf.setBold(true); hf.setPointSize(16); p.setFont(hf);

    p.fillRect(pad, pad, pw, hdrH - 8, QColor("#242931"));
    p.setPen(QColor("#FF7849"));
    p.drawText(QRect(pad, pad, pw, hdrH - 8), Qt::AlignCenter,
               QStringLiteral("内部闭合图形 · 净样实线 + 外缝份橙红长虚线 {7,5}"));
    p.drawPixmap(QRect(pad, hdrH + pad, pw, ph), leftPm);

    const int rx = pad * 2 + pw;
    p.fillRect(rx, pad, pw, hdrH - 8, QColor("#242931"));
    p.setPen(QColor("#58A6FF"));
    p.drawText(QRect(rx, pad, pw, hdrH - 8), Qt::AlignCenter,
               QStringLiteral("F5 内部毛样实线 + 内缝份鲜蓝长虚线 {7,5}"));
    p.drawPixmap(QRect(rx, hdrH + pad, pw, ph), rightPm);

    p.setPen(QPen(QColor("#3D4552"), 1.5));
    p.drawRect(pad, hdrH + pad, pw, ph);
    p.drawRect(rx, hdrH + pad, pw, ph);
    p.end();
    return out.save(pngPath, "PNG");
}

bool MainWindow::saveZoomSeamScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    show();
    resize(1200, 760);

    pds::geo::BBox zoomBox;
    const auto& pieces = history_.document().pieces;
    if (!pieces.empty()) {
        auto bb0 = pds::geo::pieceWorldBBox(pieces[0]);
        zoomBox.expand(pds::geo::Vec2{bb0.minX - 18.0, bb0.minY + bb0.height() * 0.56});
        zoomBox.expand(pds::geo::Vec2{bb0.maxX + 42.0, bb0.maxY + 26.0});
    } else {
        zoomBox.expand(pds::geo::Vec2{0, 0});
        zoomBox.expand(pds::geo::Vec2{300, 300});
    }
    if (pieces.size() >= 6) {
        auto bbC = pds::geo::pieceWorldBBox(pieces[5]);
        zoomBox.expand(bbC.inflated(18.0));
    }

    if (!pieces.empty() && pieces[0].isCutLinePrimary) {
        tools_.toggleSewCutModeOnSelection();
    }
    refreshAllViews(false);
    canvas_->zoomToWorldRect(zoomBox, 26.0);
    QApplication::processEvents();
    const QPixmap leftPm = canvas_->grab();

    tools_.toggleSewCutModeOnSelection();
    refreshAllViews(false);
    canvas_->zoomToWorldRect(zoomBox, 26.0);
    QApplication::processEvents();
    const QPixmap rightPm = canvas_->grab();

    const int pad = 16;
    const int hdrH = 54;
    QPixmap leftNorm = leftPm;
    QPixmap rightNorm = rightPm;
    leftNorm.setDevicePixelRatio(1.0);
    rightNorm.setDevicePixelRatio(1.0);
    const int pw = leftNorm.width();
    const int ph = leftNorm.height();
    QImage out(pw * 2 + pad * 3, ph + hdrH + pad * 2, QImage::Format_ARGB32);
    out.fill(QColor("#F3F2F1"));
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);

    QFont hf = font();
    hf.setBold(true);
    hf.setPointSize(16);
    p.setFont(hf);

    p.fillRect(pad, pad, pw, hdrH - 8, QColor("#EBF3FC"));
    p.setPen(QColor("#0F4C81"));
    p.drawText(QRect(pad, pad, pw, hdrH - 8), Qt::AlignCenter,
               QStringLiteral("净样主线 (藏青实线) + 外缝份 (朱红长虚线 {7,5})"));
    p.drawPixmap(QRect(pad, hdrH + pad, pw, ph), leftNorm);

    const int rx = pad * 2 + pw;
    p.fillRect(rx, pad, pw, hdrH - 8, QColor("#E5F0FA"));
    p.setPen(QColor("#1B1A19"));
    p.drawText(QRect(rx, pad, pw, hdrH - 8), Qt::AlignCenter,
               QStringLiteral("F5 毛样主线 (炭黑实线) + 内缝份 (鲜蓝长虚线 {7,5})"));
    p.drawPixmap(QRect(rx, hdrH + pad, pw, ph), rightNorm);

    p.setPen(QPen(QColor("#C8C6C4"), 1.5));
    p.drawRect(pad, hdrH + pad, pw, ph);
    p.drawRect(rx, hdrH + pad, pw, ph);
    p.end();

    return out.save(pngPath, "PNG");
}

} // namespace pds::ui
