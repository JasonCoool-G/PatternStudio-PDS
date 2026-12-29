#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include "pds_history/history_manager.hpp"
#include "pds_tools/tool_manager.hpp"
#include <QString>
#include <QWidget>
#include <vector>

class QComboBox;
class QHBoxLayout;
class QLabel;
class QScrollArea;
class QToolButton;

namespace pds::ui {

class PieceThumbCard;

// Top horizontal vector thumbnail strip (Optitex Piece Window modernized, shortcut '1').
// Shows live QPainter vector preview (net + seam + grainline + internals + fabric swatch strip),
// workspace/library status badges, single-click selection, double-click bring-to-workspace & focus,
// horizontal wheel/drag scroll, and right-click 6-action "Update Piece" library context menu.
class PDS_UI_API PieceBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit PieceBarWidget(pds::history::HistoryManager& history,
                            pds::tools::ToolManager& tools,
                            QWidget* parent = nullptr);

    void refresh();
    void syncSelection();
    void setDarkTheme(bool dark);
    bool isDarkTheme() const { return dark_; }
    int visibleCardCount() const { return static_cast<int>(cards_.size()); }

signals:
    void pieceSelected(pds::geo::EntityId pieceId, bool multiSelect);
    void pieceActivated(pds::geo::EntityId pieceId);
    void libraryActionRequested(const QString& actionId, pds::geo::EntityId pieceId);
    void actionTriggered(const QString& actionId);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void rebuildCards();
    void showCardContextMenu(pds::geo::EntityId pieceId, bool isLibraryOnly, const QPoint& globalPos);
    void applyThemeStyle();

    pds::history::HistoryManager& history_;
    pds::tools::ToolManager& tools_;
    bool dark_ = true;
    int filterMode_ = 0; // 0=全部, 1=仅工作区, 2=仅纸样库
    bool draggingScroll_ = false;
    int dragStartX_ = 0;
    int dragStartScrollVal_ = 0;

    QWidget* headerRail_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* countLabel_ = nullptr;
    QComboBox* filterCombo_ = nullptr;
    QToolButton* bringAllBtn_ = nullptr;

    QScrollArea* scrollArea_ = nullptr;
    QWidget* stripHost_ = nullptr;
    QHBoxLayout* stripLayout_ = nullptr;
    QLabel* emptyHintLabel_ = nullptr;
    std::vector<PieceThumbCard*> cards_;
};

} // namespace pds::ui
