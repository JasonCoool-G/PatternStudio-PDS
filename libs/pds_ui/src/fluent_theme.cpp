#include "pds_ui/fluent_theme.hpp"
#include "pds_ui/pds_icons.hpp"

#include <QApplication>
#include <QByteArray>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleOptionButton>
#include <QSvgRenderer>
#include <algorithm>
#include <cmath>

namespace pds::ui {

// ============================================================
// FabricColorPalette
// ============================================================
bool FabricColorPalette::isUnassigned(const std::string& fabricType) {
    return fabricType.empty() || fabricType == "未分配" || fabricType == "无面料" || fabricType == "未指定";
}

QColor FabricColorPalette::defaultColor(const std::string& fabricType) {
    if (isUnassigned(fabricType)) return QColor("#C8CDD4"); // 灰白色
    if (fabricType == "主布") return QColor("#4DA6FF");
    if (fabricType == "里布") return QColor("#4EC994");
    if (fabricType == "粘合衬") return QColor("#F2B84B");
    if (fabricType == "配料" || fabricType == "撞色布") return QColor("#C084FC");

    // Deterministic eye-care HSL for any custom fabric name
    size_t h = 2166136261u;
    for (unsigned char ch : fabricType) {
        h ^= ch;
        h *= 16777619u;
    }
    const int hue = static_cast<int>(h % 360);
    return QColor::fromHslF(hue / 360.0, 0.58, 0.66);
}

QColor FabricColorPalette::resolve(const pds::geo::PatternDocument& doc, const std::string& fabricType) {
    if (isUnassigned(fabricType)) return QColor("#C8CDD4");
    auto it = doc.fabricColors.find(fabricType);
    if (it != doc.fabricColors.end() && !it->second.empty()) {
        QColor custom(QString::fromStdString(it->second));
        if (custom.isValid()) return custom;
    }
    return defaultColor(fabricType);
}

QIcon FabricColorPalette::makeSwatchIcon(const QColor& color, int sizePx) {
    QPixmap pm(sizePx, sizePx);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(255, 255, 255, 110), 1.0));
    p.setBrush(color);
    p.drawRoundedRect(QRectF(1, 1, sizePx - 2, sizePx - 2), 3.0, 3.0);
    return QIcon(pm);
}

namespace {

bool g_isDarkTheme = true;

class FluentProxyStyle : public QProxyStyle {
public:
    FluentProxyStyle() : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {}

    void drawPrimitive(PrimitiveElement element, const QStyleOption* option,
                       QPainter* painter, const QWidget* widget = nullptr) const override {
        if (element == PE_IndicatorCheckBox || element == PE_IndicatorMenuCheckMark) {
            const bool isMenu = (element == PE_IndicatorMenuCheckMark);
            const bool checked = isMenu || option->state.testFlag(State_On);
            const bool hover = option->state.testFlag(State_MouseOver);
            const bool enabled = option->state.testFlag(State_Enabled);
            QRectF r = QRectF(option->rect).adjusted(1.5, 1.5, -1.5, -1.5);
            const qreal side = std::min(r.width(), r.height());
            r = QRectF(r.center().x() - side * 0.5, r.center().y() - side * 0.5, side, side);

            const QColor accent = g_isDarkTheme ? QColor("#3AA0FF") : QColor("#0F6CBD");
            const QColor accentHover = g_isDarkTheme ? QColor("#5DB2FF") : QColor("#115EA3");
            const QColor boxBg = g_isDarkTheme ? QColor("#1B2028") : QColor("#FFFFFF");
            const QColor boxBorder = g_isDarkTheme ? QColor("#7A869A") : QColor("#605E5C");

            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            if (checked) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(enabled ? (hover ? accentHover : accent) : QColor("#5A6270"));
                painter->drawRoundedRect(r, 3.0, 3.0);
                painter->setPen(QPen(QColor("#FFFFFF"), 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawLine(QPointF(r.left() + side * 0.24, r.top() + side * 0.52),
                                  QPointF(r.left() + side * 0.43, r.top() + side * 0.72));
                painter->drawLine(QPointF(r.left() + side * 0.43, r.top() + side * 0.72),
                                  QPointF(r.left() + side * 0.77, r.top() + side * 0.30));
            } else {
                painter->setPen(QPen(enabled ? (hover ? accent : boxBorder) : QColor("#4A5260"), 1.4));
                painter->setBrush(boxBg);
                painter->drawRoundedRect(r, 3.0, 3.0);
            }
            painter->restore();
            return;
        }
        if (element == PE_IndicatorRadioButton) {
            const bool checked = option->state.testFlag(State_On);
            const bool hover = option->state.testFlag(State_MouseOver);
            const bool enabled = option->state.testFlag(State_Enabled);
            QRectF r = QRectF(option->rect).adjusted(1.5, 1.5, -1.5, -1.5);
            const qreal side = std::min(r.width(), r.height());
            r = QRectF(r.center().x() - side * 0.5, r.center().y() - side * 0.5, side, side);

            const QColor accent = g_isDarkTheme ? QColor("#3AA0FF") : QColor("#0F6CBD");
            const QColor bg = g_isDarkTheme ? QColor("#1B2028") : QColor("#FFFFFF");
            const QColor border = g_isDarkTheme ? QColor("#7A869A") : QColor("#605E5C");

            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            painter->setPen(QPen(enabled ? (checked || hover ? accent : border) : QColor("#4A5260"), 1.5));
            painter->setBrush(bg);
            painter->drawEllipse(r);
            if (checked) {
                const qreal inner = side * 0.52;
                const QRectF dot(r.center().x() - inner * 0.5, r.center().y() - inner * 0.5, inner, inner);
                painter->setPen(Qt::NoPen);
                painter->setBrush(enabled ? accent : QColor("#5A6270"));
                painter->drawEllipse(dot);
            }
            painter->restore();
            return;
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
};

QString classicChromeQss(bool darkTheme) {
    if (darkTheme) {
        return QStringLiteral(R"(
            /* ===== Classic PDS Mode Chrome (Eye-Care Modern Dark) ===== */
            QMenuBar {
                background-color: #161B22;
                border-bottom: 1px solid #303846;
                color: #E6EAF0;
                padding: 2px 6px;
                spacing: 2px;
                font-size: 12px;
                font-weight: 500;
            }
            QMenuBar::item {
                background: transparent;
                color: #DCE3EC;
                padding: 4px 10px;
                border-radius: 5px;
                margin: 1px 1px;
            }
            QMenuBar::item:selected {
                background-color: #2A3444;
                color: #FFFFFF;
            }
            QMenuBar::item:pressed {
                background-color: #1E3A5F;
                color: #7CC4FF;
            }
            QMenu {
                background-color: #252B34;
                border: 1px solid #3F4959;
                border-radius: 7px;
                padding: 4px;
                color: #E6EAF0;
            }
            QMenu::item {
                padding: 5px 22px 5px 26px;
                border-radius: 4px;
                color: #E6EAF0;
            }
            QMenu::item:selected {
                background-color: #1E3A5F;
                color: #FFFFFF;
            }
            QMenu::item:disabled {
                color: #6B7789;
            }
            QMenu::separator {
                height: 1px;
                background: #3A4454;
                margin: 4px 8px;
            }

            /* 9 Classic PDS Toolbars */
            QToolBar[classicBar="true"] {
                background-color: #1E242D;
                border-bottom: 1px solid #323B48;
                border-right: 1px solid #2C3440;
                spacing: 2px;
                padding: 2px 4px;
            }
            QToolBar[classicBar="true"]::handle:horizontal {
                width: 6px;
                margin: 4px 2px;
                border-left: 1px dotted #536073;
                border-right: 1px dotted #536073;
            }
            QToolBar[classicBar="true"]::separator {
                background-color: #364152;
                width: 1px;
                height: 18px;
                margin: 3px 3px;
            }
            QToolButton[classicBtn="true"] {
                background: transparent;
                border: 1px solid transparent;
                border-radius: 5px;
                padding: 3px;
                color: #E6EAF0;
                min-width: 26px;
                min-height: 26px;
            }
            QToolButton[classicBtn="true"]:hover {
                background-color: #2D3644;
                border-color: #4A576B;
            }
            QToolButton[classicBtn="true"]:pressed,
            QToolButton[classicBtn="true"]:checked {
                background-color: #1E3A5F;
                border-color: #3AA0FF;
                color: #FFFFFF;
            }
            QToolButton[classicBtn="true"]:disabled {
                color: #5E6877;
            }
            QToolButton[classicBtn="true"]::menu-indicator {
                image: none;
                width: 0px;
            }

            /* Prominent Dual-UI Mode Switch Pill */
            QToolButton[uiSwitchBtn="true"] {
                background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                    stop:0 #2B3B5E, stop:1 #3A2C59);
                border: 1px solid #7C6FF6;
                border-radius: 12px;
                padding: 2px 10px;
                color: #F2F6FC;
                font-size: 11px;
                font-weight: 600;
                min-height: 22px;
            }
            QToolButton[uiSwitchBtn="true"]:hover {
                background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                    stop:0 #355084, stop:1 #513B7E);
                border-color: #A78BFA;
                color: #FFFFFF;
            }
            QToolButton[uiSwitchBtn="true"]:pressed {
                background-color: #1E3A5F;
                border-color: #3AA0FF;
            }

            /* Top Horizontal Piece Thumbnail Bar */
            #PieceBarWidget {
                background-color: #1A1F27;
                border-bottom: 1px solid #323B48;
            }
            #PieceBarHeader {
                background-color: #1E242D;
                border-right: 1px solid #323B48;
                color: #9AA7B8;
                font-size: 11px;
                font-weight: 600;
            }
            QFrame[pieceCard="true"] {
                background-color: #242B35;
                border: 1px solid #384354;
                border-radius: 6px;
            }
            QFrame[pieceCard="true"]:hover {
                background-color: #2B3442;
                border-color: #5C6E86;
            }
            QFrame[pieceCard="true"][selected="true"] {
                background-color: #1E3452;
                border: 1.5px solid #3AA0FF;
            }
            QFrame[pieceCard="true"][inWorkspace="false"] {
                background-color: #1E232B;
                border: 1px dashed #475264;
            }

            /* Classic Professional Dock Widgets */
            QDockWidget {
                color: #E6EAF0;
                font-weight: 600;
                titlebar-close-icon: none;
                titlebar-normal-icon: none;
            }
            QDockWidget::title {
                background-color: #1B212A;
                border-top: 1px solid #323B48;
                border-bottom: 1px solid #323B48;
                padding: 5px 10px;
                text-align: left;
                color: #DCE3EC;
                font-size: 11.5px;
                font-weight: 600;
            }
            #ClassicDockBody, #ClassicToolboxDock {
                background-color: #222831;
                border-right: 1px solid #343D4B;
            }
            QToolButton[accordionHeader="true"] {
                background-color: #28303B;
                border: 1px solid #374252;
                border-radius: 5px;
                padding: 4px 8px;
                color: #E6EAF0;
                font-size: 11.5px;
                font-weight: 600;
                text-align: left;
            }
            QToolButton[accordionHeader="true"]:hover {
                background-color: #313B4A;
                border-color: #4D5C72;
            }
            QToolButton[accordionHeader="true"]:checked {
                background-color: #1E3452;
                border-color: #3AA0FF;
                color: #FFFFFF;
            }
            QToolButton[toolboxBtn="true"] {
                background: transparent;
                border: 1px solid transparent;
                border-radius: 5px;
                padding: 3px 5px;
                color: #DCE3EC;
                font-size: 11px;
                text-align: left;
            }
            QToolButton[toolboxBtn="true"]:hover {
                background-color: #2F3846;
                border-color: #49566A;
                color: #FFFFFF;
            }
            QToolButton[toolboxBtn="true"]:checked {
                background-color: #1E3A5F;
                border-color: #3AA0FF;
                color: #FFFFFF;
                font-weight: 600;
            }
            #FlyoutPopup {
                background-color: #242B35;
                border: 1px solid #4A5A70;
                border-radius: 8px;
            }

            /* Tables (BOM / POM / Compare / F10 / Constraints) */
            QTableWidget, QTableView {
                background-color: #1B2028;
                alternate-background-color: #212731;
                border: 1px solid #364152;
                border-radius: 6px;
                gridline-color: #2C3543;
                color: #E6EAF0;
                selection-background-color: #1E3A5F;
                selection-color: #FFFFFF;
                font-size: 11.5px;
            }
            QTableWidget::item, QTableView::item {
                padding: 3px 6px;
            }
            QHeaderView::section {
                background-color: #252C37;
                color: #B9C4D4;
                border: none;
                border-right: 1px solid #343E4D;
                border-bottom: 1px solid #3A4556;
                padding: 4px 6px;
                font-size: 11px;
                font-weight: 600;
            }
            QTableCornerButton::section {
                background-color: #252C37;
                border: none;
                border-bottom: 1px solid #3A4556;
            }
            QPlainTextEdit, QTextEdit {
                background-color: #181D24;
                border: 1px solid #364152;
                border-radius: 6px;
                color: #E6EAF0;
                selection-background-color: #1E3A5F;
                font-family: "Cascadia Mono", "Consolas", "Microsoft YaHei UI", monospace;
                font-size: 11.5px;
            }
            QSplitter::handle {
                background-color: #303846;
            }
            QTabWidget::pane {
                background-color: #222831;
                border: 1px solid #364152;
                border-radius: 6px;
            }
            QTabBar::tab {
                background-color: #1B2028;
                color: #9AA7B8;
                padding: 5px 11px;
                border: 1px solid transparent;
                border-top-left-radius: 5px;
                border-top-right-radius: 5px;
                margin-right: 2px;
                font-size: 11.5px;
            }
            QTabBar::tab:selected {
                background-color: #262E3A;
                color: #7CC4FF;
                border-color: #364152;
                border-bottom: 2px solid #3AA0FF;
                font-weight: 600;
            }
            QTabBar::tab:hover:!selected {
                background-color: #232A34;
                color: #E6EAF0;
            }
        )");
    }

    return QStringLiteral(R"(
        /* ===== Classic PDS Mode Chrome (Crisp Modern Light) ===== */
        QMenuBar {
            background-color: #F5F6F8;
            border-bottom: 1px solid #D5DAE2;
            color: #1E242B;
            padding: 2px 6px;
            spacing: 2px;
            font-size: 12px;
            font-weight: 500;
        }
        QMenuBar::item {
            background: transparent;
            color: #242931;
            padding: 4px 10px;
            border-radius: 5px;
            margin: 1px 1px;
        }
        QMenuBar::item:selected {
            background-color: #E3ECF7;
            color: #0A4D86;
        }
        QMenuBar::item:pressed {
            background-color: #CFE4F7;
            color: #0A4D86;
        }
        QMenu {
            background-color: #FFFFFF;
            border: 1px solid #CBD2DC;
            border-radius: 7px;
            padding: 4px;
            color: #1E242B;
        }
        QMenu::item {
            padding: 5px 22px 5px 26px;
            border-radius: 4px;
            color: #1E242B;
        }
        QMenu::item:selected {
            background-color: #E5F0FA;
            color: #0A4D86;
        }
        QMenu::item:disabled {
            color: #9AA3AF;
        }
        QMenu::separator {
            height: 1px;
            background: #E5E8EE;
            margin: 4px 8px;
        }

        /* 9 Classic PDS Toolbars */
        QToolBar[classicBar="true"] {
            background-color: #FAFBFD;
            border-bottom: 1px solid #D8DDE6;
            border-right: 1px solid #E3E7EE;
            spacing: 2px;
            padding: 2px 4px;
        }
        QToolBar[classicBar="true"]::handle:horizontal {
            width: 6px;
            margin: 4px 2px;
            border-left: 1px dotted #B6C0CE;
            border-right: 1px dotted #B6C0CE;
        }
        QToolBar[classicBar="true"]::separator {
            background-color: #D8DDE6;
            width: 1px;
            height: 18px;
            margin: 3px 3px;
        }
        QToolButton[classicBtn="true"] {
            background: transparent;
            border: 1px solid transparent;
            border-radius: 5px;
            padding: 3px;
            color: #242931;
            min-width: 26px;
            min-height: 26px;
        }
        QToolButton[classicBtn="true"]:hover {
            background-color: #EAF2FB;
            border-color: #B4D2EE;
        }
        QToolButton[classicBtn="true"]:pressed,
        QToolButton[classicBtn="true"]:checked {
            background-color: #D4E8FA;
            border-color: #0F6CBD;
            color: #0A4D86;
        }
        QToolButton[classicBtn="true"]:disabled {
            color: #A0A8B3;
        }
        QToolButton[classicBtn="true"]::menu-indicator {
            image: none;
            width: 0px;
        }

        /* Prominent Dual-UI Mode Switch Pill */
        QToolButton[uiSwitchBtn="true"] {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                stop:0 #EEF4FF, stop:1 #F3EDFF);
            border: 1px solid #7C6FF6;
            border-radius: 12px;
            padding: 2px 10px;
            color: #3730A3;
            font-size: 11px;
            font-weight: 600;
            min-height: 22px;
        }
        QToolButton[uiSwitchBtn="true"]:hover {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                stop:0 #DCE9FF, stop:1 #E7DCFF);
            border-color: #5B21B6;
            color: #1E1B4B;
        }

        /* Top Horizontal Piece Thumbnail Bar */
        #PieceBarWidget {
            background-color: #F0F2F6;
            border-bottom: 1px solid #D5DAE2;
        }
        #PieceBarHeader {
            background-color: #E9EDF3;
            border-right: 1px solid #D5DAE2;
            color: #4B5563;
            font-size: 11px;
            font-weight: 600;
        }
        QFrame[pieceCard="true"] {
            background-color: #FFFFFF;
            border: 1px solid #D2D8E1;
            border-radius: 6px;
        }
        QFrame[pieceCard="true"]:hover {
            background-color: #F4F8FD;
            border-color: #7DB4E8;
        }
        QFrame[pieceCard="true"][selected="true"] {
            background-color: #E8F3FC;
            border: 1.5px solid #0F6CBD;
        }
        QFrame[pieceCard="true"][inWorkspace="false"] {
            background-color: #F6F7F9;
            border: 1px dashed #B8C0CC;
        }

        /* Classic Professional Dock Widgets */
        QDockWidget {
            color: #1E242B;
            font-weight: 600;
            titlebar-close-icon: none;
            titlebar-normal-icon: none;
        }
        QDockWidget::title {
            background-color: #EDF0F5;
            border-top: 1px solid #D5DAE2;
            border-bottom: 1px solid #D5DAE2;
            padding: 5px 10px;
            text-align: left;
            color: #242931;
            font-size: 11.5px;
            font-weight: 600;
        }
        #ClassicDockBody, #ClassicToolboxDock {
            background-color: #FAFBFD;
            border-right: 1px solid #D8DDE6;
        }
        QToolButton[accordionHeader="true"] {
            background-color: #EEF1F6;
            border: 1px solid #D4DAE3;
            border-radius: 5px;
            padding: 4px 8px;
            color: #1E242B;
            font-size: 11.5px;
            font-weight: 600;
            text-align: left;
        }
        QToolButton[accordionHeader="true"]:hover {
            background-color: #E3ECF7;
            border-color: #9CC2E8;
        }
        QToolButton[accordionHeader="true"]:checked {
            background-color: #DCEBF9;
            border-color: #0F6CBD;
            color: #0A4D86;
        }
        QToolButton[toolboxBtn="true"] {
            background: transparent;
            border: 1px solid transparent;
            border-radius: 5px;
            padding: 3px 5px;
            color: #242931;
            font-size: 11px;
            text-align: left;
        }
        QToolButton[toolboxBtn="true"]:hover {
            background-color: #EAF2FB;
            border-color: #B4D2EE;
            color: #0A4D86;
        }
        QToolButton[toolboxBtn="true"]:checked {
            background-color: #D4E8FA;
            border-color: #0F6CBD;
            color: #0A4D86;
            font-weight: 600;
        }
        #FlyoutPopup {
            background-color: #FFFFFF;
            border: 1px solid #B8C4D4;
            border-radius: 8px;
        }

        /* Tables (BOM / POM / Compare / F10 / Constraints) */
        QTableWidget, QTableView {
            background-color: #FFFFFF;
            alternate-background-color: #F7F9FC;
            border: 1px solid #D5DAE2;
            border-radius: 6px;
            gridline-color: #E6EAF0;
            color: #1E242B;
            selection-background-color: #D9EBFA;
            selection-color: #0A4D86;
            font-size: 11.5px;
        }
        QTableWidget::item, QTableView::item {
            padding: 3px 6px;
        }
        QHeaderView::section {
            background-color: #F0F3F8;
            color: #3B4452;
            border: none;
            border-right: 1px solid #DCE1EA;
            border-bottom: 1px solid #CFD6E0;
            padding: 4px 6px;
            font-size: 11px;
            font-weight: 600;
        }
        QTableCornerButton::section {
            background-color: #F0F3F8;
            border: none;
            border-bottom: 1px solid #CFD6E0;
        }
        QPlainTextEdit, QTextEdit {
            background-color: #FFFFFF;
            border: 1px solid #CFD6E0;
            border-radius: 6px;
            color: #1E242B;
            selection-background-color: #CFE4F7;
            font-family: "Cascadia Mono", "Consolas", "Microsoft YaHei UI", monospace;
            font-size: 11.5px;
        }
        QSplitter::handle {
            background-color: #D5DAE2;
        }
        QTabWidget::pane {
            background-color: #FFFFFF;
            border: 1px solid #D5DAE2;
            border-radius: 6px;
        }
        QTabBar::tab {
            background-color: #EEF1F6;
            color: #556070;
            padding: 5px 11px;
            border: 1px solid transparent;
            border-top-left-radius: 5px;
            border-top-right-radius: 5px;
            margin-right: 2px;
            font-size: 11.5px;
        }
        QTabBar::tab:selected {
            background-color: #FFFFFF;
            color: #0F6CBD;
            border-color: #D5DAE2;
            border-bottom: 2px solid #0F6CBD;
            font-weight: 600;
        }
        QTabBar::tab:hover:!selected {
            background-color: #E5EAF2;
            color: #1E242B;
        }
    )");
}

} // namespace

QIcon FluentTheme::makeSvgIcon(const QString& iconName, const QString& colorHex, int sizePx) {
    return PdsIconRegistry::iconWithColor(iconName, colorHex, sizePx);
}

void FluentTheme::applyToApplication(QApplication* app, bool darkTheme) {
    g_isDarkTheme = darkTheme;
    if (!app) return;
    static bool styleInstalled = false;
    if (!styleInstalled) {
        app->setStyle(new FluentProxyStyle());
        styleInstalled = true;
    }
    QPalette pal = app->palette();
    if (darkTheme) {
        pal.setColor(QPalette::Window, QColor("#242931"));
        pal.setColor(QPalette::WindowText, QColor("#E6EAF0"));
        pal.setColor(QPalette::Base, QColor("#1B2028"));
        pal.setColor(QPalette::AlternateBase, QColor("#242931"));
        pal.setColor(QPalette::Text, QColor("#E6EAF0"));
        pal.setColor(QPalette::Button, QColor("#2B313B"));
        pal.setColor(QPalette::ButtonText, QColor("#E6EAF0"));
        pal.setColor(QPalette::Highlight, QColor("#3AA0FF"));
        pal.setColor(QPalette::HighlightedText, QColor("#FFFFFF"));
        pal.setColor(QPalette::Accent, QColor("#3AA0FF"));
        pal.setColor(QPalette::Mid, QColor("#3D4552"));
        pal.setColor(QPalette::Dark, QColor("#14181E"));
        pal.setColor(QPalette::Shadow, QColor("#0E1116"));
    } else {
        pal.setColor(QPalette::Window, QColor("#F3F2F1"));
        pal.setColor(QPalette::WindowText, QColor("#1B1A19"));
        pal.setColor(QPalette::Base, QColor("#FFFFFF"));
        pal.setColor(QPalette::AlternateBase, QColor("#FAF9F8"));
        pal.setColor(QPalette::Text, QColor("#1B1A19"));
        pal.setColor(QPalette::Button, QColor("#FFFFFF"));
        pal.setColor(QPalette::ButtonText, QColor("#1B1A19"));
        pal.setColor(QPalette::Highlight, QColor("#0F6CBD"));
        pal.setColor(QPalette::HighlightedText, QColor("#FFFFFF"));
        pal.setColor(QPalette::Accent, QColor("#0F6CBD"));
        pal.setColor(QPalette::Mid, QColor("#605E5C"));
        pal.setColor(QPalette::Dark, QColor("#484644"));
        pal.setColor(QPalette::Shadow, QColor("#323130"));
    }
    app->setPalette(pal);
    app->setStyleSheet(styleSheet(darkTheme));
}

QString FluentTheme::styleSheet(bool darkTheme) {
#ifdef Q_OS_MACOS
    if (darkTheme) {
        // Crisp AutoCAD eye-care dark theme tuned for native macOS unified titlebar
        return QStringLiteral(R"(
            QMainWindow, QDialog {
                background-color: #242931;
                color: #F2F6FC;
                font-family: "PingFang SC", "Helvetica Neue", sans-serif;
                font-size: 12px;
            }
            QWidget {
                color: #F2F6FC;
                font-family: "PingFang SC", "Helvetica Neue", sans-serif;
                font-size: 12px;
            }
            #UnifiedTitleBar {
                background-color: #161B22;
                border-bottom: 1px solid #303846;
                min-height: 38px;
                max-height: 38px;
            }
            #DocTitleLabel {
                color: #F5F8FF; font-weight: 600; font-size: 11.5px;
            }
            #HeaderSep {
                background-color: #364152;
            }
            QToolButton[headerBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 7px;
                color: #EAF0FA; padding: 2px;
            }
            QToolButton[headerBtn="true"]:hover {
                background: #2B3442; border-color: #465368;
            }
            QToolButton[headerBtn="true"]:pressed {
                background: #374354;
            }
            #FluentRibbon {
                background-color: #242931;
                border-bottom: 1px solid #3D4552;
            }
            QToolButton[ribbonTab="true"] {
                background: transparent; color: #C6D0DE; border: 1px solid transparent;
                border-radius: 8px; padding: 2px 9px; margin: 4px 1px; font-size: 11.5px; font-weight: 500;
            }
            QToolButton[ribbonTab="true"]:hover {
                color: #FFFFFF; background-color: #2A3240;
                border-color: #3E4A5C;
            }
            QToolButton[ribbonTab="true"]:checked {
                color: #FFFFFF; font-weight: 600;
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 #2B92FF, stop:1 #0F6CBD);
                border: 1px solid #5EB0FF;
            }
            #RibbonStrip {
                background-color: #242931;
            }
            #RibbonGroupLabel { color: #8B97A8; font-size: 10px; padding: 0px 4px; }
            #RibbonSep { background-color: #3D4552; max-width: 1px; min-width: 1px; margin: 7px 4px; }
            QToolButton[ribbonBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 8px;
                padding: 2px 6px; color: #EBF1F8; font-size: 11px;
            }
            QToolButton[ribbonBtn="true"]:hover {
                background-color: #313946;
                border-color: #4A5568;
            }
            QToolButton[ribbonBtn="true"]:pressed,
            QToolButton[ribbonBtn="true"]:checked {
                background-color: #1E3A5F;
                border-color: #3AA0FF; color: #FFFFFF; font-weight: 600;
            }
            QToolButton[ribbonBtn="true"]:disabled { color: #647082; }

            /* Floating CATIA Spec Tree */
            #CatiaSpecTreeOverlay { background: transparent; border: none; }
            QToolButton[specPill="true"] {
                background-color: rgba(28, 34, 43, 224);
                border: 1px solid rgba(111, 168, 220, 140);
                border-radius: 7px; color: #F5F8FF; font-size: 11px; font-weight: 600; padding: 2px 8px;
            }
            QToolButton[specPill="true"]:hover {
                background-color: rgba(30, 58, 95, 240); border-color: #3AA0FF;
            }
            QToolButton[specPill="true"]:checked {
                background-color: rgba(15, 108, 189, 232); border-color: #64B5FF; color: #FFFFFF;
            }
            #SpecTreePropsCard {
                background-color: rgba(24, 30, 42, 238);
                border: 1px solid #4A5568;
                border-radius: 10px;
            }

            /* Perimeter CATIA Toolbars */
            QToolBar[catiaBar="true"] {
                background-color: #1E232B;
                border: 1px solid #363E4B;
                spacing: 2px; padding: 3px;
            }
            QToolBar[catiaBar="true"]::separator { background-color: #3D4552; width: 1px; height: 1px; margin: 2px; }
            QToolButton[catiaBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 6px;
                padding: 2px; min-width: 24px; min-height: 24px;
            }
            QToolButton[catiaBtn="true"]:hover {
                background-color: #313946; border-color: #4E5A6D;
            }
            QToolButton[catiaBtn="true"]:checked {
                background-color: #1E3A5F; border-color: #3AA0FF;
            }

            /* Right Drawer Rail & Side Panel */
            #RightDrawerRail {
                background-color: #1E232B;
                border-left: 1px solid #364152;
            }
            QToolButton[drawerBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 6px;
                margin: 2px; color: #C6D0DE; font-size: 11px; font-weight: 600; padding: 6px 2px;
            }
            QToolButton[drawerBtn="true"]:hover { background: #2B3442; color: #FFFFFF; }
            QToolButton[drawerBtn="true"]:checked {
                background: #1E3A5F; border-color: #3AA0FF; color: #FFFFFF;
            }
            #SidePanel {
                background-color: #242931;
                border-left: 1px solid #3D4552;
            }
            QGroupBox {
                background-color: #2B313B;
                border: 1px solid #3D4552;
                border-radius: 8px; margin-top: 10px; padding: 10px 8px 8px 8px;
                font-weight: 600; color: #F2F6FC;
            }
            QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #64B5FF; font-size: 11px; }
            #InspectorTabs::pane { background-color: #242931; border: none; border-top: 1px solid #3D4552; }
            #InspectorTabs > QTabBar::tab {
                background: #1E232B; color: #9AA7B8; padding: 5px 11px; border: none;
                border-radius: 7px; margin: 3px 2px; font-weight: 500;
            }
            #InspectorTabs > QTabBar::tab:selected {
                color: #FFFFFF; background: #1E3A5F; font-weight: 600;
            }
            QTreeWidget, QListWidget {
                background-color: #1B2028;
                border: 1px solid #3D4552; border-radius: 8px; outline: none; color: #F2F6FC;
            }
            QTreeWidget::item, QListWidget::item { padding: 3px 5px; border-radius: 5px; }
            QTreeWidget::item:hover, QListWidget::item:hover { background-color: #2E3643; }
            QTreeWidget::item:selected, QListWidget::item:selected {
                background-color: #1E3A5F; color: #FFFFFF;
            }
            QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
                background-color: #1B2028;
                border: 1px solid #3D4552; border-radius: 6px;
                padding: 2px 7px; min-height: 22px; color: #F2F6FC;
                selection-background-color: #0A84FF; selection-color: #FFFFFF;
            }
            QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
                border: 1.5px solid #0A84FF;
            }
            QComboBox QAbstractItemView {
                background-color: #2B313B; border: 1px solid #4A5568;
                border-radius: 6px; color: #F2F6FC; selection-background-color: #1E3A5F;
            }
            QPushButton {
                background-color: #2B313B;
                border: 1px solid #4A5568; border-radius: 7px;
                padding: 4px 12px; color: #F2F6FC; font-weight: 500;
            }
            QPushButton:hover { background-color: #364050; border-color: #63738A; }
            QPushButton[primary="true"] {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 #2E96FF, stop:1 #0F6CBD);
                border-color: #5EB0FF; color: #FFFFFF; font-weight: 600;
            }
            QPushButton[chip="true"] {
                background-color: #2B313B; border: 1px solid #4A5568;
                border-radius: 10px; padding: 2px 8px; font-size: 11px; color: #F2F6FC;
            }
            QMenu {
                background-color: #2B313B;
                border: 1px solid #4A5568; border-radius: 8px;
                padding: 5px; color: #F2F6FC;
            }
            QMenu::item { padding: 5px 18px 5px 26px; border-radius: 6px; color: #F2F6FC; background-color: transparent; }
            QMenu::item:selected { background-color: #0F6CBD; color: #FFFFFF; }
            QMenu::item:disabled { color: #7A869A; background-color: transparent; }
            QMenu::indicator { width: 14px; height: 14px; left: 7px; }
            QMenu::separator { height: 1px; background: #465264; margin: 4px 8px; }
            QStatusBar {
                background-color: #1E232B;
                border-top: 1px solid #3D4552;
            }
            QStatusBar::item { border: none; }
            #FilterStatusBar { background-color: #1E232B; min-height: 28px; }
            QToolButton[filterBtn="true"] {
                background-color: #2B313B; border: 1px solid #3D4552;
                border-radius: 4px; padding: 1px 4px; font-size: 10.5px; color: #C6D0DE; min-height: 20px;
            }
            QToolButton[filterBtn="true"]:checked {
                background-color: #1E3A5F; border-color: #3AA0FF; color: #FFFFFF; font-weight: 600;
            }
            QToolButton[presetBtn="true"] {
                background-color: #242931; border: 1px solid #3D4552;
                border-radius: 4px; padding: 1px 4px; font-size: 10px; color: #DCE6F2; min-height: 20px;
            }
            QToolButton[presetBtn="true"]:hover {
                background-color: #1E3A5F; border-color: #3AA0FF; color: #FFFFFF;
            }
            #NumericBar {
                background-color: rgba(28, 34, 46, 242);
                border: 1px solid #4A5568; border-radius: 10px;
            }
            #BadgeBlue {
                background-color: #1E3A5F; color: #7CC4FF;
                border: 1px solid #3AA0FF; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            #BadgeGreen {
                background-color: #163829; color: #4EC994;
                border: 1px solid #2E8B63; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            #BadgeWarn {
                background-color: #423115; color: #F2B84B;
                border: 1px solid #B58124; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            QScrollBar:vertical { background: transparent; width: 7px; margin: 0; }
            QScrollBar::handle:vertical { background: #4A5568; border-radius: 3px; min-height: 22px; }
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
            QScrollBar:horizontal { background: transparent; height: 7px; margin: 0; }
            QScrollBar::handle:horizontal { background: #4A5568; border-radius: 3px; min-width: 22px; }
            QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
            #NestingTabs::pane { background: #2B313B; border: 1px solid #3D4552; border-radius: 6px; }
            #NestingTabs > QTabBar::tab {
                background: #1E232B; border: 1px solid #3D4552; padding: 5px 12px; color: #9AA7B8;
            }
            #NestingTabs > QTabBar::tab:selected {
                background: #2B313B; color: #3AA0FF; font-weight: 600; border-top: 2px solid #3AA0FF;
            }
        )") + classicChromeQss(true);
    } else {
        // Crisp Light theme tuned for native macOS unified titlebar
        return QStringLiteral(R"(
            QMainWindow, QDialog {
                background-color: #F3F2F1; color: #16181D;
                font-family: "PingFang SC", "Helvetica Neue", sans-serif;
                font-size: 12px;
            }
            QWidget {
                color: #16181D;
                font-family: "PingFang SC", "Helvetica Neue", sans-serif;
                font-size: 12px;
            }
            #UnifiedTitleBar {
                background-color: #E8ECF2;
                border-bottom: 1px solid #CFD6E0;
                min-height: 38px; max-height: 38px;
            }
            #DocTitleLabel { color: #16181D; font-weight: 600; font-size: 11.5px; }
            #HeaderSep { background-color: #C4CCD8; }
            QToolButton[headerBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 7px; color: #1C2028; padding: 2px;
            }
            QToolButton[headerBtn="true"]:hover { background: #D7DFEA; }
            #FluentRibbon { background-color: #F3F2F1; border-bottom: 1px solid #D1D5DB; }
            QToolButton[ribbonTab="true"] {
                background: transparent; color: #374151; border: 1px solid transparent;
                border-radius: 8px; padding: 2px 9px; margin: 4px 1px; font-size: 11.5px; font-weight: 500;
            }
            QToolButton[ribbonTab="true"]:hover { color: #000000; background: #DCE3ED; }
            QToolButton[ribbonTab="true"]:checked {
                color: #FFFFFF; font-weight: 600;
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #2B92FF, stop:1 #007AFF);
                border: 1px solid #0066D6;
            }
            #RibbonStrip { background-color: #FAF9F8; }
            #RibbonGroupLabel { color: #605E5C; font-size: 10px; }
            #RibbonSep { background-color: #D8DCE3; max-width: 1px; min-width: 1px; margin: 7px 4px; }
            QToolButton[ribbonBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 8px;
                padding: 2px 6px; color: #16181D; font-size: 11px;
            }
            QToolButton[ribbonBtn="true"]:hover {
                background: #E8F1FA; border-color: #B4D2EE;
            }
            QToolButton[ribbonBtn="true"]:checked {
                background: #CFE4F7; border-color: #0F6CBD; color: #0A4D86; font-weight: 600;
            }
            #CatiaSpecTreeOverlay { background: transparent; border: none; }
            QToolButton[specPill="true"] {
                background-color: rgba(255, 255, 255, 232); border: 1px solid #C8C6C4;
                border-radius: 7px; color: #16181D; font-size: 11px; font-weight: 600; padding: 2px 8px;
            }
            #SpecTreePropsCard {
                background-color: rgba(255, 255, 255, 240); border: 1px solid #C8C6C4; border-radius: 10px;
            }
            QToolBar[catiaBar="true"] {
                background-color: #FAF9F8; border: 1px solid #DCDFE4; spacing: 2px; padding: 3px;
            }
            QToolButton[catiaBtn="true"] { background: transparent; border: 1px solid transparent; border-radius: 6px; padding: 2px; min-width: 24px; min-height: 24px; }
            QToolButton[catiaBtn="true"]:hover { background: #E8F1FA; border-color: #B4D2EE; }
            QToolButton[catiaBtn="true"]:checked { background: #CFE4F7; border-color: #0F6CBD; }
            #RightDrawerRail { background-color: #F3F2F1; border-left: 1px solid #D1D5DB; }
            QToolButton[drawerBtn="true"] { background: transparent; border: 1px solid transparent; border-radius: 6px; margin: 2px; color: #242933; font-size: 11px; font-weight: 600; padding: 6px 2px; }
            QToolButton[drawerBtn="true"]:checked { background: #CFE4F7; border-color: #007AFF; color: #0055CC; }
            #SidePanel { background-color: #FAF9F8; border-left: 1px solid #D1D5DB; }
            QGroupBox { background: #FFFFFF; border: 1px solid #DCDFE4; border-radius: 8px; margin-top: 10px; padding: 10px 8px 8px 8px; font-weight: 600; }
            QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #007AFF; font-size: 11px; }
            QTreeWidget, QListWidget { background: #FFFFFF; border: 1px solid #D1D5DB; border-radius: 6px; }
            QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { background: #FFFFFF; border: 1px solid #C8C6C4; border-radius: 5px; padding: 2px 6px; min-height: 21px; }
            QPushButton { background: #FFFFFF; border: 1px solid #C8C6C4; border-radius: 6px; padding: 4px 10px; }
            QPushButton[primary="true"] { background: #0F6CBD; border-color: #0F6CBD; color: #FFFFFF; font-weight: 600; }
            QMenu { background-color: #FFFFFF; border: 1px solid #C8C6C4; border-radius: 8px; padding: 5px; color: #16181D; }
            QMenu::item { padding: 5px 18px 5px 26px; border-radius: 6px; color: #16181D; background-color: transparent; }
            QMenu::item:selected { background-color: #007AFF; color: #FFFFFF; }
            QMenu::item:disabled { color: #9CA3AF; background-color: transparent; }
            QMenu::separator { height: 1px; background: #E5E7EB; margin: 4px 8px; }
            QStatusBar { background-color: #F3F2F1; border-top: 1px solid #D1D5DB; }
            QStatusBar::item { border: none; }
            #FilterStatusBar { background-color: #F3F2F1; min-height: 28px; }
            QToolButton[filterBtn="true"] { background: #FFFFFF; border: 1px solid #D1D1D1; border-radius: 4px; padding: 1px 4px; font-size: 10.5px; color: #4B5563; min-height: 20px; }
            QToolButton[filterBtn="true"]:checked { background: #E5F0FA; border-color: #0F6CBD; color: #0A4D86; font-weight: 600; }
            QToolButton[presetBtn="true"] { background: #EDEBE9; border: 1px solid #C8C6C4; border-radius: 4px; padding: 1px 4px; font-size: 10px; min-height: 20px; }
            #NumericBar { background-color: rgba(255, 255, 255, 245); border: 1px solid #C8C6C4; border-radius: 10px; }
            #BadgeBlue { background: #E5F0FA; color: #0055CC; border: 1px solid #B4D2EE; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
            #BadgeGreen { background: #DFF6DD; color: #197A31; border: 1px solid #A7E0A3; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
            #BadgeWarn { background: #FFF4CE; color: #995800; border: 1px solid #F2D675; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
        )") + classicChromeQss(false);
    }
#endif
    if (darkTheme) {
        return QStringLiteral(R"(
            QMainWindow, QDialog {
                background-color: #242931;
                color: #E6EAF0;
                font-family: "Microsoft YaHei UI", "Segoe UI", "PingFang SC", "SF Pro Text", sans-serif;
                font-size: 12px;
            }
            QWidget {
                color: #E6EAF0;
                font-family: "Microsoft YaHei UI", "Segoe UI", "PingFang SC", "SF Pro Text", sans-serif;
                font-size: 12px;
            }
            #UnifiedTitleBar {
                background-color: #161B22;
                border-bottom: 1px solid #303846;
                min-height: 36px;
                max-height: 36px;
            }
            #DocTitleLabel {
                color: #E6EAF0; font-weight: 600; font-size: 11.5px;
            }
            #HeaderSep {
                background-color: #364152;
            }
            QToolButton[headerBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 4px;
                color: #DCE3EC; padding: 1px;
            }
            QToolButton[headerBtn="true"]:hover { background: #2B3442; }
            QToolButton[headerBtn="true"]:pressed { background: #374354; }
            QToolButton[winCtrl="true"] {
                background: transparent; border: none; border-radius: 0px;
            }
            QToolButton[winCtrl="true"]:hover { background: #2B3442; }
            QToolButton[winClose="true"] {
                background: transparent; border: none; border-radius: 0px;
            }
            QToolButton[winClose="true"]:hover { background: #C42B1C; }

            #FluentRibbon { background-color: #242931; border-bottom: 1px solid #3D4552; }
            QToolButton[ribbonTab="true"] {
                background: transparent; color: #B4C0D0; border: none;
                border-bottom: 2px solid transparent;
                padding: 0px 8px; font-size: 11.5px; font-weight: 500;
            }
            QToolButton[ribbonTab="true"]:hover {
                color: #FFFFFF; background-color: #252C37;
            }
            QToolButton[ribbonTab="true"]:checked {
                color: #3AA0FF; font-weight: 600;
                border-bottom: 2.5px solid #3AA0FF; background-color: #202630;
            }

            /* Transparent Floating CATIA Spec Tree Overlay */
            #CatiaSpecTreeOverlay {
                background: transparent; border: none;
            }
            QToolButton[specPill="true"] {
                background-color: rgba(28, 34, 43, 195);
                border: 1px solid rgba(111, 168, 220, 120);
                border-radius: 4px;
                color: #EBF1F8; font-size: 11px; font-weight: 600;
                padding: 2px 7px;
            }
            QToolButton[specPill="true"]:hover {
                background-color: rgba(30, 58, 95, 225);
                border-color: #3AA0FF;
            }
            QToolButton[specPill="true"]:checked {
                background-color: rgba(30, 58, 95, 235);
                border-color: #3AA0FF; color: #FFFFFF;
            }
            #SpecTreePropsCard {
                background-color: rgba(28, 34, 43, 222);
                border: 1px solid rgba(62, 74, 92, 220);
                border-radius: 6px;
            }

            /* Slim Right Drawer Rail */
            #RightDrawerRail {
                background-color: #1E232B;
                border-left: 1px solid #364152;
            }
            QToolButton[drawerBtn="true"] {
                background: transparent; border: none; border-left: 2px solid transparent;
                color: #B4C0D0; font-size: 11px; font-weight: 600; padding: 6px 2px;
            }
            QToolButton[drawerBtn="true"]:hover { background: #2A323F; color: #FFFFFF; }
            QToolButton[drawerBtn="true"]:checked {
                background: #1E3A5F; border-left: 2.5px solid #3AA0FF; color: #FFFFFF;
            }
            #RibbonStrip { background-color: #242931; }
            #RibbonGroupLabel { color: #8B97A8; font-size: 10px; padding: 0px 4px; }
            #RibbonSep { background-color: #3D4552; max-width: 1px; min-width: 1px; margin: 5px 3px; }
            QToolButton[ribbonBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 4px;
                padding: 2px 5px; color: #E6EAF0; font-size: 11px;
            }
            QToolButton[ribbonBtn="true"]:hover { background-color: #343C4A; border-color: #4A5568; }
            QToolButton[ribbonBtn="true"]:pressed,
            QToolButton[ribbonBtn="true"]:checked {
                background-color: #1E3A5F; border-color: #3AA0FF; color: #FFFFFF; font-weight: 600;
            }
            QToolButton[ribbonBtn="true"]:disabled { color: #5D6674; }

            /* 12 CATIA Perimeter Toolbars */
            QToolBar[catiaBar="true"] {
                background-color: #242931;
                border: 1px solid #363E4B;
                spacing: 2px;
                padding: 2px;
            }
            QToolBar[catiaBar="true"]::separator {
                background-color: #3D4552; width: 1px; height: 1px; margin: 2px;
            }
            QToolButton[catiaBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 4px;
                padding: 2px; min-width: 24px; min-height: 24px;
            }
            QToolButton[catiaBtn="true"]:hover {
                background-color: #343C4A; border-color: #4E5A6D;
            }
            QToolButton[catiaBtn="true"]:checked {
                background-color: #1E3A5F; border-color: #3AA0FF;
            }

            /* Side Docks & Panels */
            QDockWidget { color: #E6EAF0; font-weight: 600; }
            QDockWidget::title {
                background-color: #1E232B; border-bottom: 1px solid #3D4552; padding: 5px 8px;
            }
            #SidePanel {
                background-color: #242931; border-right: 1px solid #3D4552; border-left: 1px solid #3D4552;
            }
            QGroupBox {
                background-color: #2B313B; border: 1px solid #3D4552; border-radius: 6px;
                margin-top: 9px; padding: 9px 7px 7px 7px; font-weight: 600; color: #E6EAF0;
            }
            QGroupBox::title {
                subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #3AA0FF; font-size: 11px;
            }
            #InspectorTabs::pane { background-color: #242931; border: none; border-top: 1px solid #3D4552; }
            #InspectorTabs > QTabBar::tab {
                background: #1E232B; color: #9AA7B8; padding: 5px 10px; border: none;
                border-bottom: 2px solid transparent; font-weight: 500;
            }
            #InspectorTabs > QTabBar::tab:selected {
                color: #3AA0FF; background: #242931; border-bottom: 2px solid #3AA0FF; font-weight: 600;
            }

            QTreeWidget, QListWidget {
                background-color: #1E232B; border: 1px solid #3D4552; border-radius: 6px;
                outline: none; color: #E6EAF0;
            }
            QTreeWidget::item, QListWidget::item { padding: 3px 4px; border-radius: 3px; }
            QTreeWidget::item:hover, QListWidget::item:hover { background-color: #2E3643; }
            QTreeWidget::item:selected, QListWidget::item:selected {
                background-color: #1E3A5F; color: #FFFFFF;
            }

            QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
                background-color: #1B2028; border: 1px solid #3D4552; border-radius: 4px;
                padding: 2px 6px; min-height: 21px; color: #E6EAF0;
                selection-background-color: #3AA0FF; selection-color: #FFFFFF;
            }
            QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
                border: 1.5px solid #3AA0FF;
            }
            QComboBox QAbstractItemView {
                background-color: #2B313B; border: 1px solid #3D4552; color: #E6EAF0;
                selection-background-color: #1E3A5F;
            }

            QPushButton {
                background-color: #2B313B; border: 1px solid #3D4552; border-radius: 4px;
                padding: 4px 10px; color: #E6EAF0; font-weight: 500;
            }
            QPushButton:hover { background-color: #343C4A; border-color: #5A677A; }
            QPushButton[primary="true"] {
                background-color: #0F6CBD; border-color: #3AA0FF; color: #FFFFFF; font-weight: 600;
            }
            QPushButton[primary="true"]:hover { background-color: #1D7CD0; }
            QPushButton[chip="true"] {
                background-color: #2B313B; border: 1px solid #3D4552; border-radius: 10px;
                padding: 2px 8px; font-size: 11px; color: #E6EAF0;
            }
            QPushButton[chip="true"]:hover { background-color: #1E3A5F; border-color: #3AA0FF; }

            QMenu {
                background-color: #2B313B; border: 1px solid #3D4552; border-radius: 6px;
                padding: 4px; color: #E6EAF0;
            }
            QMenu::item { padding: 5px 18px 5px 26px; border-radius: 4px; }
            QMenu::item:selected { background-color: #1E3A5F; color: #FFFFFF; }
            QMenu::indicator { width: 14px; height: 14px; margin-left: 5px; }
            QMenu::separator { height: 1px; background: #3D4552; margin: 3px 6px; }

            QStatusBar { background-color: #1E232B; border-top: 1px solid #3D4552; }
            QStatusBar::item { border: none; }
            #FilterStatusBar { background-color: transparent; min-height: 28px; }
            QToolButton[filterBtn="true"] {
                background-color: #2B313B; border: 1px solid #3D4552; border-radius: 3px;
                padding: 1px 4px; font-size: 10.5px; color: #9AA7B8; min-height: 20px;
            }
            QToolButton[filterBtn="true"]:checked {
                background-color: #1E3A5F; border-color: #3AA0FF; color: #FFFFFF; font-weight: 600;
            }
            QToolButton[presetBtn="true"] {
                background-color: #242931; border: 1px solid #3D4552; border-radius: 3px;
                padding: 1px 5px; font-size: 10px; color: #C9D3DF; min-height: 20px;
            }
            QToolButton[presetBtn="true"]:hover { background-color: #1E3A5F; border-color: #3AA0FF; color: #FFFFFF; }

            #NumericBar {
                background-color: rgba(36, 41, 49, 238);
                border: 1px solid #3D4552; border-radius: 8px;
            }
            QProgressBar {
                background-color: #1B2028; border: 1px solid #3D4552; border-radius: 5px;
                height: 14px; color: #FFFFFF; font-size: 10px; font-weight: 600; text-align: center;
            }
            QProgressBar::chunk { background-color: #3AA0FF; border-radius: 4px; }

            #BadgeBlue {
                background-color: #1E3A5F; color: #7CC4FF; border: 1px solid #3AA0FF;
                border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            #BadgeGreen {
                background-color: #163829; color: #4EC994; border: 1px solid #2E8B63;
                border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            #BadgeWarn {
                background-color: #423115; color: #F2B84B; border: 1px solid #B58124;
                border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            QScrollBar:vertical { background: transparent; width: 7px; margin: 0; }
            QScrollBar::handle:vertical { background: #3D4552; border-radius: 3px; min-height: 22px; }
            QScrollBar::handle:vertical:hover { background: #586578; }
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
            QScrollBar:horizontal { background: transparent; height: 7px; margin: 0; }
            QScrollBar::handle:horizontal { background: #3D4552; border-radius: 3px; min-width: 22px; }
            QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
            #NestingTabs::pane { background: #2B313B; border: 1px solid #3D4552; border-radius: 6px; }
            #NestingTabs > QTabBar::tab {
                background: #1E232B; border: 1px solid #3D4552; padding: 5px 12px; color: #9AA7B8;
            }
            #NestingTabs > QTabBar::tab:selected {
                background: #2B313B; color: #3AA0FF; font-weight: 600; border-top: 2px solid #3AA0FF;
            }
        )") + classicChromeQss(true);
    }

    // Crisp Office 365 Fluent Light Theme
    return QStringLiteral(R"(
        QMainWindow, QDialog, QWidget {
            background-color: #F3F2F1; color: #1B1A19;
            font-family: "Microsoft YaHei UI", "Segoe UI", "PingFang SC", "SF Pro Text", sans-serif;
            font-size: 12px;
        }
        #UnifiedTitleBar { background-color: #0F6CBD; border-bottom: 1px solid #0B5394; min-height: 36px; max-height: 36px; }
        #UnifiedTitleBar QLabel { background: transparent; color: #FFFFFF; }
        #DocTitleLabel { background: transparent; color: #FFFFFF; font-weight: 600; font-size: 11.5px; }
        #HeaderSep { background-color: rgba(255,255,255,71); }
        QToolButton[headerBtn="true"] { background: transparent; border: none; color: #FFFFFF; padding: 1px; border-radius: 4px; }
        QToolButton[headerBtn="true"]:hover { background: rgba(255,255,255,46); }
        QToolButton[winCtrl="true"] { background: transparent; border: none; }
        QToolButton[winCtrl="true"]:hover { background: rgba(255,255,255,46); }
        QToolButton[winClose="true"] { background: transparent; border: none; }
        QToolButton[winClose="true"]:hover { background: #C42B1C; }
        #FluentRibbon { background-color: #F3F2F1; border-bottom: 1px solid #D1D1D1; }
        QToolButton[ribbonTab="true"] {
            background: transparent; color: rgba(255,255,255,224); border: none; border-bottom: 2.5px solid transparent;
            padding: 0px 8px; font-size: 11.5px; font-weight: 500;
        }
        QToolButton[ribbonTab="true"]:hover { color: #FFFFFF; background: rgba(255,255,255,31); }
        QToolButton[ribbonTab="true"]:checked {
            color: #FFFFFF; font-weight: 600; border-bottom: 2.5px solid #FFFFFF; background: rgba(255,255,255,46);
        }
        #CatiaSpecTreeOverlay { background: transparent; border: none; }
        QToolButton[specPill="true"] {
            background-color: rgba(255,255,255,215); border: 1px solid #C8C6C4;
            border-radius: 4px; color: #1B1A19; font-size: 11px; font-weight: 600; padding: 2px 7px;
        }
        QToolButton[specPill="true"]:checked { background-color: #E5F0FA; border-color: #0F6CBD; color: #0A4D86; }
        #SpecTreePropsCard { background-color: rgba(255,255,255,235); border: 1px solid #C8C6C4; border-radius: 6px; }
        #RightDrawerRail { background-color: #F3F2F1; border-left: 1px solid #D1D1D1; }
        QToolButton[drawerBtn="true"] {
            background: transparent; border: none; border-left: 2px solid transparent;
            color: #323130; font-size: 11px; font-weight: 600; padding: 6px 2px;
        }
        QToolButton[drawerBtn="true"]:hover { background: #E5F0FA; color: #0F6CBD; }
        QToolButton[drawerBtn="true"]:checked { background: #CFE4F7; border-left: 2.5px solid #0F6CBD; color: #0A4D86; }
        #RibbonStrip { background-color: #FAF9F8; }
        #RibbonGroupLabel { color: #605E5C; font-size: 10px; }
        #RibbonSep { background-color: #E1DFDD; max-width: 1px; min-width: 1px; margin: 5px 3px; }
        QToolButton[ribbonBtn="true"] {
            background: transparent; border: 1px solid transparent; border-radius: 4px;
            padding: 2px 5px; color: #1B1A19; font-size: 11px;
        }
        QToolButton[ribbonBtn="true"]:hover { background: #E8F1FA; border-color: #B4D2EE; }
        QToolButton[ribbonBtn="true"]:checked { background: #CFE4F7; border-color: #0F6CBD; color: #0A4D86; font-weight: 600; }
        QToolBar[catiaBar="true"] { background: #FAF9F8; border: 1px solid #E1DFDD; spacing: 2px; padding: 2px; }
        QToolButton[catiaBtn="true"] { background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 2px; min-width: 24px; min-height: 24px; }
        QToolButton[catiaBtn="true"]:hover { background: #E8F1FA; border-color: #B4D2EE; }
        QToolButton[catiaBtn="true"]:checked { background: #CFE4F7; border-color: #0F6CBD; }
        #SidePanel { background-color: #FAF9F8; border-right: 1px solid #E1DFDD; border-left: 1px solid #E1DFDD; }
        QGroupBox { background: #FFFFFF; border: 1px solid #E1DFDD; border-radius: 6px; margin-top: 9px; padding: 9px 7px 7px 7px; font-weight: 600; }
        QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #0F6CBD; font-size: 11px; }
        #InspectorTabs::pane { background: #FAF9F8; border: none; border-top: 1px solid #E1DFDD; }
        #InspectorTabs > QTabBar::tab { background: #F3F2F1; color: #605E5C; padding: 5px 10px; border: none; border-bottom: 2px solid transparent; }
        #InspectorTabs > QTabBar::tab:selected { color: #0F6CBD; background: #FFFFFF; border-bottom: 2px solid #0F6CBD; font-weight: 600; }
        QTreeWidget, QListWidget { background: #FFFFFF; border: 1px solid #E1DFDD; border-radius: 6px; }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { background: #FFFFFF; border: 1px solid #C8C6C4; border-radius: 4px; padding: 2px 6px; min-height: 21px; }
        QPushButton { background: #FFFFFF; border: 1px solid #C8C6C4; border-radius: 4px; padding: 4px 10px; }
        QPushButton[primary="true"] { background: #0F6CBD; border-color: #0F6CBD; color: #FFFFFF; font-weight: 600; }
        QStatusBar { background: #F3F2F1; border-top: 1px solid #D1D1D1; }
        QStatusBar::item { border: none; }
        #FilterStatusBar { background: transparent; min-height: 28px; }
        QToolButton[filterBtn="true"] { background: #FFFFFF; border: 1px solid #D1D1D1; border-radius: 3px; padding: 1px 4px; font-size: 10.5px; color: #605E5C; min-height: 20px; }
        QToolButton[filterBtn="true"]:checked { background: #E5F0FA; border-color: #0F6CBD; color: #0A4D86; font-weight: 600; }
        QToolButton[presetBtn="true"] { background: #EDEBE9; border: 1px solid #C8C6C4; border-radius: 3px; padding: 1px 5px; font-size: 10px; min-height: 20px; }
        #NumericBar { background: rgba(255,255,255,245); border: 1px solid #C8C6C4; border-radius: 8px; }
        #BadgeBlue { background: #E5F0FA; color: #0F6CBD; border: 1px solid #B4D2EE; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
        #BadgeGreen { background: #DFF6DD; color: #107C10; border: 1px solid #A7E0A3; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
        #BadgeWarn { background: #FFF4CE; color: #8A5300; border: 1px solid #F2D675; border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
        QScrollBar:vertical { background: transparent; width: 7px; margin: 0; }
        QScrollBar::handle:vertical { background: #C2C8D1; border-radius: 3px; min-height: 22px; }
        QScrollBar::handle:vertical:hover { background: #9AA4B2; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar:horizontal { background: transparent; height: 6px; margin: 0; }
        QScrollBar::handle:horizontal { background: #C2C8D1; border-radius: 3px; min-width: 22px; }
        QScrollBar::handle:horizontal:hover { background: #9AA4B2; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
    )") + classicChromeQss(false);
}

} // namespace pds::ui
