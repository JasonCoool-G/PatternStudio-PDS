#include "pds_ui/fluent_theme.hpp"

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

QString iconSvgBody(const QString& name, const QString& c) {
    const QString accent = "#3AA0FF";
    const QString danger = "#FF6B6B";
    const QString ok = "#4EC994";
    const QString warn = "#F2B84B";

    if (name == "new_doc") {
        return QString("<path d='M6 3h8l4 4v14H6V3z' fill='none' stroke='%1' stroke-width='1.7' stroke-linejoin='round'/>"
                       "<path d='M14 3v4h4' fill='none' stroke='%1' stroke-width='1.7' stroke-linejoin='round'/>"
                       "<path d='M12 11v6M9 14h6' stroke='%2' stroke-width='1.8' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "import_dxf") {
        return QString("<path d='M5 4h9l5 5v11H5V4z' fill='none' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>"
                       "<path d='M14 4v5h5' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M12 17V10m0 0l-3 3m3-3l3 3' fill='none' stroke='%2' stroke-width='1.9' stroke-linecap='round' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "open_file") {
        return QString("<path d='M3 7a2 2 0 0 1 2-2h5l2 2h7a2 2 0 0 1 2 2v1H3V7z' fill='%2' fill-opacity='0.22' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>"
                       "<path d='M3 10h18l-1.8 9H4.8L3 10z' fill='none' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "save") {
        return QString("<path d='M5 4h11l3 3v13H5V4z' fill='none' stroke='%1' stroke-width='1.7' stroke-linejoin='round'/>"
                       "<rect x='8' y='4' width='6' height='5' fill='%2' fill-opacity='0.25' stroke='%2' stroke-width='1.3'/>"
                       "<rect x='8' y='13' width='8' height='7' fill='none' stroke='%1' stroke-width='1.5'/>").arg(c, accent);
    }
    if (name == "save_as") {
        return QString("<path d='M4 4h10l3 3v6m-13-9v15h8' fill='none' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>"
                       "<rect x='7' y='4' width='5' height='4' fill='none' stroke='%1' stroke-width='1.3'/>"
                       "<path d='M14 19l5.5-5.5 2 2L16 21h-2v-2z' fill='%2' fill-opacity='0.25' stroke='%2' stroke-width='1.5' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "sample") {
        return QString("<rect x='3.5' y='3.5' width='7' height='7' rx='1.5' fill='%2' fill-opacity='0.22' stroke='%2' stroke-width='1.6'/>"
                       "<rect x='13.5' y='3.5' width='7' height='7' rx='1.5' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<rect x='3.5' y='13.5' width='7' height='7' rx='1.5' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<rect x='13.5' y='13.5' width='7' height='7' rx='1.5' fill='none' stroke='%1' stroke-width='1.6'/>").arg(c, accent);
    }
    if (name == "undo") {
        return QString("<path d='M9 6L4 11l5 5' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>"
                       "<path d='M4 11h10a5 5 0 0 1 0 10h-2' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round'/>").arg(c);
    }
    if (name == "redo") {
        return QString("<path d='M15 6l5 5-5 5' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>"
                       "<path d='M20 11H10a5 5 0 0 0 0 10h2' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round'/>").arg(c);
    }
    if (name == "export_dxf") {
        return QString("<path d='M5 4h9l5 5v11H5V4z' fill='none' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>"
                       "<path d='M12 10v7m0 0l-3-3m3 3l3-3' fill='none' stroke='%2' stroke-width='1.9' stroke-linecap='round' stroke-linejoin='round'/>").arg(c, ok);
    }
    if (name == "export_plt") {
        return QString("<rect x='3' y='7' width='18' height='9' rx='1.5' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M7 7V3h10v4' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<rect x='7' y='13' width='10' height='8' fill='none' stroke='%2' stroke-width='1.5'/>"
                       "<path d='M9.5 16h5M9.5 18.5h3.5' stroke='%2' stroke-width='1.4' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "fit_all") {
        return QString("<path d='M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>"
                       "<rect x='8' y='8' width='8' height='8' rx='1' fill='%2' fill-opacity='0.22' stroke='%2' stroke-width='1.5'/>").arg(c, accent);
    }
    if (name == "select") {
        return QString("<path d='M6 3l12 9.5-5.2.9L16 20l-2.6 1.2-3.2-6.5L6 18V3z' fill='%2' fill-opacity='0.22' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "move_point") {
        return QString("<path d='M5 17L17 5' stroke='%1' stroke-width='1.6' stroke-dasharray='2.5 2'/>"
                       "<circle cx='5.5' cy='17.5' r='2.5' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<circle cx='17.5' cy='5.5' r='3' fill='%2' stroke='%2' stroke-width='1.5'/>").arg(c, accent);
    }
    if (name == "multi_move") {
        return QString("<rect x='3.5' y='3.5' width='14' height='14' rx='1.5' fill='%2' fill-opacity='0.18' stroke='%2' stroke-width='1.5' stroke-dasharray='3 2'/>"
                       "<circle cx='7.5' cy='7.5' r='1.8' fill='%2'/>"
                       "<circle cx='13.5' cy='10.5' r='1.8' fill='%2'/>"
                       "<path d='M16 16l4.5 4.5m0 0v-3.5m0 3.5h-3.5' stroke='%1' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "delete") {
        return QString("<path d='M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13' fill='none' stroke='%1' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round'/>"
                       "<path d='M10 11v5M14 11v5' stroke='%1' stroke-width='1.5' stroke-linecap='round'/>").arg(danger);
    }
    if (name == "add_point") {
        return QString("<path d='M3 16L12 7l9 9' fill='none' stroke='%1' stroke-width='1.7' stroke-linecap='round'/>"
                       "<circle cx='12' cy='7' r='3' fill='none' stroke='%2' stroke-width='1.8'/>"
                       "<path d='M12 13v7M8.5 16.5h7' stroke='%2' stroke-width='1.8' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "toggle_curve") {
        return QString("<path d='M4 18C4 9 11 5 20 6' fill='none' stroke='%2' stroke-width='1.9' stroke-linecap='round'/>"
                       "<circle cx='12' cy='8.5' r='2.8' fill='none' stroke='%2' stroke-width='1.7'/>"
                       "<rect x='3' y='16' width='4' height='4' fill='%1'/>").arg(c, accent);
    }
    if (name == "arc") {
        return QString("<path d='M4 18A12 12 0 0 1 20 18' fill='none' stroke='%2' stroke-width='1.9' stroke-linecap='round'/>"
                       "<circle cx='4' cy='18' r='2' fill='%1'/><circle cx='12' cy='7.5' r='2.2' fill='%2'/><circle cx='20' cy='18' r='2' fill='%1'/>").arg(c, accent);
    }
    if (name == "round_corner") {
        return QString("<path d='M5 19V11a6 6 0 0 1 6-6h8' fill='none' stroke='%2' stroke-width='2' stroke-linecap='round'/>"
                       "<path d='M5 5h4M5 5v4' fill='none' stroke='%1' stroke-width='1.3' stroke-dasharray='2 2'/>").arg(c, accent);
    }
    if (name == "move_prop") {
        return QString("<path d='M4 18C8 8 16 8 20 18' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M4 12C8 4 16 4 20 12' fill='none' stroke='%2' stroke-width='1.7' stroke-dasharray='2.5 2'/>"
                       "<path d='M12 10V5m0 0l-2 2m2-2l2 2' stroke='%2' stroke-width='1.6' stroke-linecap='round' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "move_parallel") {
        return QString("<path d='M4 17h16' stroke='%1' stroke-width='1.8' stroke-linecap='round'/>"
                       "<path d='M4 8h16' stroke='%2' stroke-width='1.8' stroke-linecap='round' stroke-dasharray='3 2'/>"
                       "<path d='M12 16V9m0 0l-2.5 2.5M12 9l2.5 2.5' stroke='%2' stroke-width='1.5' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "slide_point") {
        return QString("<path d='M3 16c5-8 13-8 18 0' fill='none' stroke='%1' stroke-width='1.7'/>"
                       "<circle cx='12' cy='10' r='3' fill='%2'/>"
                       "<path d='M6 10h2.5M15.5 10H18' stroke='%2' stroke-width='1.6' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "align_points") {
        return QString("<path d='M4 12h16' stroke='%2' stroke-width='1.7' stroke-dasharray='3 2'/>"
                       "<circle cx='7' cy='12' r='2.3' fill='%2'/><circle cx='12' cy='12' r='2.3' fill='%2'/><circle cx='17' cy='12' r='2.3' fill='%2'/>").arg(accent);
    }
    if (name == "seam") {
        return QString("<rect x='4' y='4' width='16' height='16' rx='2' fill='none' stroke='%1' stroke-width='1.7'/>"
                       "<rect x='7.5' y='7.5' width='9' height='9' rx='1' fill='%2' fill-opacity='0.2' stroke='%2' stroke-width='1.6' stroke-dasharray='2.5 1.8'/>").arg(c, accent);
    }
    if (name == "internal_seam") {
        return QString("<rect x='3' y='3' width='18' height='18' rx='2' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<rect x='6.5' y='6.5' width='11' height='11' rx='1.5' fill='%2' fill-opacity='0.22' stroke='%2' stroke-width='1.5' stroke-dasharray='2.5 1.8'/>"
                       "<rect x='9.5' y='9.5' width='5' height='5' rx='0.6' fill='none' stroke='%1' stroke-width='1.3'/>").arg(c, warn);
    }
    if (name == "remove_seam") {
        return QString("<rect x='4' y='4' width='16' height='16' rx='2' fill='none' stroke='%1' stroke-width='1.5' stroke-dasharray='2.5 2'/>"
                       "<path d='M8 8l8 8M16 8l-8 8' stroke='%2' stroke-width='1.9' stroke-linecap='round'/>").arg(c, danger);
    }
    if (name == "swap_sew_cut") {
        return QString("<path d='M5 8h11m0 0l-3-3m3 3l-3 3' fill='none' stroke='%2' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>"
                       "<path d='M19 16H8m0 0l3-3m-3 3l3 3' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "toggle_sew_cut") {
        return QString("<rect x='3.5' y='3.5' width='17' height='17' rx='2' fill='none' stroke='%1' stroke-width='1.7'/>"
                       "<rect x='7.5' y='7.5' width='9' height='9' rx='1' fill='%2' fill-opacity='0.22' stroke='%2' stroke-width='1.5' stroke-dasharray='2.5 1.8'/>"
                       "<path d='M12 5v2.5M12 16.5V19' stroke='%2' stroke-width='1.5' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "show_seam") {
        return QString("<path d='M2.5 12S6.5 6 12 6s9.5 6 9.5 6-4 6-9.5 6-9.5-6-9.5-6z' fill='none' stroke='%1' stroke-width='1.7'/>"
                       "<circle cx='12' cy='12' r='3' fill='%2' fill-opacity='0.25' stroke='%2' stroke-width='1.6'/>").arg(c, accent);
    }
    if (name == "notch") {
        return QString("<path d='M3 14h6l3-6 3 6h6' fill='none' stroke='%1' stroke-width='1.8' stroke-linejoin='round' stroke-linecap='round'/>"
                       "<circle cx='12' cy='8' r='1.8' fill='%2'/>").arg(c, warn);
    }
    if (name == "notch_point") {
        return QString("<path d='M3 15h6l3-6 3 6h6' fill='none' stroke='%1' stroke-width='1.8' stroke-linejoin='round'/>"
                       "<rect x='10' y='13' width='4' height='4' fill='%2'/>").arg(c, accent);
    }
    if (name == "drill") {
        return QString("<circle cx='12' cy='12' r='6.5' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<circle cx='12' cy='12' r='2' fill='%2'/>"
                       "<path d='M12 2.5v4M12 17.5v4M2.5 12h4M17.5 12h4' stroke='%1' stroke-width='1.4' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "internal_line") {
        return QString("<rect x='3.5' y='4.5' width='17' height='15' rx='1.5' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<path d='M7 15l10-6' stroke='%2' stroke-width='2' stroke-linecap='round'/>"
                       "<circle cx='7' cy='15' r='1.6' fill='%2'/><circle cx='17' cy='9' r='1.6' fill='%2'/>").arg(c, accent);
    }
    if (name == "parallel_internal") {
        return QString("<rect x='3.5' y='4.5' width='17' height='15' rx='1.5' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<path d='M6.5 9.5h11' stroke='%1' stroke-width='1.5'/>"
                       "<path d='M6.5 14.5h11' stroke='%2' stroke-width='1.9' stroke-dasharray='3 1.8'/>").arg(c, accent);
    }
    if (name == "extend_internal") {
        return QString("<path d='M19 4v16' stroke='%1' stroke-width='1.8'/>"
                       "<path d='M4 12h9' stroke='%1' stroke-width='1.8'/>"
                       "<path d='M13 12h6m0 0l-3-2.5m3 2.5l-3 2.5' stroke='%2' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "internal_circle") {
        return QString("<rect x='3.5' y='4' width='17' height='16' rx='1.5' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<circle cx='12' cy='12' r='5' fill='%2' fill-opacity='0.2' stroke='%2' stroke-width='1.8'/>").arg(c, accent);
    }
    if (name == "dart") {
        return QString("<path d='M4 5h16' stroke='%1' stroke-width='1.8'/>"
                       "<path d='M7 5l5 14 5-14' fill='%2' fill-opacity='0.2' stroke='%2' stroke-width='1.8' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "pleat") {
        return QString("<path d='M4 5h16' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M4 19l4-14 4 14 4-14 4 14' fill='none' stroke='%2' stroke-width='1.7' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "fullness") {
        return QString("<path d='M12 4v16' stroke='%2' stroke-width='1.5' stroke-dasharray='2.5 2'/>"
                       "<path d='M4 6l5 12h6l5-12' fill='%2' fill-opacity='0.2' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>"
                       "<path d='M8 10H4.5M16 10h3.5' stroke='%2' stroke-width='1.6' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "text") {
        return QString("<path d='M5 6h14M12 6v13M9 19h6' stroke='%1' stroke-width='1.9' stroke-linecap='round'/>").arg(c);
    }
    if (name == "cut") {
        return QString("<circle cx='6.5' cy='7' r='2.8' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<circle cx='6.5' cy='17' r='2.8' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M8.8 8.5L20 17M8.8 15.5L20 7' stroke='%2' stroke-width='1.8' stroke-linecap='round'/>").arg(c, danger);
    }
    if (name == "cut_internal") {
        return QString("<rect x='4' y='4' width='16' height='16' rx='1.5' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<path d='M4 15L20 9' stroke='%2' stroke-width='2' stroke-dasharray='3 2'/>").arg(c, danger);
    }
    if (name == "join") {
        return QString("<rect x='3' y='5' width='7.5' height='14' rx='1' fill='%2' fill-opacity='0.2' stroke='%1' stroke-width='1.6'/>"
                       "<rect x='13.5' y='5' width='7.5' height='14' rx='1' fill='%2' fill-opacity='0.2' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M10.5 12h3' stroke='%2' stroke-width='2.2'/>").arg(c, accent);
    }
    if (name == "half_fold") {
        return QString("<path d='M12 4v16' stroke='%2' stroke-width='1.8' stroke-dasharray='3 2'/>"
                       "<path d='M12 5h7v14h-7' fill='%2' fill-opacity='0.22' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>"
                       "<path d='M12 5H5v14h7' fill='none' stroke='%1' stroke-width='1.2' stroke-dasharray='2 2'/>").arg(c, accent);
    }
    if (name == "unfold") {
        return QString("<path d='M12 4v16' stroke='%1' stroke-width='1.5' stroke-dasharray='3 2'/>"
                       "<rect x='4' y='6' width='16' height='12' rx='1' fill='%2' fill-opacity='0.2' stroke='%2' stroke-width='1.7'/>").arg(c, accent);
    }
    if (name == "build_piece") {
        return QString("<path d='M5 18V7l7-3 7 3v11l-7 3-7-3z' fill='%1' fill-opacity='0.2' stroke='%1' stroke-width='1.7' stroke-linejoin='round'/>"
                       "<path d='M12 9v6M9 12h6' stroke='%1' stroke-width='1.8' stroke-linecap='round'/>").arg(accent);
    }
    if (name == "rect_piece") {
        return QString("<rect x='4' y='5' width='16' height='14' rx='1.5' fill='%1' fill-opacity='0.2' stroke='%1' stroke-width='1.8'/>").arg(accent);
    }
    if (name == "circle_piece") {
        return QString("<circle cx='12' cy='12' r='7.5' fill='%1' fill-opacity='0.2' stroke='%1' stroke-width='1.8'/>").arg(accent);
    }
    if (name == "cleanup") {
        return QString("<path d='M4 17l5-5 4 4 7-8' fill='none' stroke='%1' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round'/>"
                       "<circle cx='9' cy='12' r='2' fill='%2'/><circle cx='13' cy='16' r='2' fill='%3'/>").arg(c, accent, danger);
    }
    if (name == "rotate") {
        return QString("<path d='M18.5 12a6.5 6.5 0 1 1-2-4.7' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round'/>"
                       "<path d='M16.5 3.5v4h-4' fill='none' stroke='%2' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "flip_h") {
        return QString("<path d='M12 3v18' stroke='%1' stroke-width='1.5' stroke-dasharray='2.5 2'/>"
                       "<path d='M4 17L9.5 7v10H4z' fill='%2' fill-opacity='0.28' stroke='%2' stroke-width='1.5' stroke-linejoin='round'/>"
                       "<path d='M20 17l-5.5-10v10H20z' fill='none' stroke='%1' stroke-width='1.5' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "flip_v") {
        return QString("<path d='M3 12h18' stroke='%1' stroke-width='1.5' stroke-dasharray='2.5 2'/>"
                       "<path d='M7 4l10 5.5H7V4z' fill='%2' fill-opacity='0.28' stroke='%2' stroke-width='1.5' stroke-linejoin='round'/>"
                       "<path d='M7 20l10-5.5H7V20z' fill='none' stroke='%1' stroke-width='1.5' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "grainline") {
        return QString("<path d='M4 12h16' stroke='%1' stroke-width='1.9' stroke-linecap='round'/>"
                       "<path d='M7.5 8.5L4 12l3.5 3.5M16.5 8.5L20 12l-3.5 3.5' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>").arg(accent);
    }
    if (name == "vertical_grain") {
        return QString("<path d='M12 4v16' stroke='%1' stroke-width='1.9' stroke-linecap='round'/>"
                       "<path d='M8.5 7.5L12 4l3.5 3.5M8.5 16.5L12 20l3.5-3.5' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>").arg(accent);
    }
    if (name == "align_grain") {
        return QString("<path d='M12 4v16' stroke='%2' stroke-width='1.8' stroke-linecap='round'/>"
                       "<path d='M9 7l3-3 3 3M9 17l3 3 3-3' fill='none' stroke='%2' stroke-width='1.6' stroke-linecap='round'/>"
                       "<rect x='5' y='8' width='14' height='8' rx='1' fill='none' stroke='%1' stroke-width='1.4'/>").arg(c, accent);
    }
    if (name == "reset_grain") {
        return QString("<path d='M5 12h14' stroke='%1' stroke-width='1.7' stroke-dasharray='3 2'/>"
                       "<circle cx='12' cy='12' r='3.5' fill='%2' fill-opacity='0.25' stroke='%2' stroke-width='1.6'/>").arg(c, accent);
    }
    if (name == "restore_pos") {
        return QString("<path d='M4 12a8 8 0 1 1 2.4 5.7' fill='none' stroke='%1' stroke-width='1.7' stroke-linecap='round'/>"
                       "<path d='M4 17.5v-4.5h4.5' fill='none' stroke='%2' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>"
                       "<circle cx='12' cy='12' r='2' fill='%2'/>").arg(c, accent);
    }
    if (name == "measure") {
        return QString("<rect x='3' y='8' width='18' height='8' rx='1' fill='%2' fill-opacity='0.18' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M7 8v3.5M10.5 8v2.5M14 8v3.5M17.5 8v2.5' stroke='%2' stroke-width='1.5' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "compare") {
        return QString("<path d='M4 8h11' stroke='%1' stroke-width='2' stroke-linecap='round'/>"
                       "<path d='M4 16h16' stroke='%2' stroke-width='2' stroke-linecap='round'/>"
                       "<circle cx='15' cy='8' r='1.7' fill='%1'/><circle cx='20' cy='16' r='1.7' fill='%2'/>").arg(c, ok);
    }
    if (name == "lengths") {
        return QString("<path d='M4 16L18 6' stroke='%1' stroke-width='1.8'/>"
                       "<rect x='7' y='11.5' width='12' height='7' rx='2' fill='none' stroke='%2' stroke-width='1.4'/>"
                       "<path d='M9.5 15h7' stroke='%2' stroke-width='1.5' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "walk") {
        return QString("<path d='M3 16c4-6 10-6 18 0' fill='none' stroke='%1' stroke-width='1.7'/>"
                       "<path d='M8 5l7 5-5 4-4-6 2-3z' fill='%2' fill-opacity='0.28' stroke='%2' stroke-width='1.6' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "walk_dir") {
        return QString("<path d='M5 10h14l-3.5-3.5M19 14H5l3.5 3.5' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/>").arg(accent);
    }
    if (name == "diff") {
        return QString("<rect x='4' y='4' width='11' height='12' rx='1' fill='none' stroke='%1' stroke-width='1.5' stroke-dasharray='2.5 2'/>"
                       "<rect x='9' y='8' width='11' height='12' rx='1' fill='%2' fill-opacity='0.22' stroke='%2' stroke-width='1.7'/>").arg(warn, accent);
    }
    if (name == "nesting") {
        return QString("<rect x='3' y='4' width='18' height='16' rx='1.5' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<rect x='5' y='6' width='7' height='6' rx='0.8' fill='%2' fill-opacity='0.28' stroke='%2' stroke-width='1.4'/>"
                       "<rect x='13.2' y='6' width='5.8' height='12' rx='0.8' fill='%3' fill-opacity='0.28' stroke='%3' stroke-width='1.4'/>"
                       "<rect x='5' y='13.2' width='7' height='4.8' rx='0.8' fill='%4' fill-opacity='0.28' stroke='%4' stroke-width='1.4'/>").arg(c, accent, ok, warn);
    }
    if (name == "copy") {
        return QString("<rect x='8' y='8' width='11' height='12' rx='1.5' fill='%2' fill-opacity='0.2' stroke='%2' stroke-width='1.6'/>"
                       "<path d='M6 16H5a1 1 0 0 1-1-1V5a1 1 0 0 1 1-1h9a1 1 0 0 1 1 1v1' fill='none' stroke='%1' stroke-width='1.5'/>").arg(c, accent);
    }
    if (name == "paste") {
        return QString("<rect x='5' y='5' width='14' height='15' rx='1.5' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<rect x='8.5' y='3' width='7' height='4' rx='1' fill='%2' fill-opacity='0.28' stroke='%2' stroke-width='1.5'/>"
                       "<path d='M8.5 11.5h7M8.5 15h5' stroke='%2' stroke-width='1.5' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "arrange") {
        return QString("<rect x='3.5' y='3.5' width='7' height='9' rx='1' fill='%2' fill-opacity='0.22' stroke='%2' stroke-width='1.5'/>"
                       "<rect x='13' y='3.5' width='7.5' height='5' rx='1' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<rect x='13' y='11' width='7.5' height='9.5' rx='1' fill='%2' fill-opacity='0.18' stroke='%2' stroke-width='1.5'/>"
                       "<rect x='3.5' y='15' width='7' height='5.5' rx='1' fill='none' stroke='%1' stroke-width='1.5'/>").arg(c, accent);
    }
    if (name == "palette") {
        return QString("<path d='M12 3a9 9 0 1 0 0 18c1.7 0 2.5-1 2.5-2.2 0-.6-.2-1.1-.6-1.6-.4-.4-.6-1-.6-1.5 0-1.2 1-2.2 2.2-2.2H18a3 3 0 0 0 3-3A8.5 8.5 0 0 0 12 3z' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<circle cx='8' cy='10' r='1.6' fill='%2'/><circle cx='12' cy='7.5' r='1.6' fill='%3'/><circle cx='16' cy='10' r='1.6' fill='%4'/>").arg(c, accent, ok, warn);
    }
    if (name == "cursor_hint") {
        return QString("<path d='M4 4l9 6-4 1-2 4L4 4z' fill='%2' fill-opacity='0.25' stroke='%1' stroke-width='1.5' stroke-linejoin='round'/>"
                       "<rect x='12' y='13' width='9' height='6' rx='2' fill='none' stroke='%2' stroke-width='1.5'/>"
                       "<path d='M14.5 16h4' stroke='%2' stroke-width='1.4' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "toolbar_layout") {
        return QString("<rect x='3' y='4' width='18' height='16' rx='2' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<path d='M3 8h18M3 16h18M7 8v8M17 8v8' stroke='%2' stroke-width='1.5'/>").arg(c, accent);
    }
    if (name == "collapse_up") {
        return QString("<path d='M6 15l6-6 6 6' fill='none' stroke='%1' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'/>").arg(c);
    }
    if (name == "expand_down") {
        return QString("<path d='M6 9l6 6 6-6' fill='none' stroke='%1' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'/>").arg(c);
    }
    if (name == "win_min") {
        return QString("<path d='M5 12h14' stroke='%1' stroke-width='1.8' stroke-linecap='round'/>").arg(c);
    }
    if (name == "win_max") {
        return QString("<rect x='5.5' y='5.5' width='13' height='13' rx='1.5' fill='none' stroke='%1' stroke-width='1.7'/>").arg(c);
    }
    if (name == "win_restore") {
        return QString("<rect x='5' y='8.5' width='10.5' height='10.5' rx='1.2' fill='none' stroke='%1' stroke-width='1.5'/>"
                       "<path d='M8.5 8.5V5.5h10.5V16h-3.5' fill='none' stroke='%1' stroke-width='1.5'/>").arg(c);
    }
    if (name == "win_close") {
        return QString("<path d='M6 6l12 12M18 6L6 18' stroke='%1' stroke-width='1.8' stroke-linecap='round'/>").arg(c);
    }
    if (name == "help") {
        return QString("<circle cx='12' cy='12' r='8.5' fill='%1' fill-opacity='0.16' stroke='%1' stroke-width='1.7'/>"
                       "<path d='M9.5 9.5a2.5 2.5 0 0 1 5 .3c0 1.7-2.5 2-2.5 3.7' fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round'/>"
                       "<circle cx='12' cy='17' r='1.1' fill='%1'/>").arg(accent);
    }
    if (name == "tour") {
        return QString("<path d='M12 3l2.5 5.2 5.7.8-4.1 4 1 5.7-5.1-2.7-5.1 2.7 1-5.7-4.1-4 5.7-.8L12 3z' fill='%1' fill-opacity='0.24' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>").arg(accent);
    }
    if (name == "keyboard") {
        return QString("<rect x='3' y='6' width='18' height='12' rx='2' fill='none' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M7 10h2M11 10h2M15 10h2M7 14h10' stroke='%2' stroke-width='1.6' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "theme_light") {
        return QString("<circle cx='12' cy='12' r='4.5' fill='%1' fill-opacity='0.24' stroke='%1' stroke-width='1.6'/>"
                       "<path d='M12 3v2.5M12 18.5V21M3 12h2.5M18.5 12H21M5.6 5.6l1.8 1.8M16.6 16.6l1.8 1.8M18.4 5.6l-1.8 1.8M7.4 16.6l-1.8 1.8' stroke='%1' stroke-width='1.6' stroke-linecap='round'/>").arg(warn);
    }
    if (name == "theme_dark") {
        return QString("<path d='M19 14.5A7.5 7.5 0 0 1 9.5 5a7.5 7.5 0 1 0 9.5 9.5z' fill='%2' fill-opacity='0.24' stroke='%1' stroke-width='1.6' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "history") {
        return QString("<path d='M4 12a8 8 0 1 0 2.3-5.6L4 8.5' fill='none' stroke='%1' stroke-width='1.7' stroke-linecap='round'/>"
                       "<path d='M4 4.5v4h4' fill='none' stroke='%1' stroke-width='1.7' stroke-linecap='round'/>"
                       "<path d='M12 8v4.5l3 1.8' fill='none' stroke='%2' stroke-width='1.7' stroke-linecap='round'/>").arg(c, accent);
    }
    if (name == "layers") {
        return QString("<path d='M12 4l9 4.5-9 4.5-9-4.5L12 4z' fill='%2' fill-opacity='0.22' stroke='%2' stroke-width='1.6' stroke-linejoin='round'/>"
                       "<path d='M3 12.5l9 4.5 9-4.5M3 16.5l9 4.5 9-4.5' fill='none' stroke='%1' stroke-width='1.5' stroke-linejoin='round'/>").arg(c, accent);
    }
    if (name == "brand") {
        return QString("<rect x='2' y='2' width='20' height='20' rx='5' fill='%1'/>"
                       "<path d='M7 17V7h5.2a3.3 3.3 0 0 1 0 6.6H9.8' fill='none' stroke='#FFFFFF' stroke-width='2.1' stroke-linecap='round' stroke-linejoin='round'/>"
                       "<circle cx='16.5' cy='16.5' r='2' fill='#7CC4FF'/>").arg("#0F6CBD");
    }
    return QString("<rect x='4' y='4' width='16' height='16' rx='3' fill='%2' fill-opacity='0.18' stroke='%1' stroke-width='1.6'/>").arg(c, accent);
}

QPixmap renderSvgPixmap(const QString& svg, int px) {
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QSvgRenderer renderer(svg.toUtf8());
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&p, QRectF(0, 0, px, px));
    return pm;
}

} // namespace

QIcon FluentTheme::makeSvgIcon(const QString& iconName, const QString& colorHex, int sizePx) {
    static QHash<QString, QIcon> cache;
    const QString key = QString("%1|%2|%3").arg(iconName, colorHex).arg(sizePx);
    auto it = cache.find(key);
    if (it != cache.end()) return it.value();

    const QString svg = QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' width='%1' height='%1'>%2</svg>")
                            .arg(sizePx)
                            .arg(iconSvgBody(iconName, colorHex));

    QIcon icon;
    QPixmap p1 = renderSvgPixmap(svg, sizePx);
    QPixmap p2 = renderSvgPixmap(svg, sizePx * 2);
    p2.setDevicePixelRatio(2.0);
    icon.addPixmap(p1);
    icon.addPixmap(p2);
    cache.insert(key, icon);
    return icon;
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
        // Apple Liquid Glass (macOS 27 Golden Gate / macOS 26 Tahoe) — Dark Specular Translucent Theme
        return QStringLiteral(R"(
            QMainWindow {
                background-color: transparent;
                color: #F2F6FC;
                font-family: -apple-system, "SF Pro Text", "PingFang SC", sans-serif;
                font-size: 12px;
            }
            QDialog {
                background-color: rgba(24, 30, 40, 224);
                color: #F2F6FC;
                font-family: -apple-system, "SF Pro Text", "PingFang SC", sans-serif;
                font-size: 12px;
            }
            QWidget {
                color: #F2F6FC;
                font-family: -apple-system, "SF Pro Text", "PingFang SC", sans-serif;
                font-size: 12px;
            }
            #UnifiedTitleBar {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 rgba(255,255,255,36), stop:0.45 rgba(26,32,44,158), stop:1 rgba(18,22,30,184));
                border-bottom: 1px solid rgba(255,255,255,41);
                min-height: 38px;
                max-height: 38px;
            }
            #DocTitleLabel {
                color: #F5F8FF; font-weight: 600; font-size: 11.5px;
            }
            #HeaderSep {
                background-color: rgba(255,255,255,46);
            }
            QToolButton[headerBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 7px;
                color: #EAF0FA; padding: 2px;
            }
            QToolButton[headerBtn="true"]:hover {
                background: rgba(255,255,255,36); border-color: rgba(255,255,255,56);
            }
            QToolButton[headerBtn="true"]:pressed {
                background: rgba(255,255,255,56);
            }
            #FluentRibbon {
                background: rgba(22,27,36,143);
                border-bottom: 1px solid rgba(255,255,255,36);
            }
            QToolButton[ribbonTab="true"] {
                background: transparent; color: rgba(232,240,252,209); border: 1px solid transparent;
                border-radius: 9px; padding: 2px 9px; margin: 4px 1px; font-size: 11.5px; font-weight: 500;
            }
            QToolButton[ribbonTab="true"]:hover {
                color: #FFFFFF; background-color: rgba(255,255,255,31);
                border-color: rgba(255,255,255,46);
            }
            QToolButton[ribbonTab="true"]:checked {
                color: #FFFFFF; font-weight: 600;
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 rgba(10,132,255,184), stop:1 rgba(10,132,255,107));
                border: 1px solid rgba(140,200,255,148);
            }
            #RibbonStrip {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 rgba(255,255,255,20), stop:1 rgba(18,22,30,117));
            }
            #RibbonGroupLabel { color: rgba(200,214,232,184); font-size: 10px; padding: 0px 4px; }
            #RibbonSep { background-color: rgba(255,255,255,38); max-width: 1px; min-width: 1px; margin: 7px 4px; }
            QToolButton[ribbonBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 9px;
                padding: 2px 6px; color: #F0F5FC; font-size: 11px;
            }
            QToolButton[ribbonBtn="true"]:hover {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 rgba(255,255,255,46), stop:1 rgba(255,255,255,15));
                border-color: rgba(255,255,255,56);
            }
            QToolButton[ribbonBtn="true"]:pressed,
            QToolButton[ribbonBtn="true"]:checked {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 rgba(10,132,255,148), stop:1 rgba(10,132,255,71));
                border-color: rgba(130,196,255,173); color: #FFFFFF; font-weight: 600;
            }
            QToolButton[ribbonBtn="true"]:disabled { color: rgba(160,174,192,115); }

            /* Liquid Glass Floating CATIA Spec Tree */
            #CatiaSpecTreeOverlay { background: transparent; border: none; }
            QToolButton[specPill="true"] {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 rgba(255,255,255,46), stop:1 rgba(28,35,48,173));
                border: 1px solid rgba(255,255,255,61);
                border-radius: 9px; color: #F5F8FF; font-size: 11px; font-weight: 600; padding: 2px 8px;
            }
            QToolButton[specPill="true"]:hover {
                background-color: rgba(10,132,255,87); border-color: rgba(130,196,255,166);
            }
            QToolButton[specPill="true"]:checked {
                background-color: rgba(10,132,255,122); border-color: rgba(150,208,255,204); color: #FFFFFF;
            }
            #SpecTreePropsCard {
                background-color: rgba(24,30,42,199);
                border: 1px solid rgba(255,255,255,51);
                border-radius: 12px;
            }

            /* Liquid Glass Perimeter Toolbars */
            QToolBar[catiaBar="true"] {
                background: rgba(24,30,42,148);
                border: 1px solid rgba(255,255,255,36);
                spacing: 2px; padding: 3px;
            }
            QToolBar[catiaBar="true"]::separator { background-color: rgba(255,255,255,41); width: 1px; height: 1px; margin: 2px; }
            QToolButton[catiaBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 7px;
                padding: 2px; min-width: 24px; min-height: 24px;
            }
            QToolButton[catiaBtn="true"]:hover {
                background-color: rgba(255,255,255,38); border-color: rgba(255,255,255,56);
            }
            QToolButton[catiaBtn="true"]:checked {
                background-color: rgba(10,132,255,112); border-color: rgba(130,196,255,184);
            }

            /* Right Drawer Rail & Side Panel */
            #RightDrawerRail {
                background-color: rgba(22,28,38,158);
                border-left: 1px solid rgba(255,255,255,36);
            }
            QToolButton[drawerBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 7px;
                margin: 2px; color: rgba(225,235,248,217); font-size: 11px; font-weight: 600; padding: 6px 2px;
            }
            QToolButton[drawerBtn="true"]:hover { background: rgba(255,255,255,36); color: #FFFFFF; }
            QToolButton[drawerBtn="true"]:checked {
                background: rgba(10,132,255,133); border-color: rgba(130,196,255,191); color: #FFFFFF;
            }
            #SidePanel {
                background-color: rgba(24,30,42,178);
                border-left: 1px solid rgba(255,255,255,41);
            }
            QGroupBox {
                background-color: rgba(255,255,255,15);
                border: 1px solid rgba(255,255,255,36);
                border-radius: 10px; margin-top: 10px; padding: 10px 8px 8px 8px;
                font-weight: 600; color: #F2F6FC;
            }
            QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #64B5FF; font-size: 11px; }
            #InspectorTabs::pane { background-color: transparent; border: none; border-top: 1px solid rgba(255,255,255,36); }
            #InspectorTabs > QTabBar::tab {
                background: transparent; color: rgba(200,214,232,191); padding: 5px 11px; border: none;
                border-radius: 8px; margin: 3px 2px; font-weight: 500;
            }
            #InspectorTabs > QTabBar::tab:selected {
                color: #FFFFFF; background: rgba(10,132,255,115); font-weight: 600;
            }
            QTreeWidget, QListWidget {
                background-color: rgba(20,25,34,138);
                border: 1px solid rgba(255,255,255,36); border-radius: 10px; outline: none; color: #F2F6FC;
            }
            QTreeWidget::item, QListWidget::item { padding: 3px 5px; border-radius: 6px; }
            QTreeWidget::item:hover, QListWidget::item:hover { background-color: rgba(255,255,255,26); }
            QTreeWidget::item:selected, QListWidget::item:selected {
                background-color: rgba(10,132,255,117); color: #FFFFFF;
            }
            QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
                background-color: rgba(16,20,28,166);
                border: 1px solid rgba(255,255,255,51); border-radius: 7px;
                padding: 2px 7px; min-height: 22px; color: #F2F6FC;
                selection-background-color: #0A84FF; selection-color: #FFFFFF;
            }
            QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
                border: 1.5px solid #0A84FF;
            }
            QComboBox QAbstractItemView {
                background-color: rgba(30,36,48,240); border: 1px solid rgba(255,255,255,51);
                border-radius: 8px; color: #F2F6FC; selection-background-color: rgba(10,132,255,166);
            }
            QPushButton {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 rgba(255,255,255,36), stop:1 rgba(255,255,255,15));
                border: 1px solid rgba(255,255,255,51); border-radius: 8px;
                padding: 4px 12px; color: #F2F6FC; font-weight: 500;
            }
            QPushButton:hover { background-color: rgba(255,255,255,51); border-color: rgba(255,255,255,87); }
            QPushButton[primary="true"] {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 #2E96FF, stop:1 #0A84FF);
                border-color: rgba(160,215,255,191); color: #FFFFFF; font-weight: 600;
            }
            QPushButton[chip="true"] {
                background-color: rgba(255,255,255,26); border: 1px solid rgba(255,255,255,51);
                border-radius: 10px; padding: 2px 8px; font-size: 11px; color: #F2F6FC;
            }
            QMenu {
                background-color: rgba(28,34,46,204);
                border: 1px solid rgba(255,255,255,61); border-radius: 12px;
                padding: 5px; color: #F2F6FC;
            }
            QMenu::item { padding: 5px 18px 5px 26px; border-radius: 7px; }
            QMenu::item:selected { background-color: rgba(10,132,255,184); color: #FFFFFF; }
            QMenu::indicator { width: 14px; height: 14px; left: 7px; }
            QMenu::separator { height: 1px; background: rgba(255,255,255,41); margin: 4px 8px; }
            QStatusBar {
                background-color: rgba(22,27,36,158);
                border-top: 1px solid rgba(255,255,255,36);
            }
            QStatusBar::item { border: none; }
            #FilterStatusBar { background: transparent; min-height: 28px; }
            QToolButton[filterBtn="true"] {
                background-color: rgba(255,255,255,20); border: 1px solid rgba(255,255,255,41);
                border-radius: 6px; padding: 1px 5px; font-size: 10.5px; color: rgba(215,225,240,204); min-height: 20px;
            }
            QToolButton[filterBtn="true"]:checked {
                background-color: rgba(10,132,255,133); border-color: rgba(130,196,255,184); color: #FFFFFF; font-weight: 600;
            }
            QToolButton[presetBtn="true"] {
                background-color: rgba(255,255,255,15); border: 1px solid rgba(255,255,255,36);
                border-radius: 6px; padding: 1px 5px; font-size: 10px; color: #DCE6F2; min-height: 20px;
            }
            QToolButton[presetBtn="true"]:hover {
                background-color: rgba(10,132,255,102); border-color: rgba(130,196,255,166); color: #FFFFFF;
            }
            #NumericBar {
                background-color: rgba(28,34,46,199);
                border: 1px solid rgba(255,255,255,61); border-radius: 12px;
            }
            #BadgeBlue {
                background-color: rgba(10,132,255,71); color: #7CC4FF;
                border: 1px solid rgba(100,180,255,153); border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            #BadgeGreen {
                background-color: rgba(48,209,88,56); color: #5AE27B;
                border: 1px solid rgba(72,220,108,140); border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            #BadgeWarn {
                background-color: rgba(255,159,10,56); color: #FFB340;
                border: 1px solid rgba(255,180,64,140); border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600;
            }
            QScrollBar:vertical { background: transparent; width: 7px; margin: 0; }
            QScrollBar::handle:vertical { background: rgba(255,255,255,61); border-radius: 3px; min-height: 22px; }
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
            QScrollBar:horizontal { background: transparent; height: 7px; margin: 0; }
            QScrollBar::handle:horizontal { background: rgba(255,255,255,61); border-radius: 3px; min-width: 22px; }
            QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
        )");
    } else {
        // Apple Liquid Glass (macOS 27 Golden Gate / macOS 26 Tahoe) — Light Specular Translucent Theme
        return QStringLiteral(R"(
            QMainWindow {
                background-color: transparent; color: #16181D;
                font-family: -apple-system, "SF Pro Text", "PingFang SC", sans-serif;
                font-size: 12px;
            }
            QDialog {
                background-color: rgba(246, 248, 252, 232); color: #16181D;
                font-family: -apple-system, "SF Pro Text", "PingFang SC", sans-serif;
                font-size: 12px;
            }
            QWidget {
                color: #16181D;
                font-family: -apple-system, "SF Pro Text", "PingFang SC", sans-serif;
                font-size: 12px;
            }
            #UnifiedTitleBar {
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                    stop:0 rgba(255,255,255,209), stop:1 rgba(238,242,250,173));
                border-bottom: 1px solid rgba(0,0,0,26);
                min-height: 38px; max-height: 38px;
            }
            #DocTitleLabel { color: #16181D; font-weight: 600; font-size: 11.5px; }
            #HeaderSep { background-color: rgba(0,0,0,36); }
            QToolButton[headerBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 7px; color: #1C2028; padding: 2px;
            }
            QToolButton[headerBtn="true"]:hover { background: rgba(0,0,0,18); }
            #FluentRibbon { background: rgba(246,248,252,158); border-bottom: 1px solid rgba(0,0,0,26); }
            QToolButton[ribbonTab="true"] {
                background: transparent; color: rgba(28,32,40,204); border: 1px solid transparent;
                border-radius: 9px; padding: 2px 9px; margin: 4px 1px; font-size: 11.5px; font-weight: 500;
            }
            QToolButton[ribbonTab="true"]:hover { color: #000000; background: rgba(0,0,0,15); }
            QToolButton[ribbonTab="true"]:checked {
                color: #FFFFFF; font-weight: 600;
                background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #2B92FF, stop:1 #007AFF);
                border: 1px solid rgba(0,122,255,166);
            }
            #RibbonStrip { background: rgba(255,255,255,133); }
            #RibbonGroupLabel { color: rgba(60,66,78,184); font-size: 10px; }
            #RibbonSep { background-color: rgba(0,0,0,31); max-width: 1px; min-width: 1px; margin: 7px 4px; }
            QToolButton[ribbonBtn="true"] {
                background: transparent; border: 1px solid transparent; border-radius: 9px;
                padding: 2px 6px; color: #16181D; font-size: 11px;
            }
            QToolButton[ribbonBtn="true"]:hover {
                background: rgba(255,255,255,184); border-color: rgba(0,0,0,31);
            }
            QToolButton[ribbonBtn="true"]:checked {
                background: rgba(0,122,255,46); border-color: rgba(0,122,255,148); color: #0055CC; font-weight: 600;
            }
            #CatiaSpecTreeOverlay { background: transparent; border: none; }
            QToolButton[specPill="true"] {
                background: rgba(255,255,255,194); border: 1px solid rgba(0,0,0,36);
                border-radius: 9px; color: #16181D; font-size: 11px; font-weight: 600; padding: 2px 8px;
            }
            #SpecTreePropsCard {
                background: rgba(255,255,255,209); border: 1px solid rgba(0,0,0,36); border-radius: 12px;
            }
            QToolBar[catiaBar="true"] {
                background: rgba(248,250,254,173); border: 1px solid rgba(0,0,0,26); spacing: 2px; padding: 3px;
            }
            QToolButton[catiaBtn="true"] { background: transparent; border: 1px solid transparent; border-radius: 7px; padding: 2px; min-width: 24px; min-height: 24px; }
            QToolButton[catiaBtn="true"]:hover { background: rgba(0,0,0,18); }
            QToolButton[catiaBtn="true"]:checked { background: rgba(0,122,255,46); border-color: rgba(0,122,255,140); }
            #RightDrawerRail { background: rgba(244,247,252,178); border-left: 1px solid rgba(0,0,0,26); }
            QToolButton[drawerBtn="true"] { background: transparent; border: 1px solid transparent; border-radius: 7px; margin: 2px; color: #242933; font-size: 11px; font-weight: 600; padding: 6px 2px; }
            QToolButton[drawerBtn="true"]:checked { background: rgba(0,122,255,51); border-color: #007AFF; color: #0055CC; }
            #SidePanel { background: rgba(248,250,254,194); border-left: 1px solid rgba(0,0,0,26); }
            QGroupBox { background: rgba(255,255,255,184); border: 1px solid rgba(0,0,0,26); border-radius: 10px; margin-top: 10px; padding: 10px 8px 8px 8px; font-weight: 600; }
            QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #007AFF; font-size: 11px; }
            QMenu { background: rgba(248,250,254,214); border: 1px solid rgba(0,0,0,36); border-radius: 12px; padding: 5px; }
            QMenu::item { padding: 5px 18px 5px 26px; border-radius: 7px; }
            QMenu::item:selected { background-color: #007AFF; color: #FFFFFF; }
            QStatusBar { background: rgba(244,247,252,178); border-top: 1px solid rgba(0,0,0,26); }
            #NumericBar { background: rgba(255,255,255,214); border: 1px solid rgba(0,0,0,36); border-radius: 12px; }
            #BadgeBlue { background: rgba(0,122,255,36); color: #0055CC; border: 1px solid rgba(0,122,255,102); border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
            #BadgeGreen { background: rgba(52,199,89,41); color: #197A31; border: 1px solid rgba(52,199,89,115); border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
            #BadgeWarn { background: rgba(255,149,0,41); color: #995800; border: 1px solid rgba(255,149,0,115); border-radius: 10px; padding: 1px 8px; font-size: 10.5px; font-weight: 600; }
        )");
    }
#endif
    if (darkTheme) {
        return QStringLiteral(R"(
            QMainWindow, QDialog {
                background-color: #242931;
                color: #E6EAF0;
                font-family: "Segoe UI", "Microsoft YaHei UI", "PingFang SC", "SF Pro Text", "Microsoft YaHei", sans-serif;
                font-size: 12px;
            }
            QWidget {
                color: #E6EAF0;
                font-family: "Segoe UI", "Microsoft YaHei UI", "PingFang SC", "SF Pro Text", "Microsoft YaHei", sans-serif;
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
        )");
    }

    // Crisp Office 365 Fluent Light Theme
    return QStringLiteral(R"(
        QMainWindow, QDialog, QWidget {
            background-color: #F3F2F1; color: #1B1A19;
            font-family: "Segoe UI", "Microsoft YaHei UI", "PingFang SC", "SF Pro Text", "Microsoft YaHei", sans-serif;
            font-size: 12px;
        }
        #UnifiedTitleBar { background-color: #0F6CBD; border-bottom: 1px solid #0B5394; min-height: 36px; max-height: 36px; }
        #DocTitleLabel { color: #FFFFFF; font-weight: 600; font-size: 11.5px; }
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
    )");
}

} // namespace pds::ui
