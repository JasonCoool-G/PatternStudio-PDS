#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_tools/tool_ids.hpp"
#include "pds_tools/tool_manager.hpp"
#include <QHash>
#include <QList>
#include <QString>
#include <QTimer>
#include <QToolButton>
#include <QWidget>
#include <vector>

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QVBoxLayout;

namespace pds::ui {

// ============================================================================
// FlyoutToolButton — Tool button with bottom-right flyout corner & popup group
// ============================================================================
struct FlyoutToolItem {
    QString label;
    QString iconId;
    QString helpId;
    QString shortcut;
    int toolId = -1;       // >= 0 maps to pds::tools::ToolId; -1 triggers actionId
    QString actionId;
};

class PDS_UI_API FlyoutToolButton : public QToolButton {
    Q_OBJECT
public:
    explicit FlyoutToolButton(const std::vector<FlyoutToolItem>& items,
                              bool darkTheme = true,
                              QWidget* parent = nullptr);

    const std::vector<FlyoutToolItem>& items() const { return items_; }
    int activeIndex() const { return activeIdx_; }
    void setActiveIndex(int idx);
    bool selectToolIfPresent(int toolId);
    bool matchesSearch(const QString& query) const;
    void setDarkTheme(bool dark);
    void showFlyoutPopup();

signals:
    void toolSelected(pds::tools::ToolId id);
    void actionTriggered(const QString& actionId);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void applyActiveItemVisuals();
    void triggerActiveItem();

    std::vector<FlyoutToolItem> items_;
    int activeIdx_ = 0;
    bool dark_ = true;
    bool longPressTriggered_ = false;
    QTimer holdTimer_;
    QFrame* popup_ = nullptr;
};

// ============================================================================
// 1. ClassicToolboxDock (Shortcut '3') — 12-Category Accordion + Flyouts + Search
// ============================================================================
class PDS_UI_API ClassicToolboxDock : public QWidget {
    Q_OBJECT
public:
    explicit ClassicToolboxDock(QWidget* parent = nullptr);

    void setActiveTool(pds::tools::ToolId id);
    void setDarkTheme(bool dark);
    int categoryCount() const { return static_cast<int>(sections_.size()); }
    QStringList categoryTitles() const;
    void setCategoriesExpanded(const QList<int>& expandedIndices);

signals:
    void toolSelected(pds::tools::ToolId id);
    void actionTriggered(const QString& actionId);

private:
    struct Section {
        QString title;
        QToolButton* header = nullptr;
        QWidget* body = nullptr;
        std::vector<FlyoutToolButton*> buttons;
        bool userExpanded = false;
    };

    void addCategory(const QString& title, const QString& helpId, bool expandedByDefault,
                     const std::vector<std::vector<FlyoutToolItem>>& groups,
                     QVBoxLayout* parentLayout);
    void applyFilter(const QString& query);
    void applyThemeStyle();

    bool dark_ = true;
    QLineEdit* searchEdit_ = nullptr;
    QToolButton* expandAllBtn_ = nullptr;
    QToolButton* collapseAllBtn_ = nullptr;
    std::vector<Section> sections_;
    std::vector<FlyoutToolButton*> allButtons_;
};

// ============================================================================
// 2. ViewSelectionPanel (Shortcut 'F10') — Dual-Column Visible / Selectable Matrix
// ============================================================================
struct ViewVisibilityFlags {
    bool showBoundary = true;
    bool showSeam = true;
    bool showInternals = true;
    bool showNotches = true;
    bool showDrills = true;
    bool showDarts = true;
    bool showPleats = true;
    bool showGrainline = true;
    bool showTexts = true;
    bool showTrackLines = true;
    bool showConstraints = true;
    bool showPointNumbers = false;
    bool showSegmentLengths = false;
    bool showGuidelines = true;
    bool showGrid = true;
};

class PDS_UI_API ViewSelectionPanel : public QWidget {
    Q_OBJECT
public:
    explicit ViewSelectionPanel(pds::tools::ToolManager& tools, QWidget* parent = nullptr);

    const ViewVisibilityFlags& visibilityFlags() const { return flags_; }
    void setVisibilityFlags(const ViewVisibilityFlags& flags);
    void syncFromToolsFilter();
    void setDarkTheme(bool dark);

signals:
    void visibilityChanged(const ViewVisibilityFlags& flags);
    void filterChanged();

private:
    struct RowBinding {
        QString key;
        QCheckBox* visCheck = nullptr;
        QCheckBox* selCheck = nullptr;
        uint32_t filterMask = 0;
        bool ViewVisibilityFlags::* visMember = nullptr;
    };

    void addMatrixRow(int rowIdx, const QString& label, const QString& helpId,
                      bool ViewVisibilityFlags::* visMember, uint32_t filterMask);
    void applyPreset(int presetId);
    void applyThemeStyle();

    pds::tools::ToolManager& tools_;
    ViewVisibilityFlags flags_;
    bool dark_ = true;
    bool updating_ = false;
    QTableWidget* table_ = nullptr;
    std::vector<RowBinding> rows_;
};

// ============================================================================
// 3. CompareLengthPanel (Shortcut '5') — Multi-Segment (+) / (-) Comparison
// ============================================================================
class PDS_UI_API CompareLengthPanel : public QWidget {
    Q_OBJECT
public:
    explicit CompareLengthPanel(pds::history::HistoryManager& history,
                                pds::tools::ToolManager& tools,
                                QWidget* parent = nullptr);

    void refresh();
    void setDarkTheme(bool dark);

signals:
    void documentModified();
    void highlightSegmentsRequested(const std::vector<pds::geo::SegmentTarget>& targets);

private:
    pds::geo::CompareLengthGroup* currentGroupMutable(pds::geo::PatternDocument& doc);
    void addCurrentSelectionToGroup(bool isPlus);
    void createNewGroup();
    void deleteCurrentGroup();
    void clearCurrentGroup();
    void removeSegmentFromActive(bool isPlus, int listIndex);
    void refreshDetailLists();
    void applyThemeStyle();

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;
    bool dark_ = true;
    bool updating_ = false;
    pds::geo::EntityId activeGroupId_ = pds::geo::kInvalidId;

    QComboBox* groupCombo_ = nullptr;
    QCheckBox* useSewCheck_ = nullptr;
    QToolButton* addPlusBtn_ = nullptr;
    QToolButton* addMinusBtn_ = nullptr;
    QToolButton* newGroupBtn_ = nullptr;
    QToolButton* delGroupBtn_ = nullptr;
    QToolButton* clearBtn_ = nullptr;
    QTableWidget* summaryTable_ = nullptr;
    QListWidget* plusList_ = nullptr;
    QListWidget* minusList_ = nullptr;
};

// ============================================================================
// 4. PomTablePanel — Single-Size POM Measurement Spec Sheet
// ============================================================================
class PDS_UI_API PomTablePanel : public QWidget {
    Q_OBJECT
public:
    explicit PomTablePanel(pds::history::HistoryManager& history,
                           pds::tools::ToolManager& tools,
                           QWidget* parent = nullptr);

    void refresh();
    void setDarkTheme(bool dark);

signals:
    void documentModified();
    void exportCsvRequested();
    void exportPdfRequested();

private:
    void addPomFromSelection(pds::geo::PomKind kind);
    void recomputeAll();
    void deleteSelectedPom();
    void onCellChanged(int row, int col);
    void applyThemeStyle();

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;
    bool dark_ = true;
    bool updating_ = false;

    QLabel* statsLabel_ = nullptr;
    QTableWidget* table_ = nullptr;
};

// ============================================================================
// 5. PieceSummaryTablePanel (Shortcut '6') — Full-Style Editable BOM Table
// ============================================================================
class PDS_UI_API PieceSummaryTablePanel : public QWidget {
    Q_OBJECT
public:
    explicit PieceSummaryTablePanel(pds::history::HistoryManager& history,
                                    pds::tools::ToolManager& tools,
                                    QWidget* parent = nullptr);

    void refresh();
    void syncSelection();
    void setDarkTheme(bool dark);

signals:
    void documentModified();
    void pieceSelected(pds::geo::EntityId pieceId);
    void focusPieceRequested(pds::geo::EntityId pieceId);
    void exportBomCsvRequested();

private:
    void onCellChanged(int row, int col);
    void runNameAudit();
    void applyThemeStyle();

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;
    bool dark_ = true;
    bool updating_ = false;

    QLabel* summaryLabel_ = nullptr;
    QLabel* auditBadge_ = nullptr;
    QTableWidget* table_ = nullptr;
};

// ============================================================================
// 6. ConstraintManagerPanel — M05 Cross-Piece Equal Segment & Point Constraints
// ============================================================================
class PDS_UI_API ConstraintManagerPanel : public QWidget {
    Q_OBJECT
public:
    explicit ConstraintManagerPanel(pds::history::HistoryManager& history,
                                    pds::tools::ToolManager& tools,
                                    QWidget* parent = nullptr);

    void refresh();
    void setDarkTheme(bool dark);

signals:
    void documentModified();
    void toolSelected(pds::tools::ToolId id);
    void constraintsSolved(bool converged, double maxResidualMm);

private:
    void solveAllNow();
    void deleteSelectedConstraint();
    void applyThemeStyle();

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;
    bool dark_ = true;
    bool updating_ = false;

    QLabel* statusBadge_ = nullptr;
    QTableWidget* table_ = nullptr;
};

} // namespace pds::ui
