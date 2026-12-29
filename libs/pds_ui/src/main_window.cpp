#include "pds_ui/main_window.hpp"
#include "pds_ui/cad_canvas_widget.hpp"
#include "pds_ui/catia_toolbars.hpp"
#include "pds_ui/fluent_ribbon.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/left_toolbox.hpp"
#include "pds_ui/macos_liquid_glass.hpp"
#include "pds_ui/move_point_dialog.hpp"
#include "pds_ui/nesting_dialog.hpp"
#include "pds_ui/notch_dialog.hpp"
#include "pds_ui/line_style_dialog.hpp"
#include "pds_ui/panels.hpp"
#include "pds_ui/ui_animations.hpp"
#include "pds_ui/walk_options_dialog.hpp"

#include "pds_geo/geo_seam.hpp"
#include "pds_guide/novice_guide_dialog.hpp"
#include "pds_guide/rich_tooltip.hpp"
#include "pds_history/project_serializer.hpp"
#include "pds_io/dxf_exporter.hpp"
#include "pds_io/dxf_importer.hpp"
#include "pds_io/plt_exporter.hpp"
#include "pds_io/sample_patterns.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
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
using pds::io::DxfExporter;
using pds::io::DxfImporter;
using pds::io::PltExporter;
using pds::io::SamplePatterns;
using pds::tools::ToolId;

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent),
      autosave_(),
      tools_(history_) {
#ifdef Q_OS_MACOS
    // Keep native macOS traffic lights, rounded window corners, and opaque dark/light backing
    setWindowFlags(Qt::Window | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
#else
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint);
#endif
    setWindowIcon(FluentTheme::makeSvgIcon("brand", "#3AA0FF", 24));
    resize(1440, 900);
    setMinimumSize(1120, 680);

    FluentTheme::applyToApplication(qApp, true); // AutoCAD eye-care dark default!
    darkTheme_ = true;
    UiAnimationManager::instance().installOnApp(qApp);
    RichTooltipManager::instance().setDarkTheme(true);
    RichTooltipManager::instance().installOnApp(qApp);
    connect(&RichTooltipManager::instance(), &RichTooltipManager::guideRequested,
            this, [this](const QString&) { openNoviceGuide(0); });

    buildLayout();
    loadNotchDefaults();
    loadLineStyleSettings();
    connectSignals();

    // Start with empty clean doc ready for user or CLI flags
    pds::geo::PatternDocument emptyDoc;
    emptyDoc.styleName = "未命名款式";
    history_.reset(emptyDoc, "新建空白画布");
    tools_.rebuildSpatialIndex();
    refreshAllViews(true);
    updateWindowTitle();
}

MainWindow::~MainWindow() = default;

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
    if (piecePanel_) piecePanel_->adjustOverlayGeometry();
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event && event->type() == QEvent::WindowStateChange) {
        if (ribbon_) ribbon_->setMaximizedState(isMaximized());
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
            if (ribbon_ && ribbon_->isHeaderDraggableAt(QCursor::pos())) {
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
    if (watched == ribbon_ && event && ribbon_) {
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
    // ONE Single Unified Title Bar + QAT + Inline 9-Tab Bar + Collapsible Ribbon Strip
    ribbon_ = new FluentRibbon(this);
#ifndef Q_OS_WIN
    ribbon_->installEventFilter(this);
#endif
    setMenuWidget(ribbon_);

    // 12 Independent CATIA-style movable/floatable/dockable perimeter QToolBars
    catiaBars_ = new CatiaToolbarManager(this);
    if (ribbon_->catiaToolbarsMenu()) {
        catiaBars_->populateVisibilityMenu(ribbon_->catiaToolbarsMenu());
    }

    auto* central = new QWidget(this);
    auto* root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    canvas_ = new CadCanvasWidget(history_, tools_, central);
    canvas_->setDarkCanvas(true);
    root->addWidget(canvas_, 1);

    // CATIA-style Transparent Floating Specification Tree directly overlaid on canvas_ (ZERO opaque left dock!)
    piecePanel_ = new PieceListPanel(history_, tools_, canvas_);
    piecePanel_->move(12, 24);
    piecePanel_->show();

    // Slim Right Drawer Rail (28px): 属性 / 历史 toggle buttons
    rightDrawerRail_ = new QWidget(central);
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

    // Right Inspector & History Panel — COLLAPSED by default (animated drawer 0 <-> 292px)
    rightPanel_ = new InspectorHistoryPanel(history_, tools_, central);
    rightPanel_->setMinimumWidth(0);
    rightPanel_->setMaximumWidth(0);
    rightPanel_->hide();
    rightDrawerExpanded_ = false;
    rightDrawerTab_ = 0;
    root->addWidget(rightPanel_);

    setCentralWidget(central);

    // Full-width bottom FilterStatusBar (13 filter flags + 8 granular presets + SEW/在裁剪线 badge!)
    statusBar_ = new FilterStatusBar(tools_, this);
    auto* sb = statusBar();
    sb->setSizeGripEnabled(false);
    sb->setContentsMargins(0, 0, 0, 0);
    sb->addWidget(statusBar_, 1);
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
        connect(toolboxAccordion_, &ToolboxAccordionWidget::toolSelected, self, [self](ToolId id) {
            self->tools_.setActiveTool(id);
            self->ribbon_->setActiveTool(id);
            if (self->catiaBars_) self->catiaBars_->setActiveTool(id);
            if (self->leftToolbox_) self->leftToolbox_->setActiveTool(id);
            if (const auto* desc = pds::tools::findToolDescriptor(id)) {
                self->statusBar_->setToolHint(QString::fromUtf8(desc->hintZh));
            }
            self->canvas_->update();
        });
        connect(toolboxAccordion_, &ToolboxAccordionWidget::actionTriggered, self, [self](const QString& act) {
            self->onActionTriggered(act);
        });
    }
    return toolboxAccordion_;
}

void MainWindow::connectSignals() {
    auto handleToolSelected = [this](ToolId id) {
        tools_.setActiveTool(id);
        ribbon_->setActiveTool(id);
        if (catiaBars_) catiaBars_->setActiveTool(id);
        if (leftToolbox_) leftToolbox_->setActiveTool(id);
        if (toolboxAccordion_) toolboxAccordion_->setActiveTool(id);
        const auto* desc = pds::tools::findToolDescriptor(id);
        if (desc) {
            statusBar_->setToolHint(QString::fromUtf8(desc->hintZh));
        }
        if (id == ToolId::DeleteEntity) {
            if (tools_.deleteSelection(false)) {
                autosave_.notifyStep(history_);
                refreshAllViews(false);
            }
            // STAY in DeleteEntity click mode until user presses Esc or Z!
        } else if (id == ToolId::RemoveSeam) {
            if (tools_.removeSelectedSeam()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::SwapSewCut) {
            if (tools_.swapSewCutOnSelection()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::CutByInternal) {
            if (tools_.cutSelectedPieceByInternal()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::JoinPieces) {
            if (tools_.joinSelectedSegments()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::HalfUnfold) {
            if (tools_.unfoldSelectedHalfPiece()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::BuildPiece) {
            if (tools_.buildPieceFromSelectedInternal()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::CloseDart) {
            if (tools_.closeSelectedDart()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::CreatePleat) {
            if (tools_.createPleatOnSelection()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::PleatLine) {
            if (tools_.addPleatLineOnSelection()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::HalfClose) {
            if (tools_.closeSelectedHalfPiece()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::ConvertInternalToSeam) {
            if (tools_.convertSelectedInternalToSeam()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::MirrorInternals) {
            if (tools_.mirrorSelectedInternals()) { autosave_.notifyStep(history_); refreshAllViews(false); }
        } else if (id == ToolId::SeamAllowance) {
            canvas_->setNumericBarHint(QStringLiteral("缝份:"), QString(), tools_.defaultSeamMm);
        } else if (id == ToolId::RoundCorner) {
            canvas_->setNumericBarHint(QStringLiteral("圆角:"), QString(), tools_.defaultFilletRadiusMm);
        } else if (id == ToolId::ParallelInternal) {
            canvas_->setNumericBarHint(QStringLiteral("偏移:"), QString(), tools_.defaultParallelOffsetMm);
        } else if (id == ToolId::DartTool) {
            canvas_->setNumericBarHint(QStringLiteral("省宽:"), QStringLiteral("省深:"), tools_.defaultDartWidthMm, tools_.defaultDartDepthMm);
        } else {
            canvas_->setNumericBarHint(QStringLiteral("ΔX:"), QStringLiteral("ΔY:"), 0.0, 0.0);
        }
        canvas_->update();
    };
    connect(ribbon_, &FluentRibbon::toolSelected, this, handleToolSelected);
    connect(ribbon_, &FluentRibbon::actionTriggered, this, &MainWindow::onActionTriggered);
    connect(ribbon_, &FluentRibbon::windowMinimizeRequested, this, &QWidget::showMinimized);
    connect(ribbon_, &FluentRibbon::windowMaximizeToggleRequested, this, [this]() {
        if (isMaximized()) showNormal();
        else showMaximized();
    });
    connect(ribbon_, &FluentRibbon::windowCloseRequested, this, &QWidget::close);
    if (catiaBars_) {
        connect(catiaBars_, &CatiaToolbarManager::toolSelected, this, handleToolSelected);
        connect(catiaBars_, &CatiaToolbarManager::actionTriggered, this, &MainWindow::onActionTriggered);
    }
    if (leftToolbox_) {
        connect(leftToolbox_, &LeftToolboxBar::toolSelected, this, handleToolSelected);
        connect(leftToolbox_, &LeftToolboxBar::actionTriggered, this, &MainWindow::onActionTriggered);
    }
    if (toolboxAccordion_) {
        connect(toolboxAccordion_, &ToolboxAccordionWidget::toolSelected, this, handleToolSelected);
        connect(toolboxAccordion_, &ToolboxAccordionWidget::actionTriggered, this, &MainWindow::onActionTriggered);
    }

    connect(canvas_, &CadCanvasWidget::cursorWorldMoved, statusBar_, &FilterStatusBar::setCursorCoords);
    connect(canvas_, &CadCanvasWidget::statusHintChanged, statusBar_, &FilterStatusBar::setToolHint);
    connect(canvas_, &CadCanvasWidget::frameRendered, statusBar_, &FilterStatusBar::setFrameMs);
    connect(canvas_, &CadCanvasWidget::numericSubmitted, this, &MainWindow::onNumericSubmit);
    connect(canvas_, &CadCanvasWidget::contextActionRequested, this, &MainWindow::onActionTriggered);
    connect(canvas_, &CadCanvasWidget::toolChangeRequested, this, handleToolSelected);
    connect(canvas_, &CadCanvasWidget::walkStateChanged, this, [this]() {
        if (walkDlg_ && walkDlg_->isVisible()) walkDlg_->refreshFromTools();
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
        piecePanel_->syncSelectionFromTools();
        rightPanel_->refresh();
        statusBar_->setSelectionCount(tools_.selection().totalCount());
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
        rightPanel_->refresh();
        statusBar_->setSelectionCount(tools_.selection().totalCount());
        canvas_->update();
    });
    connect(piecePanel_, &PieceListPanel::internalSelected, this, [this](pds::geo::EntityId, pds::geo::EntityId) {
        rightPanel_->refresh();
        statusBar_->setSelectionCount(tools_.selection().totalCount());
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
        ribbon_->setToggleState("toggle_diff", on);
    });

    connect(statusBar_, &FilterStatusBar::filterChanged, this, [this]() {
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

    // Global shortcuts
    auto bindKey = [this](const QKeySequence& seq, const std::function<void()>& fn) {
        auto* sc = new QShortcut(seq, this);
        sc->setContext(Qt::WindowShortcut);
        connect(sc, &QShortcut::activated, this, fn);
    };
    bindKey(QKeySequence(Qt::Key_F1), [this]() { openNoviceGuide(0); });
    bindKey(QKeySequence(Qt::Key_F3), [this]() {
        if (piecePanel_) piecePanel_->setCollapsed(!piecePanel_->isCollapsed(), true);
    });
    bindKey(QKeySequence(Qt::Key_F5), [this]() { onActionTriggered("toggle_sew_cut_f5"); });
    bindKey(QKeySequence(QStringLiteral("Shift+F5")), [this]() { onActionTriggered("swap_sew_cut"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+F5")), [this]() { onActionTriggered("convert_all_cut_f5"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+F6")), [this]() { onActionTriggered("toggle_seam"); });
    bindKey(QKeySequence(Qt::Key_F8), [this]() { onActionTriggered("toggle_lengths"); });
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
    bindKey(QKeySequence(QStringLiteral("Ctrl+W")), [this]() { openWalkOptionsDialog(); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+C")), [this]() { onActionTriggered("edit_copy"); });
    bindKey(QKeySequence(QStringLiteral("Ctrl+V")), [this]() { onActionTriggered("edit_paste"); });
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
        tools_.escapeToSelect();
        ribbon_->setActiveTool(ToolId::Select);
        if (leftToolbox_) leftToolbox_->setActiveTool(ToolId::Select);
        if (toolboxAccordion_) toolboxAccordion_->setActiveTool(ToolId::Select);
        canvas_->update();
    });
}

void MainWindow::onActionTriggered(const QString& actionId) {
    if (actionId == "file_new") {
        pds::geo::PatternDocument doc;
        doc.styleName = "未命名款式";
        history_.reset(doc, "新建空白画布");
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
    } else if (actionId == "view_fit") {
        canvas_->fitAll();
    } else if (actionId == "toggle_seam") {
        showSeamAllowance_ = !showSeamAllowance_;
        canvas_->setShowSeamAllowance(showSeamAllowance_);
        ribbon_->setToggleState("toggle_seam", showSeamAllowance_);
    } else if (actionId == "toggle_lengths") {
        showSegmentLengths_ = !showSegmentLengths_;
        canvas_->setShowSegmentLengths(showSegmentLengths_);
        ribbon_->setToggleState("toggle_lengths", showSegmentLengths_);
    } else if (actionId == "toggle_diff") {
        showOriginalDiff_ = !showOriginalDiff_;
        canvas_->setShowOriginalDiff(showOriginalDiff_);
        ribbon_->setToggleState("toggle_diff", showOriginalDiff_);
        rightPanel_->setOriginalDiffChecked(showOriginalDiff_);
        if (showOriginalDiff_) setRightDrawerExpanded(true, 1, true);
    } else if (actionId == "toggle_piece_panel") {
        if (piecePanel_) {
            const bool nextCollapsed = !piecePanel_->isCollapsed();
            piecePanel_->setCollapsed(nextCollapsed, true);
            if (leftToolbox_) leftToolbox_->setPiecePanelExpanded(!nextCollapsed);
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
        ribbon_->setActiveTool(ToolId::Select);
        if (leftToolbox_) leftToolbox_->setActiveTool(ToolId::Select);
        if (toolboxAccordion_) toolboxAccordion_->setActiveTool(ToolId::Select);
        canvas_->update();
    } else if (actionId == "edit_copy") {
        if (tools_.copySelectedPieces()) statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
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
        auto* sSpin = new QDoubleSpinBox(&dlg); sSpin->setRange(0, 100); sSpin->setSuffix(" mm"); sSpin->setValue(10);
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
        auto* sSpin = new QDoubleSpinBox(&dlg); sSpin->setRange(0, 100); sSpin->setSuffix(" mm"); sSpin->setValue(10);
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
        cCombo->addItem(QStringLiteral("平角延伸 (Miter)"), static_cast<int>(pds::geo::CornerType::Miter));
        cCombo->addItem(QStringLiteral("方角 (Square)"), static_cast<int>(pds::geo::CornerType::Square));
        cCombo->addItem(QStringLiteral("阶梯角 (Step)"), static_cast<int>(pds::geo::CornerType::Step));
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
        if (tools_.flipSelectedPieces(true)) refreshAllViews(false);
    } else if (actionId == "flip_v") {
        if (tools_.flipSelectedPieces(false)) refreshAllViews(false);
    } else if (actionId == "align_grain") {
        if (tools_.alignSelectedPieceToGrainline()) refreshAllViews(false);
    } else if (actionId == "reset_grain") {
        if (tools_.resetSelectedGrainlineCenter()) refreshAllViews(false);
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
    } else if (actionId == "theme_light") {
        setDarkTheme(false);
    } else if (actionId == "theme_dark") {
        setDarkTheme(true);
    } else if (actionId == "toggle_glass_clarity") {
        highContrastGlass_ = !highContrastGlass_;
        ribbon_->setToggleState("toggle_glass_clarity", highContrastGlass_);
#ifdef Q_OS_MACOS
        macos::updateLiquidGlassAppearance(this, darkTheme_, highContrastGlass_);
#endif
    } else if (actionId == "cursor_hint_toggle") {
        const bool next = !canvas_->showCursorToolHint();
        canvas_->setShowCursorToolHint(next);
        ribbon_->setToggleState("cursor_hint_toggle", next);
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

void MainWindow::setDarkTheme(bool dark) {
    darkTheme_ = dark;
    FluentTheme::applyToApplication(qApp, dark);
    RichTooltipManager::instance().setDarkTheme(dark);
#ifdef Q_OS_MACOS
    macos::updateLiquidGlassAppearance(this, dark, highContrastGlass_);
#endif
    canvas_->setDarkCanvas(dark);
    ribbon_->setDarkTheme(dark);
    ribbon_->setToggleState("theme_dark", dark);
    ribbon_->setToggleState("theme_light", !dark);
    if (piecePanel_) piecePanel_->setDarkTheme(dark);
    if (catiaBars_) catiaBars_->setDarkTheme(dark);
    refreshAllViews(false);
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

void MainWindow::refreshAllViews(bool fitView) {
    tools_.rebuildSpatialIndex();
    canvas_->invalidateCache();
    piecePanel_->refresh();
    rightPanel_->refresh();
    ribbon_->setUndoRedoEnabled(history_.canUndo(), history_.canRedo());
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
}

void MainWindow::updateWindowTitle() {
    const QString dirty = history_.isDirty() ? QStringLiteral(" *") : QString();
    const QString style = QString::fromStdString(history_.document().styleName);
    const QString file = currentFilePath_.isEmpty() ? QString() : QString(" [%1]").arg(QFileInfo(currentFilePath_).fileName());
    const QString fullTitle = QStringLiteral("PatternStudio — %1%2%3").arg(style, file, dirty);
    setWindowTitle(fullTitle);
    if (ribbon_) {
        ribbon_->setDocumentTitle(QStringLiteral("%1%2%3").arg(style, file, dirty));
    }
}

void MainWindow::loadSamplePattern(int index) {
    auto doc = SamplePatterns::loadSample(index);
    history_.reset(doc, "加载内置示例样板");
    tools_.selection().clear();
    currentFilePath_.clear();
    refreshAllViews(true);
    statusBar_->setToolHint(QStringLiteral("已加载示例：%1（按 Home 全图适配，点击上方工具即可改版）")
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
        currentFilePath_ = filePath;
        tools_.selection().clear();
        refreshAllViews(true);
        statusBar_->setToolHint(QStringLiteral("已打开工程：%1").arg(fi.fileName()));
        return true;
    }

    if (ext == "pds") {
        // Fallback: check if the .pds file holds plain-text DXF geometry (up to 64 MB)
        QFile f(filePath);
        if (f.size() > 0 && f.size() <= 64LL * 1024 * 1024 && f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = f.readAll();
            f.close();
            if (raw.contains("SECTION") && raw.contains("ENTITIES") && raw.contains("EOF")) {
                auto dxfRes = DxfImporter::importString(raw.toStdString(), fi.completeBaseName().toStdString());
                if (dxfRes.ok) {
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
            tools_.setActiveTool(td->id);
            ribbon_->setActiveTool(td->id);
            if (leftToolbox_) leftToolbox_->setActiveTool(td->id);
            statusBar_->setToolHint(QString::fromUtf8(td->hintZh));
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
    if (event->modifiers() & Qt::ShiftModifier) keyText += "Shift+";
    if (event->modifiers() & Qt::AltModifier) keyText += "Alt+";
    if (k == Qt::Key_Backspace) keyText += "Backspace";
    else if (k == Qt::Key_Delete) keyText += "Del";
    else if (k == Qt::Key_Slash) keyText += "/";
    else if (k == Qt::Key_BracketLeft) keyText += "[";
    else if (k == Qt::Key_BracketRight) keyText += "]";
    else if (k == Qt::Key_Minus || k == Qt::Key_Underscore) keyText += "-";
    else if (k == Qt::Key_Equal || k == Qt::Key_Plus) keyText += "=";
    else if (k >= Qt::Key_F1 && k <= Qt::Key_F12) keyText += QString("F%1").arg(k - Qt::Key_F1 + 1);
    else if (k >= Qt::Key_A && k <= Qt::Key_Z) keyText += QChar(k);
    else if (k >= Qt::Key_0 && k <= Qt::Key_9) keyText += QChar(k);

    if (!keyText.isEmpty() && tools_.handleKeyPress(keyText.toStdString())) {
        ribbon_->setActiveTool(tools_.activeTool());
        if (leftToolbox_) leftToolbox_->setActiveTool(tools_.activeTool());
        statusBar_->setToolHint(QString::fromStdString(tools_.preview().statusMessage));
        refreshAllViews(false);
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (history_.isDirty()) {
        autosave_.saveSnapshot(history_);
    }
    QMainWindow::closeEvent(event);
}

bool MainWindow::saveWindowScreenshot(const QString& pngPath) {
    QFileInfo fi(pngPath);
    QDir().mkpath(fi.absolutePath());
    show();
    resize(1380, 860);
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
    show();
    resize(1380, 860);
    ribbon_->setTabIndex(2); // 缝份与工艺 tab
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
    show();
    resize(1380, 860);
    ribbon_->setTabIndex(4); // 测量与比对 tab
    tools_.setActiveTool(ToolId::WalkPiece);
    ribbon_->setActiveTool(ToolId::WalkPiece);
    if (leftToolbox_) leftToolbox_->setActiveTool(ToolId::WalkPiece);
    canvas_->fitAll();
    QApplication::processEvents();

    // Pick Front Piece as Walking Piece (Click 1), Back Piece as Stationary Piece (Click 2), Click 3 walks (BIG RED X!)
    const auto& pieces = history_.document().pieces;
    if (pieces.size() >= 2) {
        const auto& pWalk = pieces[0];
        const auto& pStat = pieces[1];
        const auto bbW = pds::geo::pieceWorldBBox(pWalk);
        const auto bbS = pds::geo::pieceWorldBBox(pStat);
        const pds::geo::Vec2 wPt{bbW.maxX - 10.0, bbW.minY + bbW.height() * 0.72};
        const pds::geo::Vec2 sPt{bbS.minX + 10.0, bbS.minY + bbS.height() * 0.72};
        const pds::geo::Vec2 walkClick3{bbS.minX + 10.0, bbS.minY + bbS.height() * 0.48};
        tools_.onMousePress(wPt, 45.0, false, false);
        tools_.onMousePress(sPt, 45.0, false, false);
        tools_.onMousePress(walkClick3, 45.0, false, false);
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
    show();
    resize(1440, 900);
    ribbon_->setTabIndex(5); // 测量与比对 tab (9-tab R6 ribbon!)
    tools_.setActiveTool(ToolId::WalkPiece);
    ribbon_->setActiveTool(ToolId::WalkPiece);
    if (leftToolbox_) leftToolbox_->setActiveTool(ToolId::WalkPiece);
    if (toolboxAccordion_) toolboxAccordion_->setActiveTool(ToolId::WalkPiece);
    canvas_->fitAll();
    QApplication::processEvents();

    const auto& pieces = history_.document().pieces;
    if (pieces.size() >= 2) {
        const auto bbW = pds::geo::pieceWorldBBox(pieces[0]);
        const auto bbS = pds::geo::pieceWorldBBox(pieces[1]);
        tools_.onMousePress({bbW.maxX - 10.0, bbW.minY + bbW.height() * 0.72}, 45.0, false, false);
        tools_.onMousePress({bbS.minX + 10.0, bbS.minY + bbS.height() * 0.72}, 45.0, false, false);
        // Click 3 along stationary edge -> BIG RED X + trails!
        tools_.onMousePress({bbS.minX + 10.0, bbS.minY + bbS.height() * 0.48}, 45.0, false, false);
    }

    openWalkOptionsDialog();
    walkDlg_->triggerDualNotch(); // Click 双片打眼刀 (F12) right at Red X!
    walkDlg_->adjustSize();
    // Place modeless Ctrl+W dialog cleanly on right portion so kissing pieces & Red X stay completely visible
    const QPoint topRight = mapToGlobal(QPoint(width() - walkDlg_->width() - 28, 175));
    walkDlg_->move(topRight);
    walkDlg_->show();
    refreshAllViews(false);
    QApplication::processEvents();

    // Composite floating Ctrl+W dialog over MainWindow grab so single PNG shows both cleanly!
    QPixmap base = grab();
    QPixmap dlgPm = walkDlg_->grab();
    const double dpr = base.devicePixelRatio();
    QPainter p(&base);
    const QPoint relPos = mapFromGlobal(walkDlg_->pos());
    // Draw subtle Fluent drop shadow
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
    show();
    resize(1380, 860);
    const auto& doc0 = history_.document();
    if (!doc0.pieces.empty()) {
        const auto pid0 = doc0.pieces[0].id;
        // 1. Bust / right side +15 mm adjustment on Front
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
        // 2. Dart creation
        tools_.selection().clear();
        tools_.selection().segments.insert({pid0, 2});
        tools_.createDartOnSelection(18.0, 75.0);
        // 3. Box pleat on Back piece
        if (doc0.pieces.size() >= 2) {
            const auto pid1 = doc0.pieces[1].id;
            tools_.selection().clear();
            tools_.selection().segments.insert({pid1, 0});
            tools_.createPleatOnSelection(22.0, true);
        }
        // 4. Copy & paste Front piece (+30mm)
        tools_.selection().clear();
        tools_.selection().pieceIds.insert(pid0);
        tools_.copySelectedPieces();
        tools_.pastePieces();
        // 5. Rotate & Flip minor collar piece
        if (doc0.pieces.size() >= 6) {
            tools_.selection().clear();
            tools_.selection().pieceIds.insert(doc0.pieces[5].id);
            tools_.rotateSelectedPieces(8.0);
        }
        // 6. Toggle F5 inner seam preview on Front piece
        tools_.selection().clear();
        tools_.selection().pieceIds.insert(pid0);
        tools_.toggleSewCutModeOnSelection();
        tools_.selection().clear();
    }

    // Turn ON Original Diff ghost overlay & expand right drawer to History tab!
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
    show();
    resize(1440, 900);
    setDarkTheme(true);
    setRightDrawerExpanded(false, -1, false);
    if (piecePanel_) piecePanel_->setCollapsed(false, false);

    // Mark 胸袋 as 未分配 (grey-white #C8CDD4!) and customize 里布 to emerald #22C55E
    for (auto& pc : history_.mutableDocument().pieces) {
        if (pc.name.find("胸袋") != std::string::npos) {
            pc.fabricType = "未分配";
        }
    }
    tools_.setFabricColor("里布", "#22C55E");
    tools_.setActiveTool(ToolId::MovePoint);
    ribbon_->setActiveTool(ToolId::MovePoint);
    if (catiaBars_) catiaBars_->setActiveTool(ToolId::MovePoint);
    ribbon_->setTabIndex(7); // 视图与设置 tab
    refreshAllViews(true);
    QApplication::processEvents();

    // Position synthetic cursor near Front piece showing tool icon + explanation pill
    if (!history_.document().pieces.empty()) {
        const auto bb = pds::geo::pieceWorldBBox(history_.document().pieces[0]);
        const QPointF sp = canvas_->worldToScreen(pds::geo::Vec2{bb.center().x, bb.center().y + 80.0});
        canvas_->setSyntheticCursorPos(sp);
    }
    QApplication::processEvents();

    // Trigger live dark RichTooltipPopup on toggle_internal_seam_f5 (full Chinese card, clear of spec tree!)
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
    show();
    resize(1440, 900);
    setDarkTheme(true);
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
    setDarkTheme(true);
    const bool prevTreeVis = piecePanel_ ? piecePanel_->isVisible() : false;
    if (piecePanel_) piecePanel_->hide();

    // Locate closed internal pocket cutout on Front piece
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

    // LEFT: default internal outer seam (isCutLinePrimary == false)
    tools_.selection().clear();
    if (pid != pds::geo::kInvalidId && iid != pds::geo::kInvalidId) {
        tools_.selection().internals.insert({pid, iid});
    }
    refreshAllViews(false);
    canvas_->zoomToWorldRect(zoomBox, 26.0);
    QApplication::processEvents();
    QPixmap leftPm = canvas_->grab();

    // RIGHT: F5 internal inner seam (isCutLinePrimary == true)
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

    // Zoom tight onto Front piece armhole + Collar piece area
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

    // Ensure starting at outer seam (isCutLinePrimary == false)
    if (!pieces.empty() && pieces[0].isCutLinePrimary) {
        tools_.toggleSewCutModeOnSelection();
    }
    refreshAllViews(false);
    canvas_->zoomToWorldRect(zoomBox, 26.0);
    QApplication::processEvents();
    const QPixmap leftPm = canvas_->grab();

    // Toggle F5 to inner seam (isCutLinePrimary == true) — EXACT same viewport & vertices!
    tools_.toggleSewCutModeOnSelection();
    refreshAllViews(false);
    canvas_->zoomToWorldRect(zoomBox, 26.0);
    QApplication::processEvents();
    const QPixmap rightPm = canvas_->grab();

    // Stitch crisp side-by-side comparison image with titles (normalize DPR to 1.0 so panels fill frames edge-to-edge)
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

    // Subtle frames
    p.setPen(QPen(QColor("#C8C6C4"), 1.5));
    p.drawRect(pad, hdrH + pad, pw, ph);
    p.drawRect(rx, hdrH + pad, pw, ph);
    p.end();

    return out.save(pngPath, "PNG");
}

} // namespace pds::ui
