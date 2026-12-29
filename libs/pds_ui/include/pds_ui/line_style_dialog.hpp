#pragma once

#include "pds_ui/ui_export.hpp"
#include <QColor>
#include <QDialog>
#include <QPen>
#include <QWidget>
#include <array>
#include <cmath>
#include <cstdint>

class QComboBox;
class QDoubleSpinBox;
class QPushButton;

namespace pds::ui {

enum class CadPenStyle : int {
    Solid = 0,        // 实线
    FineDash = 1,     // 细密虚线
    StandardDash = 2, // 标准虚线
    Dot = 3,          // 点线
    DashDot = 4,      // 点划线
    DashDotDot = 5    // 双点划线
};

struct CadLineSpec {
    CadPenStyle style = CadPenStyle::Solid;
    double widthPx = 1.0;

    bool operator==(const CadLineSpec& o) const {
        return style == o.style && std::abs(widthPx - o.widthPx) < 1e-6;
    }
    bool operator!=(const CadLineSpec& o) const { return !(*this == o); }
};

struct PDS_UI_API CadLineStyleConfig {
    CadLineSpec primaryOutline{CadPenStyle::Solid, 1.0};
    CadLineSpec seamLine{CadPenStyle::FineDash, 0.9};
    CadLineSpec internalLine{CadPenStyle::Solid, 0.85};
    CadLineSpec dartLine{CadPenStyle::DashDot, 0.9};
    CadLineSpec grainline{CadPenStyle::Solid, 0.85};
    CadLineSpec notchLine{CadPenStyle::Solid, 1.05};
    CadLineSpec drillLine{CadPenStyle::Solid, 0.9};
    double dashScale = 1.0;

    static CadLineStyleConfig autoCadFine();
    static CadLineStyleConfig standardDefault();
    static CadLineStyleConfig presentationBold();

    uint64_t hash() const;
    void loadFromSettings();
    void saveToSettings() const;
};

// Build a crisp screen-space cosmetic pen matching the user's line style, width (px) and dash density.
PDS_UI_API QPen buildCosmeticPen(const QColor& color,
                                 const CadLineSpec& spec,
                                 double dashScale = 1.0,
                                 bool forceSolid = false,
                                 double widthDeltaPx = 0.0);

PDS_UI_API void populateCadPenStyleCombo(QComboBox* combo);

class PDS_UI_API LineStylePreviewWidget : public QWidget {
    Q_OBJECT
public:
    explicit LineStylePreviewWidget(bool darkTheme = true, QWidget* parent = nullptr);

    void setConfig(const CadLineStyleConfig& cfg);
    void setDarkTheme(bool dark);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    CadLineStyleConfig cfg_ = CadLineStyleConfig::autoCadFine();
    bool darkTheme_ = true;
};

class PDS_UI_API LineStyleSettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit LineStyleSettingsDialog(const CadLineStyleConfig& current,
                                     bool darkTheme = true,
                                     QWidget* parent = nullptr);

    CadLineStyleConfig config() const { return cfg_; }

private:
    void syncWidgetsFromConfig();
    void syncConfigFromWidgets();
    void applyPreset(const CadLineStyleConfig& preset);

    struct RowWidgets {
        QComboBox* styleCombo = nullptr;
        QDoubleSpinBox* widthSpin = nullptr;
    };

    CadLineStyleConfig cfg_;
    bool updating_ = false;

    LineStylePreviewWidget* preview_ = nullptr;
    std::array<RowWidgets, 7> rows_{};
    QDoubleSpinBox* dashScaleSpin_ = nullptr;
    QPushButton* presetAutoCadBtn_ = nullptr;
    QPushButton* presetStandardBtn_ = nullptr;
    QPushButton* presetBoldBtn_ = nullptr;
    QPushButton* okBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
};

} // namespace pds::ui
