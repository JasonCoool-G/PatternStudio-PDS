#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_tools/tool_manager.hpp"
#include "pds_tools/tool_ids.hpp"
#include <QDialog>
#include <QHash>
#include <QWidget>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace pds::ui {

class CatiaTreeWidget;

class PDS_UI_API PieceListPanel : public QWidget {
    Q_OBJECT
public:
    explicit PieceListPanel(pds::history::HistoryManager& history,
                            pds::tools::ToolManager& tools,
                            QWidget* parent = nullptr);

    void refresh();
    void syncSelectionFromTools();
    void setCollapsed(bool collapsed, bool animate = true);
    bool isCollapsed() const { return collapsed_; }
    void setDarkTheme(bool dark);
    void adjustOverlayGeometry();
    QTreeWidget* treeWidget() const;
    QListWidget* listWidget() const { return nullptr; }

signals:
    void documentModified();
    void pieceSelected(pds::geo::EntityId pieceId);
    void internalSelected(pds::geo::EntityId pieceId, pds::geo::EntityId internalId);
    void fabricColorChangeRequested(const std::string& fabricType);
    void focusPieceRequested(pds::geo::EntityId pieceId);
    void collapsedChanged(bool collapsed);

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void populateTree();
    void showTreeContextMenu(const QPoint& pos);
    void editPiecePropertiesDialog(pds::geo::EntityId pieceId);
    void renamePiecePrompt(pds::geo::EntityId pieceId);
    void duplicatePieceById(pds::geo::EntityId pieceId);
    void deletePieceById(pds::geo::EntityId pieceId);
    void setPieceVisibility(pds::geo::EntityId pieceId, bool visible);
    void setPieceLocked(pds::geo::EntityId pieceId, bool locked);
    void isolatePiece(pds::geo::EntityId pieceId);
    void setFabricVisibility(const std::string& fabricType, bool visible);
    void setAllPiecesVisibility(bool visible);
    void renameStylePrompt();
    void loadSelectedPieceProps();
    void applySelectedPieceProps();
    void updateColorSwatchBtn();
    void applyOverlayStyle();
    int computeExpandedContentHeight() const;

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;
    bool updating_ = false;
    bool collapsed_ = false;
    bool dark_ = true;

    QToolButton* toggleBtn_ = nullptr;
    QComboBox* fabricFilterCombo_ = nullptr;
    QToolButton* propsBtn_ = nullptr;
    QLabel* countBadge_ = nullptr;
    QWidget* contentWrap_ = nullptr;
    CatiaTreeWidget* tree_ = nullptr;
    QFrame* propCard_ = nullptr;

    QComboBox* editFabric_ = nullptr;
    QPushButton* colorBtn_ = nullptr;
    QSpinBox* editQty_ = nullptr;
    QCheckBox* editPair_ = nullptr;
    QComboBox* editGrain_ = nullptr;
    QCheckBox* editVisible_ = nullptr;
    QCheckBox* editLocked_ = nullptr;
    pds::geo::EntityId editingPieceId_ = pds::geo::kInvalidId;
};

class PDS_UI_API InspectorHistoryPanel : public QWidget {
    Q_OBJECT
public:
    explicit InspectorHistoryPanel(pds::history::HistoryManager& history,
                                   pds::tools::ToolManager& tools,
                                   QWidget* parent = nullptr);

    void refresh();
    void setOriginalDiffChecked(bool on);
    void setCurrentTab(int idx);

signals:
    void historyJumped();
    void originalDiffToggled(bool on);
    void toolParamsChanged();

private:
    QWidget* buildInspectorTab();
    QWidget* buildHistoryTab();

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;
    bool updating_ = false;

    QTabWidget* tabs_ = nullptr;

    // Inspector labels
    QLabel* docStatsLabel_ = nullptr;
    QLabel* selStatsLabel_ = nullptr;
    QDoubleSpinBox* seamSpin_ = nullptr;
    QComboBox* notchTypeCombo_ = nullptr;
    QDoubleSpinBox* notchDepthSpin_ = nullptr;
    QDoubleSpinBox* notchWidthSpin_ = nullptr;
    QDoubleSpinBox* filletSpin_ = nullptr;
    QDoubleSpinBox* parallelSpin_ = nullptr;
    QDoubleSpinBox* dartWSpin_ = nullptr;
    QDoubleSpinBox* dartDSpin_ = nullptr;
    QDoubleSpinBox* drillRSpin_ = nullptr;

    // History tab
    QCheckBox* diffCheck_ = nullptr;
    QLabel* maxDevBadge_ = nullptr;
    QLabel* branchInfoLabel_ = nullptr;
    QListWidget* historyList_ = nullptr;
};

class PDS_UI_API ToolboxAccordionWidget : public QWidget {
    Q_OBJECT
public:
    explicit ToolboxAccordionWidget(QWidget* parent = nullptr);

    void setActiveTool(pds::tools::ToolId id);
    int categoryCount() const { return static_cast<int>(headers_.size()); }
    QStringList categoryTitles() const;
    void setCategoriesExpanded(const QList<int>& expandedIndices);

signals:
    void toolSelected(pds::tools::ToolId id);
    void actionTriggered(const QString& actionId);

private:
    struct ItemDef {
        QString label;
        QString icon;
        QString helpId;
        QString actionId; // used if toolId < 0
        int toolId;       // >= 0 for ToolId enum, -1 for actionId
    };
    void addCategory(const QString& title, const QString& helpId, bool expandedByDefault,
                     const std::vector<ItemDef>& items,
                     QVBoxLayout* parentLayout);

    QHash<int, QToolButton*> toolButtons_;
    std::vector<QToolButton*> headers_;
    std::vector<QWidget*> contents_;
    QStringList titles_;
};

class PDS_UI_API FilterStatusBar : public QWidget {
    Q_OBJECT
public:
    explicit FilterStatusBar(pds::tools::ToolManager& tools, QWidget* parent = nullptr);

    void syncFromFilter();
    void setCursorCoords(double xMm, double yMm);
    void setToolHint(const QString& hint);
    void setSelectionCount(size_t count);
    void setFrameMs(double ms);
    void setCutLinePrimaryMode(bool cutPrimary);
    void setSpaceState(bool viewingHidden, size_t visibleCount, size_t hiddenCount);

signals:
    void filterChanged();
    void seamModeToggleRequested();
    void spaceSwapRequested();
    void spaceManagerRequested();

private:
    pds::tools::ToolManager& tools_;
    std::vector<std::pair<pds::geo::FilterFlag, QToolButton*>> filterButtons_;
    QToolButton* spaceSwapBtn_ = nullptr;
    QToolButton* spaceMgrBtn_ = nullptr;
    QLabel* hintLabel_ = nullptr;
    QLabel* selBadge_ = nullptr;
    QLabel* coordsLabel_ = nullptr;
    QLabel* frameBadge_ = nullptr;
    QToolButton* seamModeBadge_ = nullptr;
};

class PDS_UI_API SpaceManagerDialog : public QDialog {
    Q_OBJECT
public:
    explicit SpaceManagerDialog(pds::history::HistoryManager& history,
                                pds::tools::ToolManager& tools,
                                QWidget* parent = nullptr);
    void refreshLists();

signals:
    void documentModified();
    void spaceSwitchRequested(bool hiddenSpace);
    void focusPieceRequested(pds::geo::EntityId pieceId);

private:
    void moveSelected(bool toHidden);
    void setAllVisibility(bool visible);

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;
    QPushButton* viewVisBtn_ = nullptr;
    QPushButton* viewHidBtn_ = nullptr;
    QLabel* visHeader_ = nullptr;
    QLabel* hidHeader_ = nullptr;
    QListWidget* visList_ = nullptr;
    QListWidget* hidList_ = nullptr;
};

} // namespace pds::ui
