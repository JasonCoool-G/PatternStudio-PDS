#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_tools/tool_manager.hpp"
#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QPushButton;
class QRadioButton;

namespace pds::ui {

// Modeless Optitex PDS 19-style "步行状态及选项" floating dialog (Ctrl+W)
class PDS_UI_API WalkOptionsDialog : public QDialog {
    Q_OBJECT
public:
    explicit WalkOptionsDialog(pds::tools::ToolManager& tools, QWidget* parent = nullptr);

    void refreshFromTools();
    void triggerDualNotch() { onNotchBoth(); }

signals:
    void walkChanged();
    void documentModified();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void buildUi();
    void applyChanges(bool applyDistance);
    void onNotchBoth();
    void onNotchStat();
    void onNotchMove();

    pds::tools::ToolManager& tools_;
    bool updating_ = false;

    QDoubleSpinBox* stepSpin_ = nullptr;
    QPushButton* stepPrevBtn_ = nullptr;
    QPushButton* stepNextBtn_ = nullptr;
    QCheckBox* notchOnPtChk_ = nullptr;
    QCheckBox* skipDartChk_ = nullptr;
    QCheckBox* skipPleatChk_ = nullptr;

    QRadioButton* ccwRadio_ = nullptr;
    QRadioButton* cwRadio_ = nullptr;

    QCheckBox* supportChk_ = nullptr;
    QComboBox* notchTypeCombo_ = nullptr;
    QComboBox* notchCmdCombo_ = nullptr;

    QPushButton* notchBothBtn_ = nullptr;
    QPushButton* notchStatBtn_ = nullptr;
    QPushButton* notchMoveBtn_ = nullptr;

    QDoubleSpinBox* ratioMoveSpin_ = nullptr;
    QDoubleSpinBox* ratioStatSpin_ = nullptr;
    QDoubleSpinBox* distMoveSpin_ = nullptr;
    QDoubleSpinBox* distStatSpin_ = nullptr;

    QLineEdit* movePrevEdit_ = nullptr;
    QLineEdit* moveNextEdit_ = nullptr;
    QLineEdit* statPrevEdit_ = nullptr;
    QLineEdit* statNextEdit_ = nullptr;

    QPushButton* reconnectBtn_ = nullptr;
    QPushButton* applyBtn_ = nullptr;
    QPushButton* closeBtn_ = nullptr;
};

} // namespace pds::ui
