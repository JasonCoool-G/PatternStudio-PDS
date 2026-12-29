#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_tools/tool_manager.hpp"
#include <QDialog>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace pds::ui {

class PDS_UI_API NotchPreviewWidget : public QWidget {
    Q_OBJECT
public:
    explicit NotchPreviewWidget(QWidget* parent = nullptr);

    void setNotch(pds::geo::NotchType type, double widthMm, double depthMm);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    pds::geo::NotchType type_ = pds::geo::NotchType::VNotch;
    double widthMm_ = 3.0;
    double depthMm_ = 4.0;
};

// Populate a QComboBox with all 6 standard garment CAD notch types (V/U/BOX/T/I/L)
PDS_UI_API void populateNotchTypeCombo(QComboBox* combo);

// Confirmation dialog popped after clicking with AddNotch (N) / AddNotchOnPoint (Shift+N)
class PDS_UI_API AddNotchDialog : public QDialog {
    Q_OBJECT
public:
    explicit AddNotchDialog(const pds::tools::PendingNotchConfirm& info, QWidget* parent = nullptr);

    double distFromPrevMm() const;
    bool insertPointFirst() const;
    pds::geo::NotchType notchType() const;
    double widthMm() const;
    double depthMm() const;
    bool saveAsDefault() const;
    bool skipFutureDialogs() const;

private:
    void syncFromPrev();
    void syncFromNext();
    void syncFromPercent();
    void updatePreview();

    double segLenMm_ = 0.0;
    bool isOnExistingPoint_ = false;
    bool updating_ = false;

    QDoubleSpinBox* distPrevSpin_ = nullptr;
    QDoubleSpinBox* distNextSpin_ = nullptr;
    QDoubleSpinBox* percentSpin_ = nullptr;
    QCheckBox* insertPtChk_ = nullptr;

    NotchPreviewWidget* preview_ = nullptr;
    QComboBox* typeCombo_ = nullptr;
    QDoubleSpinBox* widthSpin_ = nullptr;
    QDoubleSpinBox* depthSpin_ = nullptr;
    QCheckBox* saveDefaultChk_ = nullptr;
    QCheckBox* skipChk_ = nullptr;
    QPushButton* okBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
};

// Global Notch Default Settings Dialog (persisted via QSettings)
class PDS_UI_API NotchSettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit NotchSettingsDialog(pds::geo::NotchType defaultType,
                                 double defaultWidthMm,
                                 double defaultDepthMm,
                                 bool insertPointFirst,
                                 bool showConfirmDialog,
                                 QWidget* parent = nullptr);

    pds::geo::NotchType notchType() const;
    double widthMm() const;
    double depthMm() const;
    bool insertPointFirst() const;
    bool showConfirmDialog() const;

private:
    void updatePreview();

    NotchPreviewWidget* preview_ = nullptr;
    QComboBox* typeCombo_ = nullptr;
    QDoubleSpinBox* widthSpin_ = nullptr;
    QDoubleSpinBox* depthSpin_ = nullptr;
    QCheckBox* insertPtChk_ = nullptr;
    QCheckBox* confirmDlgChk_ = nullptr;
    QPushButton* okBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
};

} // namespace pds::ui
