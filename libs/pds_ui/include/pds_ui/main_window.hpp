#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_history/autosave_guard.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_tools/tool_manager.hpp"
#include <QMainWindow>
#include <QString>

class QToolButton;

namespace pds::ui {

class CadCanvasWidget;
class CatiaToolbarManager;
class FluentRibbon;
class LeftToolboxBar;
class ToolboxAccordionWidget;
class WalkOptionsDialog;
class PieceListPanel;
class InspectorHistoryPanel;
class FilterStatusBar;

class PDS_UI_API MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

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
    void setViewingHiddenSpace(bool hidden);
    void openFabricColorDialog();
    void openNoviceGuide(int chapter = 0);
    void openOnboardingTour();
    void setDarkTheme(bool dark);
    bool isDarkTheme() const { return darkTheme_; }
    void setRightDrawerExpanded(bool expanded, int tabIndex = -1, bool animate = true);
    bool isRightDrawerExpanded() const { return rightDrawerExpanded_; }
    bool isSpecTreeCollapsed() const;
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
    FluentRibbon* ribbon() const { return ribbon_; }
    PieceListPanel* pieceTree() const { return piecePanel_; }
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
    void connectSignals();
    void refreshAllViews(bool fitView = false);
    void updateWindowTitle();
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
    void onActionTriggered(const QString& actionId);
    void onNumericSubmit(double v1, double v2);

    pds::history::HistoryManager history_;
    pds::history::AutosaveGuard autosave_;
    pds::tools::ToolManager tools_;
    QString currentFilePath_;
    bool showOriginalDiff_ = false;
    bool showSegmentLengths_ = false;
    bool showSeamAllowance_ = true;
    bool darkTheme_ = true;
    bool highContrastGlass_ = false;
    bool winStyled_ = false;
    bool rightDrawerExpanded_ = false;
    int rightDrawerTab_ = 0;

    FluentRibbon* ribbon_ = nullptr;
    CatiaToolbarManager* catiaBars_ = nullptr;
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
