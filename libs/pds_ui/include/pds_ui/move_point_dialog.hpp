#pragma once

#include "pds_ui/ui_export.hpp"
#include <QDialog>

class QCheckBox;
class QDoubleSpinBox;
class QPushButton;

namespace pds::ui {

// Optitex PDS 19-style "移动点" dialog opened after Click-2 of MovePoint (M)
class PDS_UI_API MovePointDialog : public QDialog {
    Q_OBJECT
public:
    explicit MovePointDialog(double dxMm, double dyMm, QWidget* parent = nullptr);

    double dxMm() const;
    double dyMm() const;
    bool skipFutureDialogs() const;

private:
    void syncFromDxDy();
    void syncFromDistAngle();

    bool updating_ = false;
    QCheckBox* skipChk_ = nullptr;
    QDoubleSpinBox* dxSpin_ = nullptr;
    QDoubleSpinBox* dySpin_ = nullptr;
    QDoubleSpinBox* distSpin_ = nullptr;
    QDoubleSpinBox* angleSpin_ = nullptr;
    QPushButton* okBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
};

} // namespace pds::ui
