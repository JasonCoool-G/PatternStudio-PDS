#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_ui/line_style_dialog.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_tools/shortcut_profile.hpp"
#include <QDialog>
#include <QString>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace pds::batch { class BatchEngine; }

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;

namespace pds::ui {

// ============================================================================
// 1. PreferencesDialog (Shortcut '\') — Unified Settings & Dual-UI Preview Switcher
// ============================================================================
struct PreferencesState {
    int uiMode = 0; // 0 = ClassicPds, 1 = Modern
    bool darkTheme = true;
    bool showCursorHint = true;
    bool showGrid = true;
    CadLineStyleConfig lineStyle = CadLineStyleConfig::autoCadFine();
    pds::geo::UnitMode unit = pds::geo::UnitMode::Mm;
    int decimalPrecision = 2;
    double gridSpacingMm = 20.0;
    double snapRadiusPx = 10.0;
    double defaultSeamMm = 10.0;
    pds::geo::CornerType defaultCorner = pds::geo::CornerType::Miter;
    pds::geo::NotchType defaultNotchType = pds::geo::NotchType::VNotch;
    double defaultNotchWidthMm = 3.0;
    double defaultNotchDepthMm = 4.0;
    double defaultDartWidthMm = 24.0;
    double defaultDartDepthMm = 90.0;
    double defaultPleatDepthMm = 20.0;
    double exportScale = 1.0;
    bool exportPdfTechPackA4 = true;
};

class UiModePreviewCard;

class PDS_UI_API PreferencesDialog : public QDialog {
    Q_OBJECT
public:
    explicit PreferencesDialog(const PreferencesState& initial,
                               pds::tools::ShortcutProfileManager& shortcuts,
                               int initialCategory = 0,
                               QWidget* parent = nullptr);

    PreferencesState state() const { return state_; }
    void selectCategory(int idx);

signals:
    void uiModePreviewRequested(int uiMode);
    void themePreviewRequested(bool dark);
    void applied(const PreferencesState& state);

private:
    QWidget* buildUiModePage();
    QWidget* buildThemeLinePage();
    QWidget* buildShortcutsPage();
    QWidget* buildUnitsPage();
    QWidget* buildCraftDefaultsPage();
    QWidget* buildExportLayersPage();

    void syncControlsFromState();
    void collectStateFromControls();
    void refreshShortcutTable(const QString& filter = QString());
    void populateLayerTable(bool autoCadPreset);
    void resetDefaults();

    PreferencesState state_;
    PreferencesState initialState_;
    pds::tools::ShortcutProfileManager& shortcuts_;
    bool updating_ = false;

    QListWidget* navList_ = nullptr;
    QStackedWidget* pages_ = nullptr;

    // Page 0: Dual UI Mode
    UiModePreviewCard* classicCard_ = nullptr;
    UiModePreviewCard* modernCard_ = nullptr;
    QCheckBox* livePreviewChk_ = nullptr;
    QCheckBox* linkShortcutChk_ = nullptr;
    QCheckBox* cursorHintChk_ = nullptr;

    // Page 1: Theme & Line Style
    QPushButton* darkThemeBtn_ = nullptr;
    QPushButton* lightThemeBtn_ = nullptr;
    LineStylePreviewWidget* linePreview_ = nullptr;
    QCheckBox* showGridChk_ = nullptr;

    // Page 2: Shortcuts
    QComboBox* shortcutProfileCombo_ = nullptr;
    QCheckBox* indepOverrideChk_ = nullptr;
    QLineEdit* shortcutSearchEdit_ = nullptr;
    QTableWidget* shortcutTable_ = nullptr;
    QKeySequenceEdit* keySeqEdit_ = nullptr;

    // Page 3: Units & Precision
    QComboBox* unitCombo_ = nullptr;
    QSpinBox* precisionSpin_ = nullptr;
    QDoubleSpinBox* gridSpacingSpin_ = nullptr;
    QDoubleSpinBox* snapRadiusSpin_ = nullptr;

    // Page 4: Craft Defaults
    QDoubleSpinBox* seamSpin_ = nullptr;
    QComboBox* cornerCombo_ = nullptr;
    QComboBox* notchTypeCombo_ = nullptr;
    QDoubleSpinBox* notchWSpin_ = nullptr;
    QDoubleSpinBox* notchDSpin_ = nullptr;
    QDoubleSpinBox* dartWSpin_ = nullptr;
    QDoubleSpinBox* dartDSpin_ = nullptr;
    QDoubleSpinBox* pleatDSpin_ = nullptr;

    // Page 5: Export & 24-Layer DXF Table
    QDoubleSpinBox* exportScaleSpin_ = nullptr;
    QComboBox* pdfModeCombo_ = nullptr;
    QTableWidget* layerTable_ = nullptr;
};

// ============================================================================
// 2. BatchRunnerDialog — .btf Batch Script Editor, Executor & Live Color Log
// ============================================================================
class PDS_UI_API BatchRunnerDialog : public QDialog {
    Q_OBJECT
public:
    explicit BatchRunnerDialog(pds::history::HistoryManager& history,
                               bool darkTheme = true,
                               QWidget* parent = nullptr);
    ~BatchRunnerDialog() override;

    void setScriptText(const QString& text);
    QString scriptText() const;

signals:
    void documentModified();

private:
    void openScriptFile();
    void saveScriptFile();
    void insertSampleTemplate();
    void runScript(bool continueAfterError);
    void stopScript();
    void exportLogReport();

    pds::history::HistoryManager& history_;
    bool dark_ = true;
    QString currentScriptDir_;
    std::atomic<bool> stopFlag_{false};
    std::unique_ptr<pds::batch::BatchEngine> engine_;
    std::unique_ptr<pds::history::HistoryManager> scratchHistory_;

    QPlainTextEdit* editor_ = nullptr;
    QTableWidget* logTable_ = nullptr;
    QProgressBar* progressBar_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QCheckBox* applyToLiveDocChk_ = nullptr;
};

// ============================================================================
// 3. CraftParamDialogs — Industrial Craft Parameter Dialog Suite
// ============================================================================
class PDS_UI_API SeamCornerDialog : public QDialog {
    Q_OBJECT
public:
    explicit SeamCornerDialog(pds::geo::CornerType initial = pds::geo::CornerType::Miter,
                              double initialParamMm = 0.0,
                              bool darkTheme = true,
                              QWidget* parent = nullptr);

    pds::geo::CornerType cornerType() const;
    double paramMm() const;
    int applyScope() const; // 0=选中点, 1=当前裁片全部转角, 2=全部可见裁片

private:
    QComboBox* typeCombo_ = nullptr;
    QDoubleSpinBox* paramSpin_ = nullptr;
    QComboBox* scopeCombo_ = nullptr;
    QLabel* descLabel_ = nullptr;
    QWidget* previewWidget_ = nullptr;
};

class PDS_UI_API DartParamDialog : public QDialog {
    Q_OBJECT
public:
    enum Mode { SingleWithCap = 0, RotateRigid = 1, MultiDart = 2, FanSpread = 3 };

    explicit DartParamDialog(Mode initialMode = SingleWithCap,
                             double defaultWidthMm = 24.0,
                             double defaultDepthMm = 90.0,
                             QWidget* parent = nullptr);

    Mode mode() const;
    double widthMm() const;
    double depthMm() const;
    pds::geo::DartFoldDir foldDir() const;
    int dartCount() const;
    double pivotAngleDeg() const;
    bool addApexDrill() const;

private:
    QComboBox* modeCombo_ = nullptr;
    QDoubleSpinBox* widthSpin_ = nullptr;
    QDoubleSpinBox* depthSpin_ = nullptr;
    QComboBox* foldCombo_ = nullptr;
    QSpinBox* countSpin_ = nullptr;
    QDoubleSpinBox* angleSpin_ = nullptr;
    QCheckBox* drillChk_ = nullptr;
};

class PDS_UI_API PleatParamDialog : public QDialog {
    Q_OBJECT
public:
    explicit PleatParamDialog(pds::geo::PleatKind initialKind = pds::geo::PleatKind::Knife,
                              double defaultDepthMm = 20.0,
                              QWidget* parent = nullptr);

    pds::geo::PleatKind pleatKind() const;
    double topDepthMm() const;
    double bottomDepthMm() const;
    int pleatCount() const;
    double spacingMm() const;
    bool foldRight() const;
    bool initiallyOpen() const;

private:
    QComboBox* kindCombo_ = nullptr;
    QDoubleSpinBox* topDepthSpin_ = nullptr;
    QDoubleSpinBox* bottomDepthSpin_ = nullptr;
    QSpinBox* countSpin_ = nullptr;
    QDoubleSpinBox* spacingSpin_ = nullptr;
    QComboBox* dirCombo_ = nullptr;
    QCheckBox* openChk_ = nullptr;
};

class PDS_UI_API FullnessParamDialog : public QDialog {
    Q_OBJECT
public:
    explicit FullnessParamDialog(double defaultStartMm = 20.0,
                                 double defaultEndMm = 0.0,
                                 QWidget* parent = nullptr);

    double spreadStartMm() const;
    double spreadEndMm() const;

private:
    QDoubleSpinBox* startSpin_ = nullptr;
    QDoubleSpinBox* endSpin_ = nullptr;
    QCheckBox* symChk_ = nullptr;
};

class PDS_UI_API ShrinkageScaleDialog : public QDialog {
    Q_OBJECT
public:
    explicit ShrinkageScaleDialog(QWidget* parent = nullptr);

    double scaleXPercent() const;
    double scaleYPercent() const;
    bool preserveNotches() const;
    bool preserveDrills() const;
    bool applyToAllVisible() const;

private:
    QDoubleSpinBox* scaleXSpin_ = nullptr;
    QDoubleSpinBox* scaleYSpin_ = nullptr;
    QCheckBox* lockAspectChk_ = nullptr;
    QCheckBox* preserveNotchesChk_ = nullptr;
    QCheckBox* preserveDrillsChk_ = nullptr;
    QComboBox* scopeCombo_ = nullptr;
    QLabel* hintLabel_ = nullptr;
};

class PDS_UI_API PrimitivePieceDialog : public QDialog {
    Q_OBJECT
public:
    enum ShapeKind { Polygon = 0, Sector = 1, ArcBand = 2, Spiral = 3, Gusset = 4 };

    explicit PrimitivePieceDialog(ShapeKind initialKind = Polygon,
                                  double defaultSeamMm = 10.0,
                                  QWidget* parent = nullptr);

    ShapeKind shapeKind() const;
    QString pieceName() const;
    QString fabricType() const;
    double seamMm() const;
    int sides() const;
    double paramA() const; // radius / innerRadius / bandWidth / turns / width
    double paramB() const; // outerRadius / topLength / innerRadius / length
    double paramC() const; // sweepDeg / bottomLength / bandWidth / topCurve

private:
    void updateLabelsForShape(int kindIdx);

    QComboBox* shapeCombo_ = nullptr;
    QLineEdit* nameEdit_ = nullptr;
    QComboBox* fabricCombo_ = nullptr;
    QDoubleSpinBox* seamSpin_ = nullptr;
    QSpinBox* sidesSpin_ = nullptr;
    QLabel* sidesLabel_ = nullptr;
    QDoubleSpinBox* paramASpin_ = nullptr;
    QLabel* paramALabel_ = nullptr;
    QDoubleSpinBox* paramBSpin_ = nullptr;
    QLabel* paramBLabel_ = nullptr;
    QDoubleSpinBox* paramCSpin_ = nullptr;
    QLabel* paramCLabel_ = nullptr;
};

} // namespace pds::ui
