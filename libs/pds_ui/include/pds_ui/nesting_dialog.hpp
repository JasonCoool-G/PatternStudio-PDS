#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_nesting/nesting_engine.hpp"
#include "pds_nesting/nesting_types.hpp"
#include <QDialog>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QTabWidget;

namespace pds::ui {

class NestingPreviewCanvas;

class PDS_UI_API NestingDialog : public QDialog {
    Q_OBJECT
public:
    explicit NestingDialog(const pds::geo::PatternDocument& doc, QWidget* parent = nullptr);
    ~NestingDialog() override;

    void startNesting();
    void cancelNesting();
    void runNestingSyncForTest(); // Runs synchronously for deterministic screenshot/tests
    bool isRunning() const { return running_.load(); }
    const std::vector<pds::nesting::FabricNestResult>& results() const { return results_; }

    void setOutputDirectory(const QString& dir);

signals:
    void nestingFinished(bool ok);

private:
    struct FabricTabWidgets {
        std::string fabricType;
        QDoubleSpinBox* widthSpin = nullptr;
        QDoubleSpinBox* maxLenSpin = nullptr;
        QDoubleSpinBox* marginSpin = nullptr;
        QDoubleSpinBox* gapSpin = nullptr;
        QRadioButton* fixedModeRadio = nullptr;
        QRadioButton* fitModeRadio = nullptr;
        QSpinBox* setsSpin = nullptr;
        QLabel* resultBadge = nullptr;
    };

    void buildUi();
    QWidget* createFabricTab(const std::string& fabricType);
    std::vector<pds::nesting::FabricNestConfig> collectConfigs() const;
    void updatePreviewForCurrentTab();
    void onBatchExport();
    void joinWorker();

    pds::geo::PatternDocument doc_;
    std::vector<FabricTabWidgets> tabWidgets_;
    std::vector<pds::nesting::FabricNestResult> results_;

    QTabWidget* fabricTabs_ = nullptr;
    NestingPreviewCanvas* preview_ = nullptr;
    QLabel* summaryLabel_ = nullptr;
    QProgressBar* progressBar_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QPushButton* startBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;

    QCheckBox* exportPltCheck_ = nullptr;
    QCheckBox* exportDxfCheck_ = nullptr;
    QComboBox* dxfFormatCombo_ = nullptr;
    QCheckBox* exportReportCheck_ = nullptr;
    QLineEdit* outDirEdit_ = nullptr;
    QPushButton* browseBtn_ = nullptr;
    QPushButton* exportBtn_ = nullptr;

    std::atomic<bool> running_{false};
    std::atomic<bool> cancelFlag_{false};
    std::thread worker_;
};

} // namespace pds::ui
