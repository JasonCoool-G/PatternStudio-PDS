#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_history/autosave_guard.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_tools/tool_manager.hpp"
#include <QMainWindow>
#include <QString>
#include <vector>

class QDockWidget;
class QLabel;
class QMenuBar;
class QToolButton;
class QWidget;

namespace pds::ui {

enum class UiMode : int {
    ClassicPds = 0, // Default startup: Classic Optitex PDS style (7 menus + 9 classic toolbars + top piece bar + docks)
    Modern = 1      // Modern Fluent Ribbon + 12 CATIA toolbars + transparent floating spec tree + right drawer
};

class CadCanvasWidget;
class CatiaToolbarManager;
class ClassicMenuBarBuilder;
class ClassicToolbarManager;
class ClassicToolboxDock;
class CompareLengthPanel;
class ConstraintManagerPanel;
class FilterStatusBar;
class FluentRibbon;
class InspectorHistoryPanel;
class LeftToolboxBar;
class PieceBarWidget;
class PieceListPanel;
class PieceSummaryTablePanel;
class PomTablePanel;
class ToolboxAccordionWidget;
class ViewSelectionPanel;
class WalkOptionsDialog;

class PDS_UI_API MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    // Dual-UI real-time hot switching (zero restart, preserves document/history/selection)
    void setUiMode(UiMode mode, bool persist = true);
    UiMode uiMode() const { return uiMode_; }
    QMenuBar* classicMenuBar() const;

    // Public hooks for automated UI testing & CLI flags
    void loadSamplePattern(int index);
    void importDxfAsync(const QString& filePath);
    bool importDxfSync(const QString& filePath, QString* outError = nullptr);
    bool saveProject(const QString& filePath);
    bool openProject(const QString& filePath);
    void openNestingDialog();
    void openWalkOptionsDialog();
    void openNotchSettingsDialog();
    void openLineStyleSettingsDialog();
    void openSpaceManagerDialog();
    void openPreferencesDialog(int initialCategory = 0);
    void openBatchRunnerDialog();
    void setViewingHiddenSpace(bool hidden);
    void openFabricColorDialog();
    void openNoviceGuide(int chapter = 0);
    void openOnboardingTour();
    void setDarkTheme(bool dark, bool persist = false);
    bool isDarkTheme() const { return darkTheme_; }
    void setRightDrawerExpanded(bool expanded, int tabIndex = -1, bool animate = true);
    bool isRightDrawerExpanded() const { return rightDrawerExpanded_; }
    bool isSpecTreeCollapsed() const;

    bool saveClassicUiScreenshot(const QString& pngPath);
    bool saveModernUiScreenshot(const QString& pngPath);
    bool savePreferencesScreenshot(const QString& pngPath);
    bool saveWindowScreenshot(const QString& pngPath);
    bool saveNestingScreenshot(const QString& pngPath);
    bool saveF5Screenshot(const QString& pngPath);
    bool saveWalkScreenshot(const QString& pngPath);
    bool saveZoomSeamScreenshot(const QString& pngPath);
    bool saveCtrlWScreenshot(const QString& pngPath);
    bool saveToolboxScreenshot(const QString& pngPath);
    bool saveBizDiffScreenshot(const QString& pngPath);
    bool saveCatiaAutoCadScreenshot(const QString& pngPath);
    bool saveInternalF5Screenshot(const QString& pngPath);
    bool saveDrawerMenuScreenshot(const QString& pngPath);

    void selectLeftDockTab(int idx);
    void expandToolboxCategories(const QList<int>& indices);
    ToolboxAccordionWidget* toolboxAccordion() const;
    CatiaToolbarManager* catiaToolbars() const { return catiaBars_; }
    ClassicToolbarManager* classicToolbars() const { return classicToolbars_; }
    ClassicMenuBarBuilder* classicMenuBuilder() const { return classicMenuBuilder_; }
    FluentRibbon* ribbon() const { return ribbon_; }
    PieceListPanel* pieceTree() const { return piecePanel_; }
    PieceBarWidget* pieceBar() const { return pieceBar_; }
    ClassicToolboxDock* classicToolbox() const { return classicToolbox_; }
    ViewSelectionPanel* viewSelectionPanel() const { return viewF10Panel_; }
    CompareLengthPanel* compareLengthPanel() const { return comparePanel_; }
    PomTablePanel* pomTablePanel() const { return pomPanel_; }
    PieceSummaryTablePanel* pieceSummaryPanel() const { return pieceTablePanel_; }
    ConstraintManagerPanel* constraintManagerPanel() const { return constraintPanel_; }
    InspectorHistoryPanel* rightDrawerPanel() const { return rightPanel_; }

    pds::history::HistoryManager& history() { return history_; }
    pds::tools::ToolManager& toolManager() { return tools_; }
    CadCanvasWidget* canvas() const { return canvas_; }

protected:
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
#ifndef Q_OS_WIN
    bool eventFilter(QObject* watched, QEvent* event) override;
#endif
    void keyPressEvent(QKeyEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void buildLayout();
    void buildClassicChrome();
    void connectSignals();
    void refreshAllViews(bool fitView = false);
    void updateWindowTitle();
    void updateClassicMenuStates();
    void loadPersistedSettings();
    void saveShortcutSettings();
    void loadNotchDefaults();
    void saveNotchDefaults();
    void loadLineStyleSettings();
    void saveLineStyleSettings();
    void updateDrawerRailChecks();
    void checkCrashRecovery();
    void onQuickImportDxf();
    void onQuickOpenProject();
    void onQuickSaveProject(bool saveAs = false);
    void onExportDxf();
    void onExportPlt();
    void onExportSvg();
    void onExportPdf(bool techPack);
    void onExportCsv();
    void handleToolSelected(pds::tools::ToolId id);
    void handleLibraryAction(const QString& actionId, pds::geo::EntityId pieceId);
    bool dispatchShortcutAction(const std::string& resolvedAction);
    void onActionTriggered(const QString& actionId);
    void onNumericSubmit(double v1, double v2);
    void syncClassicDockVisibility(bool showClassic);
    bool isClassicTitleDraggableAt(const QPoint& globalPos) const;
    void setClassicTitleMaximizedState(bool maximized);

    pds::history::HistoryManager history_;
    pds::history::AutosaveGuard autosave_;
    pds::tools::ToolManager tools_;
    QString currentFilePath_;
    UiMode uiMode_ = UiMode::ClassicPds;
    bool showOriginalDiff_ = false;
    bool showSegmentLengths_ = false;
    bool showSeamAllowance_ = true;
    bool darkTheme_ = true;
    bool highContrastGlass_ = false;
    bool winStyled_ = false;
    bool rightDrawerExpanded_ = false;
    int rightDrawerTab_ = 0;
    bool classicPieceBarVisible_ = true;
    bool hasClipboardPieces_ = false;
    double exportScale_ = 1.0;
    bool exportPdfTechPackA4_ = true;
    int decimalPrecision_ = 2;
    double gridSpacingMm_ = 20.0;
    double snapRadiusPx_ = 10.0;

    // Shared top container hosting either Classic Title+MenuBar OR Modern FluentRibbon
    QWidget* topChromeContainer_ = nullptr;
    QWidget* classicHeaderWrap_ = nullptr;
    QWidget* classicTitleBar_ = nullptr;
    QLabel* classicTitleLabel_ = nullptr;
    QToolButton* classicMinBtn_ = nullptr;
    QToolButton* classicMaxBtn_ = nullptr;
    QToolButton* classicCloseBtn_ = nullptr;

    // Classic PDS UI chrome & docks
    ClassicMenuBarBuilder* classicMenuBuilder_ = nullptr;
    ClassicToolbarManager* classicToolbars_ = nullptr;
    PieceBarWidget* pieceBar_ = nullptr;
    QDockWidget* dockToolbox_ = nullptr;
    ClassicToolboxDock* classicToolbox_ = nullptr;
    QDockWidget* dockViewF10_ = nullptr;
    ViewSelectionPanel* viewF10Panel_ = nullptr;
    QDockWidget* dockCompare_ = nullptr;
    CompareLengthPanel* comparePanel_ = nullptr;
    QDockWidget* dockPom_ = nullptr;
    PomTablePanel* pomPanel_ = nullptr;
    QDockWidget* dockPieceTable_ = nullptr;
    PieceSummaryTablePanel* pieceTablePanel_ = nullptr;
    QDockWidget* dockConstraints_ = nullptr;
    ConstraintManagerPanel* constraintPanel_ = nullptr;
    QDockWidget* dockClassicInspector_ = nullptr;
    InspectorHistoryPanel* classicInspectorPanel_ = nullptr;
    std::vector<std::pair<QDockWidget*, bool>> classicDockStates_;

    // Modern Ribbon UI chrome
    FluentRibbon* ribbon_ = nullptr;
    CatiaToolbarManager* catiaBars_ = nullptr;
    std::vector<bool> modernCatiaVisState_;
    LeftToolboxBar* leftToolbox_ = nullptr;
    mutable ToolboxAccordionWidget* toolboxAccordion_ = nullptr;
    WalkOptionsDialog* walkDlg_ = nullptr;
    QDialog* spaceDlg_ = nullptr;
    CadCanvasWidget* canvas_ = nullptr;
    PieceListPanel* piecePanel_ = nullptr;
    QWidget* rightDrawerRail_ = nullptr;
    QToolButton* railPropsBtn_ = nullptr;
    QToolButton* railHistoryBtn_ = nullptr;
    InspectorHistoryPanel* rightPanel_ = nullptr;
    FilterStatusBar* statusBar_ = nullptr;
};

} // namespace pds::ui
