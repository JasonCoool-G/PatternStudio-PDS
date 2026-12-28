#pragma once

#include "pds_ui/ui_export.hpp"
#include "pds_geo/pattern_model.hpp"
#include <QColor>
#include <QIcon>
#include <QString>
#include <string>

class QApplication;

namespace pds::ui {

class PDS_UI_API FabricColorPalette {
public:
    static bool isUnassigned(const std::string& fabricType);
    static QColor defaultColor(const std::string& fabricType);
    static QColor resolve(const pds::geo::PatternDocument& doc, const std::string& fabricType);
    static QIcon makeSwatchIcon(const QColor& color, int sizePx = 14);
};

class PDS_UI_API FluentTheme {
public:
    static QString styleSheet(bool darkTheme = true);
    static QIcon makeSvgIcon(const QString& iconName, const QString& colorHex = "#E6EAF0", int sizePx = 24);
    static void applyToApplication(QApplication* app, bool darkTheme = true);
};

} // namespace pds::ui
