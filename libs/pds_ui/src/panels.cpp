#include "pds_ui/panels.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/notch_dialog.hpp"
#include "pds_ui/ui_animations.hpp"
#include "pds_guide/rich_tooltip.hpp"
#include "pds_geo/geo_spatial.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace pds::ui {

using pds::geo::EntityId;
using pds::geo::FilterFlag;
using pds::geo::GrainConstraint;
using pds::geo::NotchType;
using pds::guide::RichTooltipManager;
using pds::tools::FilterPreset;

// Subtle halo text delegate so transparent floating CATIA tree text reads effortlessly over CAD lines
class CatiaTreeItemDelegate : public QStyledItemDelegate {
public:
    explicit CatiaTreeItemDelegate(bool* darkFlag, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), darkFlag_(darkFlag) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        const bool dark = darkFlag_ ? *darkFlag_ : true;
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        const bool selected = opt.state & QStyle::State_Selected;
        const bool hovered = opt.state & QStyle::State_MouseOver;

        const QRect r = opt.rect.adjusted(0, 1, -2, -1);
        if (selected) {
            painter->setPen(QPen(dark ? QColor(58, 160, 255, 200) : QColor(15, 108, 189, 200), 1.0));
            painter->setBrush(dark ? QColor(30, 58, 95, 210) : QColor(207, 228, 247, 220));
            painter->drawRoundedRect(r, 3.0, 3.0);
        } else if (hovered) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(dark ? QColor(46, 54, 67, 175) : QColor(232, 241, 250, 195));
            painter->drawRoundedRect(r, 3.0, 3.0);
        }

        // Paint checkbox if item is checkable
        QRect textRect = r;
        int xCur = r.left() + 2;
        if (opt.features & QStyleOptionViewItem::HasCheckIndicator) {
            const QRect cbRect(xCur, r.center().y() - 6, 12, 12);
            const bool checked = (opt.checkState == Qt::Checked);
            painter->setPen(QPen(dark ? QColor("#6FA8DC") : QColor("#4B5563"), 1.0));
            painter->setBrush(checked
                ? (dark ? QColor("#1E5A94") : QColor("#0F6CBD"))
                : (dark ? QColor(27, 32, 40, 180) : QColor(255, 255, 255, 210)));
            painter->drawRoundedRect(cbRect, 2.0, 2.0);
            if (checked) {
                painter->setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawLine(QPointF(cbRect.left() + 2.5, cbRect.top() + 6.0),
                                  QPointF(cbRect.left() + 5.0, cbRect.top() + 8.8));
                painter->drawLine(QPointF(cbRect.left() + 5.0, cbRect.top() + 8.8),
                                  QPointF(cbRect.left() + 9.5, cbRect.top() + 3.2));
            }
            xCur += 16;
        }

        // Paint icon if present
        if (!opt.icon.isNull()) {
            const QRect icRect(xCur, r.center().y() - 7, 14, 14);
            opt.icon.paint(painter, icRect);
            xCur += 18;
        }

        textRect.setLeft(xCur);
        const QString txt = opt.text;
        QFont f = opt.font;
        if (index.data(Qt::UserRole).toInt() == 0) f.setWeight(QFont::DemiBold);
        painter->setFont(f);

        // Soft backing halo for ultra-crisp legibility directly over transparent canvas
        const QColor haloCol = dark ? QColor(18, 22, 28, 195) : QColor(255, 255, 255, 215);
        const QColor fgCol = selected
            ? (dark ? QColor("#FFFFFF") : QColor("#0A4D86"))
            : (dark ? QColor("#EBF1F8") : QColor("#1B1A19"));
        const QString elided = painter->fontMetrics().elidedText(txt, Qt::ElideRight, std::max(10, textRect.width()));
        if (!selected) {
            painter->setPen(haloCol);
            painter->drawText(textRect.translated(1, 1), Qt::AlignVCenter | Qt::AlignLeft, elided);
        }
        painter->setPen(fgCol);
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QSize s = QStyledItemDelegate::sizeHint(option, index);
        s.setHeight(std::max(21, s.height()));
        return s;
    }

private:
    bool* darkFlag_ = nullptr;
};

// Transparent CATIA-style specification tree with thin orthogonal branch lines and [+]/[-] boxes
class CatiaTreeWidget : public QTreeWidget {
public:
    explicit CatiaTreeWidget(QWidget* parent = nullptr) : QTreeWidget(parent) {
        setHeaderHidden(true);
        setIndentation(15);
        setAnimated(true);
        setFrameShape(QFrame::NoFrame);
        setRootIsDecorated(true);
        setUniformRowHeights(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setAutoFillBackground(false);
        setAttribute(Qt::WA_NoSystemBackground, true);
        viewport()->setAutoFillBackground(false);
        viewport()->setAttribute(Qt::WA_NoSystemBackground, true);
        setItemDelegate(new CatiaTreeItemDelegate(&dark_, this));
    }

    void setDarkTheme(bool dark) {
        dark_ = dark;
        viewport()->update();
    }

    int countVisibleItems(QTreeWidgetItem* parentItem = nullptr) const {
        int total = 0;
        const int n = parentItem ? parentItem->childCount() : topLevelItemCount();
        for (int i = 0; i < n; ++i) {
            QTreeWidgetItem* it = parentItem ? parentItem->child(i) : topLevelItem(i);
            if (!it || it->isHidden()) continue;
            ++total;
            if (it->isExpanded() && it->childCount() > 0) {
                total += countVisibleItems(it);
            }
        }
        return total;
    }

protected:
    void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override {
        if (!index.isValid()) return;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);

        const QColor lineCol = dark_ ? QColor(111, 168, 220, 175) : QColor(75, 85, 99, 175);
        const QColor boxBg   = dark_ ? QColor(24, 30, 38, 215) : QColor(255, 255, 255, 225);
        const QColor glyphCol = dark_ ? QColor("#DCE8F5") : QColor("#1F2937");
        const int ind = indentation();
        const int midY = rect.center().y();

        // Draw ancestor vertical continuation lines
        QModelIndex anc = index.parent();
        int levelRight = rect.right();
        while (anc.isValid()) {
            const int colX = levelRight - ind / 2;
            const bool isLast = !indexSiblingAfter(anc);
            if (anc == index.parent()) {
                // Draw connector to current item
                const bool selfIsLast = !indexSiblingAfter(index);
                painter->setPen(QPen(lineCol, 1.0));
                painter->drawLine(colX, rect.top(), colX, selfIsLast ? midY : rect.bottom());
                painter->drawLine(colX, midY, rect.right() - 2, midY);
            } else if (!isLast) {
                painter->setPen(QPen(lineCol, 1.0));
                painter->drawLine(colX, rect.top(), colX, rect.bottom());
            }
            levelRight -= ind;
            anc = anc.parent();
        }

        // Draw compact CATIA [+]/[-] toggle box for items with children
        const bool hasKids = model() && model()->hasChildren(index);
        if (hasKids) {
            const int cx = rect.right() - ind / 2;
            const QRect box(cx - 4, midY - 4, 9, 9);
            painter->fillRect(box, boxBg);
            painter->setPen(QPen(lineCol, 1.0));
            painter->drawRect(box);
            painter->setPen(QPen(glyphCol, 1.0));
            painter->drawLine(box.left() + 2, midY, box.right() - 2, midY);
            if (!isExpanded(index)) {
                painter->drawLine(cx, box.top() + 2, cx, box.bottom() - 2);
            }
        }
        painter->restore();
    }

private:
    static bool indexSiblingAfter(const QModelIndex& idx) {
        if (!idx.isValid() || !idx.model()) return false;
        const int nextRow = idx.row() + 1;
        return nextRow < idx.model()->rowCount(idx.parent());
    }

    bool dark_ = true;
};

// ============================================================
// PieceListPanel (CATIA-style Transparent Floating Specification Tree Overlay)
// ============================================================
PieceListPanel::PieceListPanel(pds::history::HistoryManager& history,
                               pds::tools::ToolManager& tools,
                               QWidget* parent)
    : QWidget(parent), history_(history), tools_(tools) {
    setObjectName("CatiaSpecTreeOverlay");
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    setFixedWidth(284);

    if (parent) {
        parent->installEventFilter(this);
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(4);

    // Minimal translucent floating top row: [结构树 F3] [全部面料▾] [属性]
    auto* topRow = new QHBoxLayout();
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(4);

    toggleBtn_ = new QToolButton(this);
    toggleBtn_->setText(QStringLiteral("▾ 结构树 F3"));
    toggleBtn_->setProperty("specPill", true);
    toggleBtn_->setCheckable(true);
    toggleBtn_->setChecked(true);
    toggleBtn_->setFixedHeight(24);
    RichTooltipManager::instance().attach(toggleBtn_, "toggle_spec_tree");
    connect(toggleBtn_, &QToolButton::clicked, this, [this](bool checked) {
        setCollapsed(!checked, true);
    });
    topRow->addWidget(toggleBtn_);

    fabricFilterCombo_ = new QComboBox(this);
    fabricFilterCombo_->addItem(QStringLiteral("全部面料"));
    fabricFilterCombo_->setFixedHeight(24);
    fabricFilterCombo_->setMinimumWidth(78);
    RichTooltipManager::instance().attach(fabricFilterCombo_, "piece_filter_fabric");
    connect(fabricFilterCombo_, &QComboBox::currentIndexChanged, this, [this]() {
        if (!updating_) populateTree();
    });
    topRow->addWidget(fabricFilterCombo_, 1);

    propsBtn_ = new QToolButton(this);
    propsBtn_->setText(QStringLiteral("属性"));
    propsBtn_->setProperty("specPill", true);
    propsBtn_->setCheckable(true);
    propsBtn_->setChecked(false);
    propsBtn_->setFixedHeight(24);
    RichTooltipManager::instance().attach(propsBtn_, "spec_tree_props");
    topRow->addWidget(propsBtn_);

    countBadge_ = new QLabel(QStringLiteral("0 片"), this);
    countBadge_->hide(); // compact info integrated in tree root node
    root->addLayout(topRow);

    // Transparent content wrapper (animated maxHeight for smooth collapse/expand)
    contentWrap_ = new QWidget(this);
    contentWrap_->setAttribute(Qt::WA_NoSystemBackground, true);
    contentWrap_->setAttribute(Qt::WA_TranslucentBackground, true);
    contentWrap_->setAutoFillBackground(false);
    contentWrap_->setStyleSheet("background: transparent;");
    auto* cvl = new QVBoxLayout(contentWrap_);
    cvl->setContentsMargins(0, 0, 0, 0);
    cvl->setSpacing(4);

    tree_ = new CatiaTreeWidget(contentWrap_);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    RichTooltipManager::instance().attach(tree_, "piece_tree");
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, &PieceListPanel::showTreeContextMenu);

    connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int) {
        if (updating_ || !item) return;
        const int kind = item->data(0, Qt::UserRole).toInt();
        const EntityId pid = item->data(0, Qt::UserRole + 1).toULongLong();
        const EntityId eid = item->data(0, Qt::UserRole + 2).toULongLong();
        if (kind == 2 && pid != pds::geo::kInvalidId) {
            tools_.selection().clear();
            tools_.selection().pieceIds.insert(pid);
            loadSelectedPieceProps();
            emit pieceSelected(pid);
        } else if (kind == 3 && pid != pds::geo::kInvalidId && eid != pds::geo::kInvalidId) {
            tools_.selection().clear();
            tools_.selection().internals.insert({pid, eid});
            editingPieceId_ = pid;
            loadSelectedPieceProps();
            emit internalSelected(pid, eid);
        }
    });

    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (updating_ || !item) return;
        const int kind = item->data(0, Qt::UserRole).toInt();
        if (kind == 1) {
            const std::string fab = item->data(0, Qt::UserRole + 3).toString().toStdString();
            emit fabricColorChangeRequested(fab);
        }
    });

    connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int col) {
        if (updating_ || col != 0 || !item) return;
        const int kind = item->data(0, Qt::UserRole).toInt();
        if (kind != 2) return;
        const EntityId pid = item->data(0, Qt::UserRole + 1).toULongLong();
        const bool vis = (item->checkState(0) == Qt::Checked);
        if (history_.executeMutation("piece_vis", vis ? "显示裁片" : "隐藏裁片", {pid},
                                     [pid, vis](pds::geo::PatternDocument& d) {
                                         auto* p = d.findPiece(pid);
                                         if (!p || p->visible == vis) return false;
                                         p->visible = vis;
                                         return true;
                                     })) {
            emit documentModified();
        }
    });

    connect(tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem*) { adjustOverlayGeometry(); });
    connect(tree_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem*) { adjustOverlayGeometry(); });
    cvl->addWidget(tree_, 1);

    // Quick-property card — HIDDEN by default for pure CATIA transparent workspace
    propCard_ = new QFrame(contentWrap_);
    propCard_->setObjectName("SpecTreePropsCard");
    propCard_->setVisible(false);
    auto* form = new QFormLayout(propCard_);
    form->setContentsMargins(8, 8, 8, 8);
    form->setSpacing(5);

    auto* fabRow = new QHBoxLayout();
    fabRow->setSpacing(4);
    editFabric_ = new QComboBox(propCard_);
    editFabric_->setEditable(true);
    editFabric_->addItems({QStringLiteral("主布"), QStringLiteral("里布"), QStringLiteral("粘合衬"), QStringLiteral("配料"), QStringLiteral("未分配")});
    RichTooltipManager::instance().attach(editFabric_, "piece_edit_fabric");
    fabRow->addWidget(editFabric_, 1);

    colorBtn_ = new QPushButton(QStringLiteral("颜色"), propCard_);
    colorBtn_->setFixedHeight(23);
    RichTooltipManager::instance().attach(colorBtn_, "fabric_color_mgr");
    connect(colorBtn_, &QPushButton::clicked, this, [this]() {
        const std::string fab = editFabric_->currentText().trimmed().toStdString();
        emit fabricColorChangeRequested(fab);
    });
    fabRow->addWidget(colorBtn_);
    form->addRow(QStringLiteral("面料:"), fabRow);

    editQty_ = new QSpinBox(propCard_);
    editQty_->setRange(1, 50);
    RichTooltipManager::instance().attach(editQty_, "piece_edit_qty");
    form->addRow(QStringLiteral("每套数量:"), editQty_);

    editGrain_ = new QComboBox(propCard_);
    editGrain_->addItem(QStringLiteral("单向顺毛 (0°)"), static_cast<int>(GrainConstraint::Lock0));
    editGrain_->addItem(QStringLiteral("双向可倒 (0°/180°)"), static_cast<int>(GrainConstraint::Allow0And180));
    editGrain_->addItem(QStringLiteral("任意90°旋转"), static_cast<int>(GrainConstraint::Allow90));
    RichTooltipManager::instance().attach(editGrain_, "piece_edit_grain");
    form->addRow(QStringLiteral("布纹约束:"), editGrain_);

    auto* flagsCol = new QVBoxLayout();
    flagsCol->setSpacing(3);
    editPair_ = new QCheckBox(QStringLiteral("左右成对镜像 (L/R)"), propCard_);
    RichTooltipManager::instance().attach(editPair_, "piece_edit_pair");
    flagsCol->addWidget(editPair_);

    auto* flagsRow = new QHBoxLayout();
    editVisible_ = new QCheckBox(QStringLiteral("可见"), propCard_);
    RichTooltipManager::instance().attach(editVisible_, "piece_edit_visible");
    editLocked_ = new QCheckBox(QStringLiteral("锁定"), propCard_);
    RichTooltipManager::instance().attach(editLocked_, "piece_edit_locked");
    flagsRow->addWidget(editVisible_);
    flagsRow->addWidget(editLocked_);
    flagsRow->addStretch(1);
    flagsCol->addLayout(flagsRow);
    form->addRow(flagsCol);

    connect(editFabric_, &QComboBox::currentTextChanged, this, [this]() { applySelectedPieceProps(); });
    connect(editQty_, qOverload<int>(&QSpinBox::valueChanged), this, [this]() { applySelectedPieceProps(); });
    connect(editGrain_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() { applySelectedPieceProps(); });
    connect(editPair_, &QCheckBox::toggled, this, [this]() { applySelectedPieceProps(); });
    connect(editVisible_, &QCheckBox::toggled, this, [this]() { applySelectedPieceProps(); });
    connect(editLocked_, &QCheckBox::toggled, this, [this]() { applySelectedPieceProps(); });

    connect(propsBtn_, &QToolButton::toggled, this, [this](bool on) {
        propCard_->setVisible(on);
        if (on && collapsed_) {
            setCollapsed(false, true);
        } else {
            adjustOverlayGeometry();
        }
    });

    cvl->addWidget(propCard_);
    root->addWidget(contentWrap_, 1);

    applyOverlayStyle();
    refresh();
}

QTreeWidget* PieceListPanel::treeWidget() const {
    return tree_;
}

void PieceListPanel::applyOverlayStyle() {
    if (!tree_) return;
    if (dark_) {
        tree_->setStyleSheet(
            "QTreeWidget { background: transparent; border: none; outline: none; color: #EBF1F8; }"
            "QTreeWidget::viewport { background: transparent; }"
            "QTreeWidget::item { padding: 1px 2px; background: transparent; }");
        fabricFilterCombo_->setStyleSheet(
            "QComboBox { background-color: rgba(28, 34, 43, 195); border: 1px solid rgba(111, 168, 220, 120); "
            "border-radius: 4px; color: #EBF1F8; font-size: 11px; padding: 1px 6px; min-height: 20px; }"
            "QComboBox:hover { border-color: #3AA0FF; }"
            "QComboBox::drop-down { border: none; width: 16px; }");
    } else {
        tree_->setStyleSheet(
            "QTreeWidget { background: transparent; border: none; outline: none; color: #1B1A19; }"
            "QTreeWidget::viewport { background: transparent; }"
            "QTreeWidget::item { padding: 1px 2px; background: transparent; }");
        fabricFilterCombo_->setStyleSheet(
            "QComboBox { background-color: rgba(255, 255, 255, 215); border: 1px solid #C8C6C4; "
            "border-radius: 4px; color: #1B1A19; font-size: 11px; padding: 1px 6px; min-height: 20px; }"
            "QComboBox:hover { border-color: #0F6CBD; }"
            "QComboBox::drop-down { border: none; width: 16px; }");
    }
    tree_->setDarkTheme(dark_);
}

void PieceListPanel::setDarkTheme(bool dark) {
    dark_ = dark;
    applyOverlayStyle();
    update();
}

int PieceListPanel::computeExpandedContentHeight() const {
    const int visRows = tree_ ? std::max(3, tree_->countVisibleItems()) : 4;
    int h = visRows * 21 + 8;
    if (propCard_ && propCard_->isVisible()) {
        h += propCard_->sizeHint().height() + 10;
    }
    const int maxParentH = parentWidget() ? std::max(120, parentWidget()->height() - 122) : 580;
    return std::clamp(h, 76, maxParentH);
}

void PieceListPanel::adjustOverlayGeometry() {
    if (!parentWidget()) return;
    move(12, 24);
    const int topH = 26;
    if (collapsed_) {
        setFixedHeight(topH);
    } else {
        const int ch = computeExpandedContentHeight();
        contentWrap_->setMaximumHeight(ch);
        setFixedHeight(std::min(parentWidget()->height() - 104, topH + 4 + ch));
    }
}

void PieceListPanel::setCollapsed(bool collapsed, bool animate) {
    if (collapsed_ == collapsed && contentWrap_->isVisible() == !collapsed) return;
    collapsed_ = collapsed;
    if (toggleBtn_) {
        toggleBtn_->blockSignals(true);
        toggleBtn_->setChecked(!collapsed_);
        toggleBtn_->setText(collapsed_ ? QStringLiteral("▸ 结构树 F3") : QStringLiteral("▾ 结构树 F3"));
        toggleBtn_->blockSignals(false);
    }
    if (fabricFilterCombo_) fabricFilterCombo_->setVisible(!collapsed_);
    if (propsBtn_) propsBtn_->setVisible(!collapsed_);

    const int topH = 26;
    if (animate) {
        const int fromH = contentWrap_->isVisible() ? contentWrap_->height() : 0;
        const int toH = collapsed_ ? 0 : computeExpandedContentHeight();
        if (!collapsed_) {
            contentWrap_->show();
            setFixedHeight(topH + 4 + toH);
        }
        UiAnimationManager::animateMaxHeight(contentWrap_, fromH, toH, 160, [this]() {
            if (collapsed_) contentWrap_->hide();
            adjustOverlayGeometry();
        });
    } else {
        contentWrap_->setVisible(!collapsed_);
        adjustOverlayGeometry();
    }
    emit collapsedChanged(collapsed_);
}

bool PieceListPanel::eventFilter(QObject* obj, QEvent* event) {
    if (obj == parentWidget() && event && event->type() == QEvent::Resize) {
        adjustOverlayGeometry();
    }
    return QWidget::eventFilter(obj, event);
}

void PieceListPanel::updateColorSwatchBtn() {
    if (!colorBtn_) return;
    const std::string fab = editFabric_->currentText().trimmed().toStdString();
    const QColor col = FabricColorPalette::resolve(history_.document(), fab);
    colorBtn_->setIcon(FabricColorPalette::makeSwatchIcon(col, 13));
}

void PieceListPanel::refresh() {
    updating_ = true;
    const QString prevFilter = fabricFilterCombo_->currentText();
    std::set<std::string> fabrics;
    for (const auto& pc : history_.document().pieces) {
        fabrics.insert(FabricColorPalette::isUnassigned(pc.fabricType) ? "未分配" : pc.fabricType);
    }
    fabricFilterCombo_->clear();
    fabricFilterCombo_->addItem(QStringLiteral("全部面料"));
    for (const auto& f : fabrics) {
        fabricFilterCombo_->addItem(QString::fromStdString(f));
    }
    int idx = fabricFilterCombo_->findText(prevFilter);
    fabricFilterCombo_->setCurrentIndex(idx >= 0 ? idx : 0);
    updating_ = false;
    populateTree();
    loadSelectedPieceProps();
    adjustOverlayGeometry();
}

void PieceListPanel::populateTree() {
    updating_ = true;
    tree_->clear();

    const QString filter = (fabricFilterCombo_->currentIndex() <= 0) ? QString() : fabricFilterCombo_->currentText();
    const auto& doc = history_.document();
    const auto& sel = tools_.selection();

    auto* rootItem = new QTreeWidgetItem(tree_);
    rootItem->setText(0, QStringLiteral("%1 (%2片)")
                             .arg(QString::fromStdString(doc.styleName))
                             .arg(doc.pieces.size()));
    rootItem->setData(0, Qt::UserRole, 0);
    rootItem->setIcon(0, FluentTheme::makeSvgIcon("layers", "#3AA0FF", 14));
    rootItem->setExpanded(true);

    // Group pieces by fabric (unassigned grouped clearly under 未分配面料)
    std::map<std::string, std::vector<const pds::geo::Piece*>> groups;
    int shown = 0;
    for (const auto& pc : doc.pieces) {
        const std::string key = FabricColorPalette::isUnassigned(pc.fabricType) ? "未分配" : pc.fabricType;
        if (!filter.isEmpty() && QString::fromStdString(key) != filter) continue;
        groups[key].push_back(&pc);
        ++shown;
    }

    for (const auto& [fab, pcs] : groups) {
        const QColor fabCol = FabricColorPalette::resolve(doc, fab);
        auto* fabItem = new QTreeWidgetItem(rootItem);
        const QString fabTitle = FabricColorPalette::isUnassigned(fab)
            ? QStringLiteral("未分配 (%1片 · 灰白)").arg(pcs.size())
            : QStringLiteral("%1 (%2片)").arg(QString::fromStdString(fab)).arg(pcs.size());
        fabItem->setText(0, fabTitle);
        fabItem->setData(0, Qt::UserRole, 1);
        fabItem->setData(0, Qt::UserRole + 3, QString::fromStdString(fab));
        fabItem->setIcon(0, FabricColorPalette::makeSwatchIcon(fabCol, 13));
        fabItem->setExpanded(true);

        for (const auto* pc : pcs) {
            auto* pcItem = new QTreeWidgetItem(fabItem);
            const QString modeTag = pc->isCutLinePrimary ? QStringLiteral("裁剪线") : QStringLiteral("SEW");
            const QString visTag = pc->visible ? QString() : QStringLiteral(" · 隐藏");
            const QString lockTag = pc->locked ? QStringLiteral(" · 锁") : QString();
            pcItem->setText(0, QString("%1 ×%2%3 · %4%5%6")
                                   .arg(QString::fromStdString(pc->name))
                                   .arg(pc->quantityPerSet)
                                   .arg(pc->isPairMirrored ? QStringLiteral(" L/R") : QString())
                                   .arg(modeTag, visTag, lockTag));
            pcItem->setFlags(pcItem->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
            pcItem->setCheckState(0, pc->visible ? Qt::Checked : Qt::Unchecked);
            pcItem->setData(0, Qt::UserRole, 2);
            pcItem->setData(0, Qt::UserRole + 1, static_cast<qulonglong>(pc->id));
            pcItem->setSelected(sel.pieceIds.count(pc->id) > 0);

            auto* ptsNode = new QTreeWidgetItem(pcItem);
            ptsNode->setText(0, QStringLiteral("轮廓点 (%1)").arg(pc->boundary.size()));
            ptsNode->setData(0, Qt::UserRole, 4);

            int closedCount = 0, openCount = 0;
            for (const auto& in : pc->internals) {
                if (in.closed) ++closedCount; else ++openCount;
            }
            if (closedCount > 0) {
                auto* closedGrp = new QTreeWidgetItem(pcItem);
                closedGrp->setText(0, QStringLiteral("内部闭合 (%1)").arg(closedCount));
                closedGrp->setExpanded(true);
                for (const auto& in : pc->internals) {
                    if (!in.closed) continue;
                    auto* inIt = new QTreeWidgetItem(closedGrp);
                    const QString st = in.seamVisible
                        ? (in.isCutLinePrimary ? QStringLiteral(" · 内缝") : QStringLiteral(" · 外缝"))
                        : QStringLiteral(" · 无缝份");
                    inIt->setText(0, QString("%1%2").arg(QString::fromStdString(in.name.empty() ? "闭合内部" : in.name), st));
                    inIt->setData(0, Qt::UserRole, 3);
                    inIt->setData(0, Qt::UserRole + 1, static_cast<qulonglong>(pc->id));
                    inIt->setData(0, Qt::UserRole + 2, static_cast<qulonglong>(in.id));
                    inIt->setSelected(sel.internals.count({pc->id, in.id}) > 0);
                }
            }
            if (openCount > 0) {
                auto* openGrp = new QTreeWidgetItem(pcItem);
                openGrp->setText(0, QStringLiteral("内部线段 (%1)").arg(openCount));
                for (const auto& in : pc->internals) {
                    if (in.closed) continue;
                    auto* inIt = new QTreeWidgetItem(openGrp);
                    inIt->setText(0, QString::fromStdString(in.name.empty() ? "内部线" : in.name));
                    inIt->setData(0, Qt::UserRole, 3);
                    inIt->setData(0, Qt::UserRole + 1, static_cast<qulonglong>(pc->id));
                    inIt->setData(0, Qt::UserRole + 2, static_cast<qulonglong>(in.id));
                    inIt->setSelected(sel.internals.count({pc->id, in.id}) > 0);
                }
            }
            if (!pc->notches.empty() || !pc->drillHoles.empty()) {
                auto* techNode = new QTreeWidgetItem(pcItem);
                techNode->setText(0, QStringLiteral("刀口 %1 / 钻孔 %2")
                                         .arg(pc->notches.size()).arg(pc->drillHoles.size()));
            }
        }
    }

    countBadge_->setText(QStringLiteral("%1/%2 片").arg(shown).arg(doc.pieces.size()));
    updating_ = false;
    adjustOverlayGeometry();
}

void PieceListPanel::syncSelectionFromTools() {
    updating_ = true;
    const auto& sel = tools_.selection();
    QTreeWidgetItemIterator it(tree_);
    while (*it) {
        const int kind = (*it)->data(0, Qt::UserRole).toInt();
        const EntityId pid = (*it)->data(0, Qt::UserRole + 1).toULongLong();
        const EntityId eid = (*it)->data(0, Qt::UserRole + 2).toULongLong();
        if (kind == 2) (*it)->setSelected(sel.pieceIds.count(pid) > 0);
        else if (kind == 3) (*it)->setSelected(sel.internals.count({pid, eid}) > 0);
        ++it;
    }
    updating_ = false;
    loadSelectedPieceProps();
}

void PieceListPanel::showTreeContextMenu(const QPoint& pos) {
    QTreeWidgetItem* item = tree_->itemAt(pos);
    QMenu menu(this);
    const QPoint globalPos = tree_->viewport()->mapToGlobal(pos);

    if (!item || item->data(0, Qt::UserRole).toInt() == 0) {
        auto* renameStyle = menu.addAction(QStringLiteral("重命名款式..."));
        menu.addSeparator();
        auto* showAll = menu.addAction(QStringLiteral("全部移回显示空间"));
        auto* hideAll = menu.addAction(QStringLiteral("全部移入隐藏空间"));
        QAction* chosen = menu.exec(globalPos);
        if (chosen == renameStyle) renameStylePrompt();
        else if (chosen == showAll) setAllPiecesVisibility(true);
        else if (chosen == hideAll) setAllPiecesVisibility(false);
        return;
    }

    const int kind = item->data(0, Qt::UserRole).toInt();
    if (kind == 1) {
        const std::string fab = item->data(0, Qt::UserRole + 3).toString().toStdString();
        auto* colAct = menu.addAction(QStringLiteral("自定义面料颜色..."));
        colAct->setEnabled(!FabricColorPalette::isUnassigned(fab));
        menu.addSeparator();
        auto* showFab = menu.addAction(QStringLiteral("显示该面料全部裁片"));
        auto* hideFab = menu.addAction(QStringLiteral("隐藏该面料全部裁片"));
        QAction* chosen = menu.exec(globalPos);
        if (chosen == colAct) emit fabricColorChangeRequested(fab);
        else if (chosen == showFab) setFabricVisibility(fab, true);
        else if (chosen == hideFab) setFabricVisibility(fab, false);
        return;
    }

    if (kind == 2) {
        const EntityId pid = item->data(0, Qt::UserRole + 1).toULongLong();
        const auto* pc = history_.document().findPiece(pid);
        if (!pc) return;
        tools_.selection().clear();
        tools_.selection().pieceIds.insert(pid);
        emit pieceSelected(pid);

        auto* editProps = menu.addAction(QStringLiteral("编辑裁片特性..."));
        auto* renameAct = menu.addAction(QStringLiteral("重命名裁片..."));
        auto* dupAct = menu.addAction(QStringLiteral("复制裁片"));
        menu.addSeparator();
        auto* visAct = menu.addAction(pc->visible
            ? QStringLiteral("隐藏裁片（移入隐藏空间）")
            : QStringLiteral("显示裁片（移回显示空间）"));
        auto* isoAct = menu.addAction(QStringLiteral("仅显示此裁片"));
        auto* lockAct = menu.addAction(pc->locked ? QStringLiteral("解锁裁片") : QStringLiteral("锁定裁片"));
        auto* focusAct = menu.addAction(QStringLiteral("居中显示此裁片"));
        menu.addSeparator();
        auto* delAct = menu.addAction(QStringLiteral("从样板中删除"));

        QAction* chosen = menu.exec(globalPos);
        if (chosen == editProps) editPiecePropertiesDialog(pid);
        else if (chosen == renameAct) renamePiecePrompt(pid);
        else if (chosen == dupAct) duplicatePieceById(pid);
        else if (chosen == visAct) setPieceVisibility(pid, !pc->visible);
        else if (chosen == isoAct) isolatePiece(pid);
        else if (chosen == lockAct) setPieceLocked(pid, !pc->locked);
        else if (chosen == focusAct) emit focusPieceRequested(pid);
        else if (chosen == delAct) deletePieceById(pid);
    }
}

void PieceListPanel::editPiecePropertiesDialog(EntityId pieceId) {
    const auto* pc = history_.document().findPiece(pieceId);
    if (!pc) return;

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("裁片特性 — %1").arg(QString::fromStdString(pc->name)));
    dlg.setWindowIcon(FluentTheme::makeSvgIcon("layers", "#3AA0FF", 18));
    dlg.setFixedWidth(360);

    auto* root = new QVBoxLayout(&dlg);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    auto* form = new QFormLayout();
    form->setSpacing(7);

    auto* nameEdit = new QLineEdit(QString::fromStdString(pc->name), &dlg);
    RichTooltipManager::instance().attach(nameEdit, "piece_props_dialog");
    form->addRow(QStringLiteral("裁片名称:"), nameEdit);

    auto* codeEdit = new QLineEdit(QString::fromStdString(pc->code), &dlg);
    RichTooltipManager::instance().attach(codeEdit, "piece_props_dialog");
    form->addRow(QStringLiteral("裁片编码:"), codeEdit);

    auto* fabCombo = new QComboBox(&dlg);
    fabCombo->setEditable(true);
    fabCombo->addItems({QStringLiteral("主布"), QStringLiteral("里布"), QStringLiteral("粘合衬"), QStringLiteral("配料"), QStringLiteral("未分配")});
    fabCombo->setCurrentText(FabricColorPalette::isUnassigned(pc->fabricType) ? QStringLiteral("未分配") : QString::fromStdString(pc->fabricType));
    RichTooltipManager::instance().attach(fabCombo, "piece_edit_fabric");
    form->addRow(QStringLiteral("面料分类:"), fabCombo);

    auto* qtySpin = new QSpinBox(&dlg);
    qtySpin->setRange(1, 100);
    qtySpin->setValue(pc->quantityPerSet);
    RichTooltipManager::instance().attach(qtySpin, "piece_edit_qty");
    form->addRow(QStringLiteral("每套数量:"), qtySpin);

    auto* grainCombo = new QComboBox(&dlg);
    grainCombo->addItem(QStringLiteral("单向顺毛 (0°)"), static_cast<int>(GrainConstraint::Lock0));
    grainCombo->addItem(QStringLiteral("双向可倒 (0°/180°)"), static_cast<int>(GrainConstraint::Allow0And180));
    grainCombo->addItem(QStringLiteral("任意90°旋转"), static_cast<int>(GrainConstraint::Allow90));
    const int gIdx = grainCombo->findData(static_cast<int>(pc->grainline.constraint));
    if (gIdx >= 0) grainCombo->setCurrentIndex(gIdx);
    RichTooltipManager::instance().attach(grainCombo, "piece_edit_grain");
    form->addRow(QStringLiteral("布纹约束:"), grainCombo);

    root->addLayout(form);

    auto* pairChk = new QCheckBox(QStringLiteral("左右成对镜像 (L/R)"), &dlg);
    pairChk->setChecked(pc->isPairMirrored);
    RichTooltipManager::instance().attach(pairChk, "piece_edit_pair");
    root->addWidget(pairChk);

    auto* seamChk = new QCheckBox(QStringLiteral("显示缝份"), &dlg);
    seamChk->setChecked(pc->seamVisible);
    RichTooltipManager::instance().attach(seamChk, "piece_props_dialog");
    root->addWidget(seamChk);

    auto* visChk = new QCheckBox(QStringLiteral("在显示空间中可见（取消勾选移入隐藏空间）"), &dlg);
    visChk->setChecked(pc->visible);
    RichTooltipManager::instance().attach(visChk, "piece_edit_visible");
    root->addWidget(visChk);

    auto* lockChk = new QCheckBox(QStringLiteral("锁定裁片（防止误编辑）"), &dlg);
    lockChk->setChecked(pc->locked);
    RichTooltipManager::instance().attach(lockChk, "piece_edit_locked");
    root->addWidget(lockChk);

    auto* btns = new QHBoxLayout();
    btns->addStretch(1);
    auto* okBtn = new QPushButton(QStringLiteral("确定"), &dlg);
    okBtn->setProperty("primary", true);
    okBtn->setDefault(true);
    auto* cancelBtn = new QPushButton(QStringLiteral("取消"), &dlg);
    RichTooltipManager::instance().attach(okBtn, "numeric_apply");
    RichTooltipManager::instance().attach(cancelBtn, "piece_props_dialog");
    btns->addWidget(okBtn);
    btns->addWidget(cancelBtn);
    root->addLayout(btns);

    connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) return;
    const QString newName = nameEdit->text().trimmed();
    if (newName.isEmpty()) return;
    const std::string nameStr = newName.toStdString();
    const std::string codeStr = codeEdit->text().trimmed().toStdString();
    QString fabText = fabCombo->currentText().trimmed();
    if (fabText == QStringLiteral("未分配")) fabText.clear();
    const std::string fabStr = fabText.toStdString();
    const int qty = qtySpin->value();
    const auto grain = static_cast<GrainConstraint>(grainCombo->currentData().toInt());
    const bool pair = pairChk->isChecked();
    const bool seamVis = seamChk->isChecked();
    const bool vis = visChk->isChecked();
    const bool locked = lockChk->isChecked();

    if (history_.executeMutation("piece_props_edit", "修改裁片特性", {pieceId},
                                 [=](pds::geo::PatternDocument& d) {
                                     auto* p = d.findPiece(pieceId);
                                     if (!p) return false;
                                     p->name = nameStr;
                                     p->code = codeStr;
                                     p->fabricType = fabStr;
                                     p->quantityPerSet = qty;
                                     p->grainline.constraint = grain;
                                     p->isPairMirrored = pair;
                                     p->seamVisible = seamVis;
                                     p->visible = vis;
                                     p->locked = locked;
                                     return true;
                                 })) {
        tools_.rebuildSpatialIndex();
        emit documentModified();
    }
}

void PieceListPanel::renamePiecePrompt(EntityId pieceId) {
    const auto* pc = history_.document().findPiece(pieceId);
    if (!pc) return;
    bool ok = false;
    const QString next = QInputDialog::getText(
        this, QStringLiteral("重命名裁片"), QStringLiteral("请输入新的裁片名称:"),
        QLineEdit::Normal, QString::fromStdString(pc->name), &ok).trimmed();
    if (!ok || next.isEmpty() || next.toStdString() == pc->name) return;
    if (history_.executeMutation("piece_rename", "重命名裁片", {pieceId},
                                 [pieceId, n = next.toStdString()](pds::geo::PatternDocument& d) {
                                     auto* p = d.findPiece(pieceId);
                                     if (!p) return false;
                                     p->name = n;
                                     return true;
                                 })) {
        emit documentModified();
    }
}

void PieceListPanel::duplicatePieceById(EntityId pieceId) {
    tools_.selection().clear();
    tools_.selection().pieceIds.insert(pieceId);
    if (tools_.duplicateSelectedPiece()) {
        emit documentModified();
    }
}

void PieceListPanel::deletePieceById(EntityId pieceId) {
    const auto* pc = history_.document().findPiece(pieceId);
    if (!pc) return;
    const auto btn = QMessageBox::question(
        this, QStringLiteral("从样板中删除裁片"),
        QStringLiteral("确定要从当前样板中删除裁片「%1」吗？\n（删除后可通过 Ctrl+Z 撤销恢复）")
            .arg(QString::fromStdString(pc->name)));
    if (btn != QMessageBox::Yes) return;
    if (history_.executeMutation("piece_delete", "删除裁片", {pieceId},
                                 [pieceId](pds::geo::PatternDocument& d) {
                                     auto it = std::remove_if(d.pieces.begin(), d.pieces.end(),
                                         [pieceId](const pds::geo::Piece& p) { return p.id == pieceId; });
                                     if (it == d.pieces.end()) return false;
                                     d.pieces.erase(it, d.pieces.end());
                                     return true;
                                 })) {
        tools_.selection().pieceIds.erase(pieceId);
        tools_.rebuildSpatialIndex();
        emit documentModified();
    }
}

void PieceListPanel::setPieceVisibility(EntityId pieceId, bool visible) {
    if (history_.executeMutation("piece_vis", visible ? "移回显示空间" : "移入隐藏空间", {pieceId},
                                 [pieceId, visible](pds::geo::PatternDocument& d) {
                                     auto* p = d.findPiece(pieceId);
                                     if (!p || p->visible == visible) return false;
                                     p->visible = visible;
                                     return true;
                                 })) {
        tools_.rebuildSpatialIndex();
        emit documentModified();
    }
}

void PieceListPanel::setPieceLocked(EntityId pieceId, bool locked) {
    if (history_.executeMutation("piece_lock", locked ? "锁定裁片" : "解锁裁片", {pieceId},
                                 [pieceId, locked](pds::geo::PatternDocument& d) {
                                     auto* p = d.findPiece(pieceId);
                                     if (!p || p->locked == locked) return false;
                                     p->locked = locked;
                                     return true;
                                 })) {
        emit documentModified();
    }
}

void PieceListPanel::isolatePiece(EntityId pieceId) {
    if (history_.executeMutation("piece_isolate", "仅显示此裁片", {pieceId},
                                 [pieceId](pds::geo::PatternDocument& d) {
                                     bool changed = false;
                                     for (auto& p : d.pieces) {
                                         const bool target = (p.id == pieceId);
                                         if (p.visible != target) {
                                             p.visible = target;
                                             changed = true;
                                         }
                                     }
                                     return changed;
                                 })) {
        tools_.rebuildSpatialIndex();
        emit documentModified();
    }
}

void PieceListPanel::setFabricVisibility(const std::string& fabricType, bool visible) {
    if (history_.executeMutation("fabric_vis", visible ? "显示整组面料裁片" : "隐藏整组面料裁片", {},
                                 [fabricType, visible](pds::geo::PatternDocument& d) {
                                     bool changed = false;
                                     const bool wantUnassigned = FabricColorPalette::isUnassigned(fabricType);
                                     for (auto& p : d.pieces) {
                                         const bool match = wantUnassigned
                                             ? FabricColorPalette::isUnassigned(p.fabricType)
                                             : (p.fabricType == fabricType);
                                         if (match && p.visible != visible) {
                                             p.visible = visible;
                                             changed = true;
                                         }
                                     }
                                     return changed;
                                 })) {
        tools_.rebuildSpatialIndex();
        emit documentModified();
    }
}

void PieceListPanel::setAllPiecesVisibility(bool visible) {
    if (history_.executeMutation("all_vis", visible ? "全部移回显示空间" : "全部移入隐藏空间", {},
                                 [visible](pds::geo::PatternDocument& d) {
                                     bool changed = false;
                                     for (auto& p : d.pieces) {
                                         if (p.visible != visible) {
                                             p.visible = visible;
                                             changed = true;
                                         }
                                     }
                                     return changed;
                                 })) {
        tools_.rebuildSpatialIndex();
        emit documentModified();
    }
}

void PieceListPanel::renameStylePrompt() {
    bool ok = false;
    const QString next = QInputDialog::getText(
        this, QStringLiteral("重命名款式"), QStringLiteral("请输入新的款式名称:"),
        QLineEdit::Normal, QString::fromStdString(history_.document().styleName), &ok).trimmed();
    if (!ok || next.isEmpty() || next.toStdString() == history_.document().styleName) return;
    if (history_.executeMutation("style_rename", "重命名款式", {},
                                 [s = next.toStdString()](pds::geo::PatternDocument& d) {
                                     d.styleName = s;
                                     return true;
                                 })) {
        emit documentModified();
    }
}

void PieceListPanel::loadSelectedPieceProps() {
    updating_ = true;
    EntityId pid = pds::geo::kInvalidId;
    if (!tools_.selection().pieceIds.empty()) {
        pid = *tools_.selection().pieceIds.begin();
    } else if (!tools_.selection().internals.empty()) {
        pid = tools_.selection().internals.begin()->first;
    }
    editingPieceId_ = pid;
    const auto* pc = history_.document().findPiece(pid);
    const bool enabled = (pc != nullptr);
    editFabric_->setEnabled(enabled);
    colorBtn_->setEnabled(enabled);
    editQty_->setEnabled(enabled);
    editGrain_->setEnabled(enabled);
    editPair_->setEnabled(enabled);
    editVisible_->setEnabled(enabled);
    editLocked_->setEnabled(enabled);
    if (pc) {
        editFabric_->setCurrentText(QString::fromStdString(
            FabricColorPalette::isUnassigned(pc->fabricType) ? "未分配" : pc->fabricType));
        editQty_->setValue(pc->quantityPerSet);
        editGrain_->setCurrentIndex(static_cast<int>(pc->grainline.constraint));
        editPair_->setChecked(pc->isPairMirrored);
        editVisible_->setChecked(pc->visible);
        editLocked_->setChecked(pc->locked);
        updateColorSwatchBtn();
    }
    updating_ = false;
}

void PieceListPanel::applySelectedPieceProps() {
    if (updating_ || editingPieceId_ == pds::geo::kInvalidId) return;
    const std::string newFabric = editFabric_->currentText().trimmed().toStdString();
    const int newQty = editQty_->value();
    const auto newGrain = static_cast<GrainConstraint>(editGrain_->currentData().toInt());
    const bool newPair = editPair_->isChecked();
    const bool newVis = editVisible_->isChecked();
    const bool newLock = editLocked_->isChecked();
    updateColorSwatchBtn();

    const EntityId pid = editingPieceId_;
    const bool changed = history_.executeMutation(
        "piece_props", "修改裁片属性", {pid},
        [&](pds::geo::PatternDocument& doc) {
            auto* pc = doc.findPiece(pid);
            if (!pc) return false;
            bool diff = false;
            if (!newFabric.empty() && pc->fabricType != newFabric) { pc->fabricType = newFabric; diff = true; }
            if (pc->quantityPerSet != newQty) { pc->quantityPerSet = newQty; diff = true; }
            if (pc->grainline.constraint != newGrain) { pc->grainline.constraint = newGrain; diff = true; }
            if (pc->isPairMirrored != newPair) { pc->isPairMirrored = newPair; diff = true; }
            if (pc->visible != newVis) { pc->visible = newVis; diff = true; }
            if (pc->locked != newLock) { pc->locked = newLock; diff = true; }
            return diff;
        });
    if (changed) {
        populateTree();
        emit documentModified();
    }
}

// ============================================================
// InspectorHistoryPanel
// ============================================================
InspectorHistoryPanel::InspectorHistoryPanel(pds::history::HistoryManager& history,
                                             pds::tools::ToolManager& tools,
                                             QWidget* parent)
    : QWidget(parent), history_(history), tools_(tools) {
    setObjectName("SidePanel");
    setAttribute(Qt::WA_StyledBackground, true);
    setMinimumWidth(0);
    setMaximumWidth(292);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    tabs_ = new QTabWidget(this);
    tabs_->setObjectName("InspectorTabs");
    tabs_->addTab(buildInspectorTab(), FluentTheme::makeSvgIcon("layers", "#0F6CBD", 15), QStringLiteral("属性检查器"));
    tabs_->addTab(buildHistoryTab(), FluentTheme::makeSvgIcon("history", "#0F6CBD", 15), QStringLiteral("操作历史"));
    root->addWidget(tabs_);

    refresh();
}

QWidget* InspectorHistoryPanel::buildInspectorTab() {
    auto* page = new QWidget(this);
    auto* vl = new QVBoxLayout(page);
    vl->setContentsMargins(8, 8, 8, 8);
    vl->setSpacing(8);

    auto* docBox = new QGroupBox(QStringLiteral("款式与选区概览"), page);
    auto* dvl = new QVBoxLayout(docBox);
    docStatsLabel_ = new QLabel(docBox);
    docStatsLabel_->setWordWrap(true);
    docStatsLabel_->setStyleSheet("line-height:1.4;");
    dvl->addWidget(docStatsLabel_);
    selStatsLabel_ = new QLabel(docBox);
    selStatsLabel_->setWordWrap(true);
    selStatsLabel_->setStyleSheet("color:#3AA0FF;font-weight:600;");
    dvl->addWidget(selStatsLabel_);
    vl->addWidget(docBox);

    auto* paramBox = new QGroupBox(QStringLiteral("工艺默认参数"), page);
    auto* form = new QFormLayout(paramBox);
    form->setSpacing(6);

    seamSpin_ = new QDoubleSpinBox(paramBox);
    seamSpin_->setRange(0.0, 100.0);
    seamSpin_->setSuffix(" mm");
    seamSpin_->setValue(tools_.defaultSeamMm);
    RichTooltipManager::instance().attach(seamSpin_, "param_seam");
    form->addRow(QStringLiteral("缝份宽度:"), seamSpin_);

    notchTypeCombo_ = new QComboBox(paramBox);
    populateNotchTypeCombo(notchTypeCombo_);
    {
        const int nIdx = notchTypeCombo_->findData(static_cast<int>(tools_.defaultNotchType));
        if (nIdx >= 0) notchTypeCombo_->setCurrentIndex(nIdx);
    }
    RichTooltipManager::instance().attach(notchTypeCombo_, "param_notch_type");
    form->addRow(QStringLiteral("剪口类型:"), notchTypeCombo_);

    notchDepthSpin_ = new QDoubleSpinBox(paramBox);
    notchDepthSpin_->setRange(0.5, 30.0);
    notchDepthSpin_->setSuffix(" mm");
    notchDepthSpin_->setValue(tools_.defaultNotchDepthMm);
    RichTooltipManager::instance().attach(notchDepthSpin_, "param_notch_depth");
    form->addRow(QStringLiteral("剪口深度:"), notchDepthSpin_);

    notchWidthSpin_ = new QDoubleSpinBox(paramBox);
    notchWidthSpin_->setRange(0.5, 30.0);
    notchWidthSpin_->setSuffix(" mm");
    notchWidthSpin_->setValue(tools_.defaultNotchWidthMm);
    RichTooltipManager::instance().attach(notchWidthSpin_, "param_notch_width");
    form->addRow(QStringLiteral("剪口宽度:"), notchWidthSpin_);

    filletSpin_ = new QDoubleSpinBox(paramBox);
    filletSpin_->setRange(1.0, 200.0);
    filletSpin_->setSuffix(" mm");
    filletSpin_->setValue(tools_.defaultFilletRadiusMm);
    RichTooltipManager::instance().attach(filletSpin_, "param_fillet");
    form->addRow(QStringLiteral("圆角半径:"), filletSpin_);

    parallelSpin_ = new QDoubleSpinBox(paramBox);
    parallelSpin_->setRange(-500.0, 500.0);
    parallelSpin_->setSuffix(" mm");
    parallelSpin_->setValue(tools_.defaultParallelOffsetMm);
    RichTooltipManager::instance().attach(parallelSpin_, "param_parallel");
    form->addRow(QStringLiteral("平行偏移:"), parallelSpin_);

    dartWSpin_ = new QDoubleSpinBox(paramBox);
    dartWSpin_->setRange(2.0, 120.0);
    dartWSpin_->setSuffix(" mm");
    dartWSpin_->setValue(tools_.defaultDartWidthMm);
    RichTooltipManager::instance().attach(dartWSpin_, "param_dart_width");
    form->addRow(QStringLiteral("省道宽度:"), dartWSpin_);

    dartDSpin_ = new QDoubleSpinBox(paramBox);
    dartDSpin_->setRange(10.0, 300.0);
    dartDSpin_->setSuffix(" mm");
    dartDSpin_->setValue(tools_.defaultDartDepthMm);
    RichTooltipManager::instance().attach(dartDSpin_, "param_dart_depth");
    form->addRow(QStringLiteral("省道深度:"), dartDSpin_);

    drillRSpin_ = new QDoubleSpinBox(paramBox);
    drillRSpin_->setRange(0.5, 25.0);
    drillRSpin_->setSuffix(" mm");
    drillRSpin_->setValue(tools_.defaultDrillRadiusMm);
    RichTooltipManager::instance().attach(drillRSpin_, "param_drill_radius");
    form->addRow(QStringLiteral("钻孔半径:"), drillRSpin_);

    auto syncParams = [this]() {
        if (updating_) return;
        tools_.defaultSeamMm = seamSpin_->value();
        tools_.defaultNotchType = static_cast<NotchType>(notchTypeCombo_->currentData().toInt());
        tools_.defaultNotchDepthMm = notchDepthSpin_->value();
        tools_.defaultNotchWidthMm = notchWidthSpin_->value();
        tools_.defaultFilletRadiusMm = filletSpin_->value();
        tools_.defaultParallelOffsetMm = parallelSpin_->value();
        tools_.defaultDartWidthMm = dartWSpin_->value();
        tools_.defaultDartDepthMm = dartDSpin_->value();
        tools_.defaultDrillRadiusMm = drillRSpin_->value();
        emit toolParamsChanged();
    };
    connect(seamSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, syncParams);
    connect(notchTypeCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, syncParams);
    connect(notchDepthSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, syncParams);
    connect(notchWidthSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, syncParams);
    connect(filletSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, syncParams);
    connect(parallelSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, syncParams);
    connect(dartWSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, syncParams);
    connect(dartDSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, syncParams);
    connect(drillRSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, syncParams);

    vl->addWidget(paramBox);
    vl->addStretch(1);
    return page;
}

QWidget* InspectorHistoryPanel::buildHistoryTab() {
    auto* page = new QWidget(this);
    auto* vl = new QVBoxLayout(page);
    vl->setContentsMargins(8, 8, 8, 8);
    vl->setSpacing(6);

    auto* diffRow = new QHBoxLayout();
    diffCheck_ = new QCheckBox(QStringLiteral("叠加原版对比"), page);
    RichTooltipManager::instance().attach(diffCheck_, "toggle_diff");
    connect(diffCheck_, &QCheckBox::toggled, this, [this](bool on) {
        if (!updating_) emit originalDiffToggled(on);
    });
    diffRow->addWidget(diffCheck_);
    diffRow->addStretch(1);

    maxDevBadge_ = new QLabel(QStringLiteral("最大偏差 0.00 mm"), page);
    maxDevBadge_->setObjectName("BadgeGreen");
    diffRow->addWidget(maxDevBadge_);
    vl->addLayout(diffRow);

    branchInfoLabel_ = new QLabel(page);
    branchInfoLabel_->setStyleSheet("color:#9AA7B8;font-size:11px;");
    vl->addWidget(branchInfoLabel_);

    historyList_ = new QListWidget(page);
    RichTooltipManager::instance().attach(historyList_, "history_timeline");
    connect(historyList_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (updating_ || !item) return;
        const size_t target = static_cast<size_t>(item->data(Qt::UserRole).toULongLong());
        if (history_.jumpTo(target)) {
            refresh();
            emit historyJumped();
        }
    });
    vl->addWidget(historyList_, 1);
    return page;
}

void InspectorHistoryPanel::setOriginalDiffChecked(bool on) {
    updating_ = true;
    diffCheck_->setChecked(on);
    updating_ = false;
}

void InspectorHistoryPanel::setCurrentTab(int idx) {
    if (tabs_ && idx >= 0 && idx < tabs_->count()) tabs_->setCurrentIndex(idx);
}

void InspectorHistoryPanel::refresh() {
    updating_ = true;
    const auto& doc = history_.document();
    std::set<std::string> fabrics;
    double totalAreaCm2 = 0.0;
    size_t totalPts = 0;
    for (const auto& pc : doc.pieces) {
        fabrics.insert(pc.fabricType);
        totalAreaCm2 += pds::geo::pieceNetAreaMm2(pc) / 100.0;
        totalPts += pc.boundary.size();
    }
    docStatsLabel_->setText(
        QStringLiteral("款式：%1\n裁片：%2 片  |  面料：%3 种\n节点：%4 个  |  总净面积：%5 cm²")
            .arg(QString::fromStdString(doc.styleName))
            .arg(doc.pieces.size())
            .arg(fabrics.size())
            .arg(totalPts)
            .arg(totalAreaCm2, 0, 'f', 1));

    const auto& sel = tools_.selection();
    selStatsLabel_->setText(
        QStringLiteral("已选：%1 片 / %2 点 / %3 线 / %4 内部线")
            .arg(sel.pieceIds.size())
            .arg(sel.points.size())
            .arg(sel.segments.size())
            .arg(sel.internals.size()));

    if (notchTypeCombo_) {
        const int nIdx = notchTypeCombo_->findData(static_cast<int>(tools_.defaultNotchType));
        if (nIdx >= 0 && notchTypeCombo_->currentIndex() != nIdx) notchTypeCombo_->setCurrentIndex(nIdx);
    }
    if (notchDepthSpin_) notchDepthSpin_->setValue(tools_.defaultNotchDepthMm);
    if (notchWidthSpin_) notchWidthSpin_->setValue(tools_.defaultNotchWidthMm);

    // Original diff readout
    const double maxDev = history_.maxOriginalDeviationMm();
    maxDevBadge_->setText(QStringLiteral("最大偏差 %1 mm").arg(maxDev, 0, 'f', 2));
    maxDevBadge_->setObjectName(maxDev > 0.1 ? "BadgeWarn" : "BadgeGreen");
    maxDevBadge_->style()->unpolish(maxDevBadge_);
    maxDevBadge_->style()->polish(maxDevBadge_);

    branchInfoLabel_->setText(
        QStringLiteral("共 %1 步操作 · 当前 #%2 · 已归档分支 %3 个")
            .arg(history_.entries().size())
            .arg(history_.cursor())
            .arg(history_.archivedBranches().size()));

    historyList_->clear();
    const bool isDark = (palette().color(QPalette::Window).lightness() < 128);
    const QColor activeBg = isDark ? QColor("#1E3A5F") : QColor("#E5F0FA");
    const QColor activeFg = isDark ? QColor("#FFFFFF") : QColor("#0A4D86");
    const QColor futureFg = isDark ? QColor("#667282") : QColor("#A19F9D");

    auto* baseItem = new QListWidgetItem(QStringLiteral("#0  [初始底板]"));
    baseItem->setData(Qt::UserRole, static_cast<qulonglong>(0));
    if (history_.cursor() == 0) {
        baseItem->setBackground(activeBg);
        baseItem->setForeground(activeFg);
        QFont f = baseItem->font(); f.setBold(true); baseItem->setFont(f);
    }
    historyList_->addItem(baseItem);

    const auto& entries = history_.entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        const QString timeShort = QString::fromStdString(e.timestampIso).mid(11, 8);
        const QString label = QString("#%1  %2  %3")
                                  .arg(e.seqId)
                                  .arg(timeShort.isEmpty() ? QStringLiteral("--:--") : timeShort)
                                  .arg(QString::fromStdString(e.summaryZh));
        auto* it = new QListWidgetItem(label);
        it->setData(Qt::UserRole, static_cast<qulonglong>(i + 1));
        if (i + 1 == history_.cursor()) {
            it->setBackground(activeBg);
            it->setForeground(activeFg);
            QFont f = it->font(); f.setBold(true); it->setFont(f);
            historyList_->setCurrentItem(it);
        } else if (i + 1 > history_.cursor()) {
            it->setForeground(futureFg);
        }
        historyList_->addItem(it);
    }
    historyList_->scrollToBottom();
    updating_ = false;
}

// ============================================================
// FilterStatusBar
// ============================================================
FilterStatusBar::FilterStatusBar(pds::tools::ToolManager& tools, QWidget* parent)
    : QWidget(parent), tools_(tools) {
    setObjectName("FilterStatusBar");
    setAttribute(Qt::WA_StyledBackground, true);
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(4, 2, 6, 2);
    lay->setSpacing(1);

    auto addFilter = [&](FilterFlag flag, const QString& text, const char* helpId) {
        auto* b = new QToolButton(this);
        b->setText(text);
        b->setCheckable(true);
        b->setChecked(tools_.filter().isEnabled(flag));
        b->setProperty("filterBtn", true);
        RichTooltipManager::instance().attach(b, helpId);
        connect(b, &QToolButton::toggled, this, [this, flag](bool on) {
            tools_.filter().setEnabled(flag, on);
            emit filterChanged();
        });
        filterButtons_.push_back({flag, b});
        lay->addWidget(b);
    };

    // ALL 13 Selection Filter toggles
    addFilter(pds::geo::FilterPiece,          QStringLiteral("片"),   "filter_piece");
    addFilter(pds::geo::FilterCurvePoint,     QStringLiteral("控"),   "filter_curve");
    addFilter(pds::geo::FilterCornerPoint,    QStringLiteral("非"),   "filter_corner");
    addFilter(pds::geo::FilterPoint,          QStringLiteral("全点"), "filter_point");
    addFilter(pds::geo::FilterInternalPoint,  QStringLiteral("内点"), "filter_internal_point");
    addFilter(pds::geo::FilterInternal,       QStringLiteral("内线"), "filter_internal");
    addFilter(pds::geo::FilterInternalClosed, QStringLiteral("内闭"), "filter_internal_closed");
    addFilter(pds::geo::FilterSegment,        QStringLiteral("边"),   "filter_segment");
    addFilter(pds::geo::FilterNotch,          QStringLiteral("刀"),   "filter_notch");
    addFilter(pds::geo::FilterDrillHole,      QStringLiteral("钻"),   "filter_drill");
    addFilter(pds::geo::FilterDart,           QStringLiteral("省"),   "filter_dart");
    addFilter(pds::geo::FilterGrainline,      QStringLiteral("布"),   "filter_grain");
    addFilter(pds::geo::FilterText,           QStringLiteral("文"),   "filter_text");

    lay->addSpacing(3);
    auto addPreset = [&](FilterPreset preset, const QString& text, const char* helpId) {
        auto* b = new QToolButton(this);
        b->setText(text);
        b->setProperty("presetBtn", true);
        RichTooltipManager::instance().attach(b, helpId);
        connect(b, &QToolButton::clicked, this, [this, preset]() {
            tools_.filter().applyPreset(preset);
            syncFromFilter();
            emit filterChanged();
        });
        lay->addWidget(b);
    };

    // 8 Granular Quick Presets
    addPreset(FilterPreset::All,                QStringLiteral("全选"),   "preset_all");
    addPreset(FilterPreset::PiecesOnly,         QStringLiteral("裁片"),   "preset_pieces");
    addPreset(FilterPreset::CurvePointsOnly,    QStringLiteral("控制点"), "preset_curve_pts");
    addPreset(FilterPreset::CornerPointsOnly,   QStringLiteral("非控制"), "preset_corner_pts");
    addPreset(FilterPreset::PointsOnly,         QStringLiteral("所有点"), "preset_points");
    addPreset(FilterPreset::InternalPointsOnly, QStringLiteral("内部点"), "preset_int_pts");
    addPreset(FilterPreset::InternalLinesOnly,  QStringLiteral("内部线"), "preset_int_lines");
    addPreset(FilterPreset::InternalClosedOnly, QStringLiteral("内部闭"), "preset_int_closed");

    lay->addSpacing(5);
    spaceSwapBtn_ = new QToolButton(this);
    spaceSwapBtn_->setText(QStringLiteral("显示空间"));
    spaceSwapBtn_->setCursor(Qt::PointingHandCursor);
    spaceSwapBtn_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    spaceSwapBtn_->setFixedHeight(20);
    spaceSwapBtn_->setStyleSheet(
        "QToolButton { background:#1E3A5F; color:#CBE6FF; border:1px solid #3AA0FF; "
        "border-radius:4px; font-size:10px; font-weight:600; padding:0px 6px; }"
        "QToolButton:hover { background:#274B7A; }");
    RichTooltipManager::instance().attach(spaceSwapBtn_, "space_swap");
    connect(spaceSwapBtn_, &QToolButton::clicked, this, &FilterStatusBar::spaceSwapRequested);
    lay->addWidget(spaceSwapBtn_);

    spaceMgrBtn_ = new QToolButton(this);
    spaceMgrBtn_->setText(QStringLiteral("空间窗"));
    spaceMgrBtn_->setProperty("presetBtn", true);
    spaceMgrBtn_->setCursor(Qt::PointingHandCursor);
    spaceMgrBtn_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    spaceMgrBtn_->setFixedHeight(20);
    RichTooltipManager::instance().attach(spaceMgrBtn_, "space_manager");
    connect(spaceMgrBtn_, &QToolButton::clicked, this, &FilterStatusBar::spaceManagerRequested);
    lay->addWidget(spaceMgrBtn_);

    lay->addSpacing(4);
    hintLabel_ = new QLabel(QStringLiteral("就绪：拖拽框选，按 F1 查看新手指南"), this);
    hintLabel_->setStyleSheet("font-size:10.5px;");
    hintLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    hintLabel_->setMinimumWidth(0);
    lay->addWidget(hintLabel_, 1);

    selBadge_ = new QLabel(QStringLiteral("选 0"), this);
    selBadge_->setObjectName("BadgeBlue");
    selBadge_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
    lay->addWidget(selBadge_);

    coordsLabel_ = new QLabel(QStringLiteral("X:0.0 Y:0.0 mm"), this);
    coordsLabel_->setStyleSheet("font-size:10.5px;");
    coordsLabel_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    coordsLabel_->setFixedWidth(116);
    coordsLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    lay->addWidget(coordsLabel_);

    frameBadge_ = new QLabel(QStringLiteral("0.0 ms"), this);
    frameBadge_->setObjectName("BadgeGreen");
    frameBadge_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
    frameBadge_->setMinimumWidth(54);
    frameBadge_->setAlignment(Qt::AlignCenter);
    lay->addWidget(frameBadge_);

    seamModeBadge_ = new QToolButton(this);
    seamModeBadge_->setText(QStringLiteral("SEW"));
    seamModeBadge_->setCursor(Qt::PointingHandCursor);
    seamModeBadge_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    seamModeBadge_->setFixedHeight(22);
    seamModeBadge_->setMinimumWidth(62);
    seamModeBadge_->setStyleSheet(
        "QToolButton { background:#0F4C81; color:#FFFFFF; border:none; border-radius:4px; "
        "font-size:11px; font-weight:700; padding:0px 8px; }"
        "QToolButton:hover { background:#0F6CBD; }");
    RichTooltipManager::instance().attach(seamModeBadge_, "status_seam_mode");
    connect(seamModeBadge_, &QToolButton::clicked, this, &FilterStatusBar::seamModeToggleRequested);
    lay->addWidget(seamModeBadge_);
}

void FilterStatusBar::setCutLinePrimaryMode(bool cutPrimary) {
    if (!seamModeBadge_) return;
    if (cutPrimary) {
        seamModeBadge_->setText(QStringLiteral("在裁剪线"));
        seamModeBadge_->setStyleSheet(
            "QToolButton { background:#1B1A19; color:#FFFFFF; border:none; border-radius:4px; "
            "font-size:11px; font-weight:700; padding:0px 8px; }"
            "QToolButton:hover { background:#323130; }");
    } else {
        seamModeBadge_->setText(QStringLiteral("SEW"));
        seamModeBadge_->setStyleSheet(
            "QToolButton { background:#0F4C81; color:#FFFFFF; border:none; border-radius:4px; "
            "font-size:11px; font-weight:700; padding:0px 8px; }"
            "QToolButton:hover { background:#0F6CBD; }");
    }
}

void FilterStatusBar::setSpaceState(bool viewingHidden, size_t visibleCount, size_t hiddenCount) {
    if (!spaceSwapBtn_) return;
    if (viewingHidden) {
        spaceSwapBtn_->setText(QStringLiteral("隐藏空间(%1)").arg(hiddenCount));
        spaceSwapBtn_->setStyleSheet(
            "QToolButton { background:#0F524C; color:#A7F3E6; border:1px solid #45C4B0; "
            "border-radius:4px; font-size:10px; font-weight:700; padding:0px 6px; }"
            "QToolButton:hover { background:#146C64; }");
    } else {
        spaceSwapBtn_->setText(hiddenCount > 0
            ? QStringLiteral("显示(%1)/隐(%2)").arg(visibleCount).arg(hiddenCount)
            : QStringLiteral("显示空间"));
        spaceSwapBtn_->setStyleSheet(
            "QToolButton { background:#1E3A5F; color:#CBE6FF; border:1px solid #3AA0FF; "
            "border-radius:4px; font-size:10px; font-weight:600; padding:0px 6px; }"
            "QToolButton:hover { background:#274B7A; }");
    }
}

// ============================================================
// SpaceManagerDialog (CATIA-style Visible / Hidden Space Switcher)
// ============================================================
SpaceManagerDialog::SpaceManagerDialog(pds::history::HistoryManager& history,
                                       pds::tools::ToolManager& tools,
                                       QWidget* parent)
    : QDialog(parent), history_(history), tools_(tools) {
    setWindowTitle(QStringLiteral("显示空间 / 隐藏空间 管理窗口"));
    setWindowIcon(FluentTheme::makeSvgIcon("layers", "#3AA0FF", 18));
    resize(560, 400);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // Top space switch row
    auto* topBar = new QHBoxLayout();
    topBar->setSpacing(8);

    viewVisBtn_ = new QPushButton(QStringLiteral("进入显示空间"), this);
    viewVisBtn_->setCheckable(true);
    RichTooltipManager::instance().attach(viewVisBtn_, "space_swap");
    connect(viewVisBtn_, &QPushButton::clicked, this, [this]() {
        emit spaceSwitchRequested(false);
        refreshLists();
    });
    topBar->addWidget(viewVisBtn_, 1);

    viewHidBtn_ = new QPushButton(QStringLiteral("进入隐藏空间"), this);
    viewHidBtn_->setCheckable(true);
    RichTooltipManager::instance().attach(viewHidBtn_, "space_swap");
    connect(viewHidBtn_, &QPushButton::clicked, this, [this]() {
        emit spaceSwitchRequested(true);
        refreshLists();
    });
    topBar->addWidget(viewHidBtn_, 1);
    root->addLayout(topBar);

    // Dual list panes
    auto* cols = new QHBoxLayout();
    cols->setSpacing(8);

    auto* leftCol = new QVBoxLayout();
    visHeader_ = new QLabel(QStringLiteral("显示空间 (0 片)"), this);
    visHeader_->setStyleSheet("font-weight:600; color:#64B5FF;");
    leftCol->addWidget(visHeader_);
    visList_ = new QListWidget(this);
    visList_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    RichTooltipManager::instance().attach(visList_, "space_manager");
    connect(visList_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        if (!it) return;
        emit spaceSwitchRequested(false);
        emit focusPieceRequested(it->data(Qt::UserRole).toULongLong());
        refreshLists();
    });
    leftCol->addWidget(visList_, 1);
    cols->addLayout(leftCol, 1);

    auto* midCol = new QVBoxLayout();
    midCol->addStretch(1);
    auto* toHidBtn = new QPushButton(QStringLiteral("隐藏 →"), this);
    RichTooltipManager::instance().attach(toHidBtn, "space_manager");
    connect(toHidBtn, &QPushButton::clicked, this, [this]() { moveSelected(true); });
    midCol->addWidget(toHidBtn);

    auto* toVisBtn = new QPushButton(QStringLiteral("← 显示"), this);
    RichTooltipManager::instance().attach(toVisBtn, "space_manager");
    connect(toVisBtn, &QPushButton::clicked, this, [this]() { moveSelected(false); });
    midCol->addWidget(toVisBtn);

    midCol->addSpacing(8);
    auto* allVisBtn = new QPushButton(QStringLiteral("全部显示"), this);
    RichTooltipManager::instance().attach(allVisBtn, "space_manager");
    connect(allVisBtn, &QPushButton::clicked, this, [this]() { setAllVisibility(true); });
    midCol->addWidget(allVisBtn);

    auto* allHidBtn = new QPushButton(QStringLiteral("全部隐藏"), this);
    RichTooltipManager::instance().attach(allHidBtn, "space_manager");
    connect(allHidBtn, &QPushButton::clicked, this, [this]() { setAllVisibility(false); });
    midCol->addWidget(allHidBtn);
    midCol->addStretch(1);
    cols->addLayout(midCol);

    auto* rightCol = new QVBoxLayout();
    hidHeader_ = new QLabel(QStringLiteral("隐藏空间 (0 片)"), this);
    hidHeader_->setStyleSheet("font-weight:600; color:#45C4B0;");
    rightCol->addWidget(hidHeader_);
    hidList_ = new QListWidget(this);
    hidList_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    RichTooltipManager::instance().attach(hidList_, "space_manager");
    connect(hidList_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        if (!it) return;
        emit spaceSwitchRequested(true);
        emit focusPieceRequested(it->data(Qt::UserRole).toULongLong());
        refreshLists();
    });
    rightCol->addWidget(hidList_, 1);
    cols->addLayout(rightCol, 1);

    root->addLayout(cols, 1);

    auto* tipRow = new QHBoxLayout();
    auto* tip = new QLabel(QStringLiteral("提示：双击任意裁片可切换至对应空间并居中显示；单击鼠标滚轮可让当前空间样板居中填满工作区。"), this);
    tip->setStyleSheet("font-size:11px; color:#9AA7B8;");
    tipRow->addWidget(tip, 1);
    auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    RichTooltipManager::instance().attach(closeBtn, "space_manager");
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    tipRow->addWidget(closeBtn);
    root->addLayout(tipRow);

    refreshLists();
}

void SpaceManagerDialog::refreshLists() {
    visList_->clear();
    hidList_->clear();
    size_t vCount = 0, hCount = 0;
    for (const auto& pc : history_.document().pieces) {
        const QString fab = FabricColorPalette::isUnassigned(pc.fabricType) ? QStringLiteral("未分配") : QString::fromStdString(pc.fabricType);
        const QString txt = QStringLiteral("%1  [%2 · ×%3]")
            .arg(QString::fromStdString(pc.name), fab)
            .arg(pc.quantityPerSet);
        auto* item = new QListWidgetItem(txt);
        item->setData(Qt::UserRole, static_cast<qulonglong>(pc.id));
        item->setIcon(FabricColorPalette::makeSwatchIcon(FabricColorPalette::resolve(history_.document(), pc.fabricType), 12));
        if (pc.visible) {
            visList_->addItem(item);
            ++vCount;
        } else {
            hidList_->addItem(item);
            ++hCount;
        }
    }
    visHeader_->setText(QStringLiteral("显示空间 (%1 片)").arg(vCount));
    hidHeader_->setText(QStringLiteral("隐藏空间 (%1 片)").arg(hCount));
    const bool inHidden = tools_.viewingHiddenSpace();
    viewVisBtn_->setText(QStringLiteral("进入显示空间 (%1)").arg(vCount));
    viewHidBtn_->setText(QStringLiteral("进入隐藏空间 (%1)").arg(hCount));
    viewVisBtn_->setChecked(!inHidden);
    viewHidBtn_->setChecked(inHidden);
    viewVisBtn_->setProperty("primary", !inHidden);
    viewHidBtn_->setProperty("primary", inHidden);
    viewVisBtn_->style()->unpolish(viewVisBtn_);
    viewVisBtn_->style()->polish(viewVisBtn_);
    viewHidBtn_->style()->unpolish(viewHidBtn_);
    viewHidBtn_->style()->polish(viewHidBtn_);
}

void SpaceManagerDialog::moveSelected(bool toHidden) {
    QListWidget* src = toHidden ? visList_ : hidList_;
    const auto items = src->selectedItems();
    if (items.isEmpty()) return;
    std::vector<EntityId> ids;
    for (auto* it : items) ids.push_back(it->data(Qt::UserRole).toULongLong());
    if (history_.executeMutation("space_move", toHidden ? "移入隐藏空间" : "移回显示空间", ids,
                                 [ids, toHidden](pds::geo::PatternDocument& d) {
                                     bool changed = false;
                                     for (EntityId id : ids) {
                                         if (auto* p = d.findPiece(id)) {
                                             if (p->visible == toHidden) {
                                                 p->visible = !toHidden;
                                                 changed = true;
                                             }
                                         }
                                     }
                                     return changed;
                                 })) {
        tools_.rebuildSpatialIndex();
        emit documentModified();
        refreshLists();
    }
}

void SpaceManagerDialog::setAllVisibility(bool visible) {
    if (history_.executeMutation("space_all", visible ? "全部移回显示空间" : "全部移入隐藏空间", {},
                                 [visible](pds::geo::PatternDocument& d) {
                                     bool changed = false;
                                     for (auto& p : d.pieces) {
                                         if (p.visible != visible) {
                                             p.visible = visible;
                                             changed = true;
                                         }
                                     }
                                     return changed;
                                 })) {
        tools_.rebuildSpatialIndex();
        emit documentModified();
        refreshLists();
    }
}

// ============================================================
// ToolboxAccordionWidget (Complete 12-Category Optitex PDS 19 Toolbox)
// ============================================================
ToolboxAccordionWidget::ToolboxAccordionWidget(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* body = new QWidget(scroll);
    body->setStyleSheet("background:transparent;");
    auto* vl = new QVBoxLayout(body);
    vl->setContentsMargins(5, 5, 5, 6);
    vl->setSpacing(3);

    using pds::tools::ToolId;
    auto T = [](const QString& label, const QString& icon, const QString& helpId, ToolId tid) -> ItemDef {
        return {label, icon, helpId, QString(), static_cast<int>(tid)};
    };
    auto A = [](const QString& label, const QString& icon, const QString& helpId, const QString& actId) -> ItemDef {
        return {label, icon, helpId, actId, -1};
    };

    // 1. 我的喜爱工具 (expanded by default)
    addCategory(QStringLiteral("我的喜爱工具"), "cat_favorites", true, {
        T(QStringLiteral("选择 (Z)"),            "select",         "select",              ToolId::Select),
        T(QStringLiteral("移动点 (M)"),          "move_point",     "move_point",          ToolId::MovePoint),
        T(QStringLiteral("多个移动 (Q)"),        "multi_move",     "multi_move",          ToolId::MultiMove),
        T(QStringLiteral("缝份 (S)"),            "seam",           "seam_allowance",      ToolId::SeamAllowance),
        A(QStringLiteral("切换内外缝边 (F5)"),   "toggle_sew_cut", "toggle_sew_cut_f5",   "toggle_sew_cut_f5"),
        T(QStringLiteral("添加刀口 (N)"),        "notch",          "add_notch",           ToolId::AddNotch),
        T(QStringLiteral("步行 (W)"),            "walk",           "walk_piece",          ToolId::WalkPiece),
        A(QStringLiteral("步行选项 (Ctrl+W)"),   "walk_dir",       "walk_options_ctrl_w", "walk_options_ctrl_w")
    }, vl);

    // 2. 一般工具
    addCategory(QStringLiteral("一般工具"), "cat_general", false, {
        T(QStringLiteral("选择 (Z)"),            "select",         "select",            ToolId::Select),
        A(QStringLiteral("复原 (Ctrl+Z)"),       "undo",           "edit_undo",         "edit_undo"),
        A(QStringLiteral("再作 (Ctrl+Y)"),       "redo",           "edit_redo",         "edit_redo"),
        A(QStringLiteral("复制 (Ctrl+C)"),       "copy",           "edit_copy",         "edit_copy"),
        A(QStringLiteral("粘贴 (Ctrl+V)"),       "paste",          "edit_paste",        "edit_paste"),
        A(QStringLiteral("另存为新样"),          "save_as",        "file_save_as",      "file_save_as"),
        T(QStringLiteral("删除 (Del)"),          "delete",         "delete_entity",     ToolId::DeleteEntity),
        T(QStringLiteral("文字 (T)"),            "text",           "text_tool",         ToolId::TextTool),
        T(QStringLiteral("距离测量 (Ctrl+D)"),   "measure",        "measure_distance",  ToolId::MeasureDistance),
        T(QStringLiteral("线段比对 (5)"),        "compare",        "compare_segments",  ToolId::CompareSegments),
        A(QStringLiteral("按排工作区 (Ctrl+K)"), "arrange",        "arrange_workspace", "arrange_workspace")
    }, vl);

    // 3. 输入
    addCategory(QStringLiteral("输入"), "cat_input", false, {
        A(QStringLiteral("输入CAD/CAM (DXF)"),   "import_dxf",     "file_import_dxf",          "file_import_dxf"),
        T(QStringLiteral("将内部转换为缝份"),    "seam",           "convert_internal_to_seam", ToolId::ConvertInternalToSeam),
        A(QStringLiteral("交换净毛 (Shift+F5)"), "swap_sew_cut",   "swap_sew_cut",             "swap_sew_cut")
    }, vl);

    // 4. 点-剪口-钮位
    addCategory(QStringLiteral("点-剪口-钮位"), "cat_points", false, {
        T(QStringLiteral("线上加点 (O)"),        "add_point",      "add_point",          ToolId::AddPoint),
        T(QStringLiteral("弧/角切换 (Shift+O)"), "toggle_curve",   "toggle_curve",       ToolId::ToggleCurve),
        T(QStringLiteral("圆角倒角 (Ctrl+R)"),   "round_corner",   "round_corner",       ToolId::RoundCorner),
        T(QStringLiteral("添加刀口 (N)"),        "notch",          "add_notch",          ToolId::AddNotch),
        T(QStringLiteral("点上加刀口 (Shift+N)"),"notch_point",    "add_notch_on_point", ToolId::AddNotchOnPoint),
        T(QStringLiteral("加入钮位/钻孔"),       "drill",          "drill_hole",         ToolId::DrillHole),
        A(QStringLiteral("清除多余点 (Ctrl+Q)"), "cleanup",        "cleanup_points",     "cleanup_points")
    }, vl);

    // 5. 移动
    addCategory(QStringLiteral("移动"), "cat_move", false, {
        T(QStringLiteral("移动点 (M)"),          "move_point",     "move_point",          ToolId::MovePoint),
        T(QStringLiteral("沿着移动 (Shift+M)"),  "slide_point",    "slide_point",         ToolId::SlidePoint),
        T(QStringLiteral("比例移动 (Ctrl+M)"),   "move_prop",      "move_proportional",   ToolId::MoveProportional),
        T(QStringLiteral("平行移动 (Ctrl+Shift+M)"), "move_parallel", "move_parallel",    ToolId::MoveParallel),
        T(QStringLiteral("多个移动 (Q)"),        "multi_move",     "multi_move",          ToolId::MultiMove),
        T(QStringLiteral("步行 (W)"),            "walk",           "walk_piece",          ToolId::WalkPiece),
        A(QStringLiteral("步行状态及选项 (Ctrl+W)"), "walk_dir",   "walk_options_ctrl_w", "walk_options_ctrl_w"),
        T(QStringLiteral("对齐点 (G)"),          "align_points",   "align_points",        ToolId::AlignPoints),
        A(QStringLiteral("水平对齐"),            "align_points",   "align_points",        "align_points_h"),
        A(QStringLiteral("垂直对齐"),            "align_points",   "align_points",        "align_points_v")
    }, vl);

    // 6. 旋转
    addCategory(QStringLiteral("旋转"), "cat_rotate", false, {
        T(QStringLiteral("旋转纸样 (R)"),        "rotate",         "rotate_piece",      ToolId::RotatePiece),
        A(QStringLiteral("逆时针旋转 ([)"),      "undo",           "rotate_piece",      "rotate_ccw_step"),
        A(QStringLiteral("顺时针旋转 (])"),      "redo",           "rotate_piece",      "rotate_cw_step"),
        A(QStringLiteral("旋转所选线水平 (-)"),  "grainline",      "rotate_piece",      "seg_horiz"),
        A(QStringLiteral("旋转所选线垂直 (Shift+-)"), "vertical_grain", "rotate_piece", "seg_vert"),
        A(QStringLiteral("反转纸样垂直 (=)"),    "flip_v",         "flip_v",            "flip_v"),
        A(QStringLiteral("反转纸样水平 (Shift+=)"), "flip_h",      "flip_h",            "flip_h"),
        A(QStringLiteral("旋转至基线 (Shift+/)"), "align_grain",   "align_grain",       "align_grain"),
        A(QStringLiteral("复原之前位置 (Ctrl+Alt+R)"), "restore_pos", "restore_piece_pos", "restore_piece_pos")
    }, vl);

    // 7. 建立及裁剪
    addCategory(QStringLiteral("建立及裁剪"), "cat_build_cut", false, {
        T(QStringLiteral("合并纸样 (J)"),        "join",           "join_pieces",       ToolId::JoinPieces),
        T(QStringLiteral("裁剪纸样 (C)"),        "cut",            "cut_piece",         ToolId::CutPiece),
        T(QStringLiteral("沿内部裁剪 (Ctrl+Shift+C)"), "cut_internal", "cut_by_internal", ToolId::CutByInternal),
        T(QStringLiteral("建立纸样 (B)"),        "build_piece",    "build_piece",       ToolId::BuildPiece),
        A(QStringLiteral("新建矩形裁片"),        "rect_piece",     "new_rect_piece",    "new_rect_piece"),
        A(QStringLiteral("新建圆形裁片"),        "circle_piece",   "new_circle_piece",  "new_circle_piece")
    }, vl);

    // 8. 图形
    addCategory(QStringLiteral("图形"), "cat_geometry", false, {
        T(QStringLiteral("草图/内部线 (D)"),     "internal_line",     "internal_line",     ToolId::InternalLine),
        T(QStringLiteral("弧形工具 (A)"),        "arc",               "arc_tool",          ToolId::ArcTool),
        T(QStringLiteral("内部圆形 (Ctrl+Alt+C)"), "internal_circle", "internal_circle",   ToolId::InternalCircle),
        T(QStringLiteral("建立平行内部线 (P)"),  "parallel_internal", "parallel_internal", ToolId::ParallelInternal),
        T(QStringLiteral("延伸内部线 (E)"),      "extend_internal",   "extend_internal",   ToolId::ExtendInternal),
        T(QStringLiteral("圆角倒角 (Ctrl+R)"),   "round_corner",      "round_corner",      ToolId::RoundCorner)
    }, vl);

    // 9. 缝份
    addCategory(QStringLiteral("缝份"), "cat_seam", false, {
        T(QStringLiteral("缝份 (S)"),            "seam",           "seam_allowance",      ToolId::SeamAllowance),
        A(QStringLiteral("建立基本缝份"),        "seam",           "basic_seam_dlg",      "basic_seam_dlg"),
        T(QStringLiteral("移除缝份 (Shift+S)"),  "remove_seam",    "remove_seam",         ToolId::RemoveSeam),
        A(QStringLiteral("切换内外缝边 (F5)"),   "toggle_sew_cut", "toggle_sew_cut_f5",   "toggle_sew_cut_f5"),
        A(QStringLiteral("交换净毛 (Shift+F5)"), "swap_sew_cut",   "swap_sew_cut",        "swap_sew_cut"),
        A(QStringLiteral("全部转毛样 (Ctrl+F5)"), "seam",          "convert_all_cut_f5",  "convert_all_cut_f5"),
        A(QStringLiteral("显隐缝份 (Ctrl+F6)"),  "show_seam",      "toggle_seam",         "toggle_seam")
    }, vl);

    // 10. 死褶及生褶
    addCategory(QStringLiteral("死褶及生褶"), "cat_dart_pleat", false, {
        T(QStringLiteral("死褶/省道 (Ctrl+Alt+D)"), "dart",        "dart_tool",           ToolId::DartTool),
        T(QStringLiteral("关闭死褶"),            "dart",           "close_dart",          ToolId::CloseDart),
        T(QStringLiteral("生褶/工字褶 (L)"),     "pleat",          "create_pleat",        ToolId::CreatePleat),
        T(QStringLiteral("生褶线 (Shift+L)"),    "pleat",          "pleat_line",          ToolId::PleatLine),
        T(QStringLiteral("剪开加容位"),          "fullness",       "add_fullness",        ToolId::AddFullness)
    }, vl);

    // 11. 对称半片
    addCategory(QStringLiteral("对称半片"), "cat_symmetry", false, {
        T(QStringLiteral("设定半片线 (H)"),      "half_fold",      "half_fold",           ToolId::HalfFold),
        T(QStringLiteral("开启半片/展开 (Shift+H)"), "unfold",     "half_unfold",         ToolId::HalfUnfold),
        T(QStringLiteral("关闭半片 (Ctrl+H)"),   "half_fold",      "half_close",          ToolId::HalfClose),
        T(QStringLiteral("沿选边镜像内部"),      "flip_h",         "mirror_internals",    ToolId::MirrorInternals)
    }, vl);

    // 12. 基线
    addCategory(QStringLiteral("基线"), "cat_grainline", false, {
        A(QStringLiteral("新基线于中心 (Ctrl+/)"), "reset_grain",    "reset_grain",       "reset_grain"),
        T(QStringLiteral("设定基线方向 (/)"),      "grainline",      "grainline",         ToolId::Grainline),
        A(QStringLiteral("旋转至基线 (Shift+/)"),  "align_grain",    "align_grain",       "align_grain"),
        A(QStringLiteral("垂直基线"),              "vertical_grain", "vertical_grainline", "vertical_grainline")
    }, vl);

    vl->addStretch(1);
    scroll->setWidget(body);
    outer->addWidget(scroll);
}

void ToolboxAccordionWidget::addCategory(
    const QString& title, const QString& helpId, bool expandedByDefault,
    const std::vector<ItemDef>& items,
    QVBoxLayout* parentLayout) {
    auto* hdr = new QToolButton(this);
    hdr->setText((expandedByDefault ? QStringLiteral("▾  ") : QStringLiteral("▸  ")) + title);
    hdr->setCheckable(true);
    hdr->setChecked(expandedByDefault);
    hdr->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    hdr->setFixedHeight(25);
    hdr->setStyleSheet(
        "QToolButton { background:#2B313B; border:1px solid #3D4552; border-radius:4px; "
        "text-align:left; padding-left:8px; font-weight:600; font-size:11.5px; color:#E6EAF0; }"
        "QToolButton:hover { background:#343C4A; border-color:#3AA0FF; color:#FFFFFF; }"
        "QToolButton:checked { background:#1E3A5F; border-color:#3AA0FF; color:#7CC4FF; }");
    RichTooltipManager::instance().attach(hdr, helpId.toStdString());
    parentLayout->addWidget(hdr);

    auto* content = new QWidget(this);
    content->setVisible(expandedByDefault);
    auto* cvl = new QVBoxLayout(content);
    cvl->setContentsMargins(6, 2, 2, 3);
    cvl->setSpacing(1);

    for (const auto& def : items) {
        auto* btn = new QToolButton(content);
        btn->setText(def.label);
        btn->setIcon(FluentTheme::makeSvgIcon(def.icon, "#E6EAF0", 15));
        btn->setIconSize(QSize(15, 15));
        btn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setFixedHeight(24);
        const bool isTool = (def.toolId >= 0);
        btn->setCheckable(isTool);
        btn->setStyleSheet(
            "QToolButton { background:transparent; border:1px solid transparent; border-radius:4px; "
            "text-align:left; padding-left:6px; font-size:11px; color:#E6EAF0; }"
            "QToolButton:hover { background:#343C4A; border-color:#4A5568; }"
            "QToolButton:checked { background:#1E3A5F; border-color:#3AA0FF; color:#FFFFFF; font-weight:600; }");
        RichTooltipManager::instance().attach(btn, def.helpId.toStdString());
        if (isTool) {
            const auto toolEnum = static_cast<pds::tools::ToolId>(def.toolId);
            connect(btn, &QToolButton::clicked, this, [this, toolEnum]() { emit toolSelected(toolEnum); });
            toolButtons_.insert(def.toolId, btn);
        } else {
            const QString act = def.actionId;
            connect(btn, &QToolButton::clicked, this, [this, act]() { emit actionTriggered(act); });
        }
        cvl->addWidget(btn);
    }

    parentLayout->addWidget(content);
    connect(hdr, &QToolButton::toggled, this, [hdr, content, title](bool on) {
        content->setVisible(on);
        hdr->setText((on ? QStringLiteral("▾  ") : QStringLiteral("▸  ")) + title);
    });

    headers_.push_back(hdr);
    contents_.push_back(content);
    titles_.push_back(title);
}

QStringList ToolboxAccordionWidget::categoryTitles() const {
    return titles_;
}

void ToolboxAccordionWidget::setCategoriesExpanded(const QList<int>& expandedIndices) {
    for (int i = 0; i < static_cast<int>(headers_.size()); ++i) {
        headers_[i]->setChecked(expandedIndices.contains(i));
    }
}

void ToolboxAccordionWidget::setActiveTool(pds::tools::ToolId id) {
    const int target = static_cast<int>(id);
    for (auto it = toolButtons_.begin(); it != toolButtons_.end(); ++it) {
        it.value()->blockSignals(true);
        it.value()->setChecked(it.key() == target);
        it.value()->blockSignals(false);
    }
}

void FilterStatusBar::syncFromFilter() {
    for (auto& [flag, btn] : filterButtons_) {
        btn->blockSignals(true);
        btn->setChecked(tools_.filter().isEnabled(flag));
        btn->blockSignals(false);
    }
}

void FilterStatusBar::setCursorCoords(double xMm, double yMm) {
    coordsLabel_->setText(QStringLiteral("X:%1 Y:%2 mm").arg(xMm, 0, 'f', 1).arg(yMm, 0, 'f', 1));
}

void FilterStatusBar::setToolHint(const QString& hint) {
    if (!hint.isEmpty()) hintLabel_->setText(hint);
}

void FilterStatusBar::setSelectionCount(size_t count) {
    selBadge_->setText(QStringLiteral("选 %1").arg(count));
}

void FilterStatusBar::setFrameMs(double ms) {
    frameBadge_->setText(QStringLiteral("%1 ms").arg(ms, 0, 'f', 1));
}

} // namespace pds::ui
