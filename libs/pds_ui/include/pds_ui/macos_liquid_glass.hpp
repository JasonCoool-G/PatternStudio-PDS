#pragma once

#include "pds_ui/ui_export.hpp"

class QWidget;

namespace pds::ui::macos {

// Configures a top-level NSWindow with native Apple Liquid Glass (NSGlassEffectView
// on macOS 26 Tahoe / macOS 27 Golden Gate, NSVisualEffectView fallback on earlier macOS).
// Safe no-op on non-macOS platforms and headless/offscreen QPA.
PDS_UI_API void configureLiquidGlassWindow(QWidget* window, bool darkTheme, bool highContrastFrost = false);

// Updates appearance (DarkAqua/Aqua) and Golden Gate Liquid Glass clarity (clear vs frosted).
PDS_UI_API void updateLiquidGlassAppearance(QWidget* window, bool darkTheme, bool highContrastFrost = false);

// Applies native Liquid Glass backing to a popup widget (e.g., QMenu).
PDS_UI_API void applyLiquidGlassToPopup(QWidget* popup, bool darkTheme, double cornerRadius = 12.0);

} // namespace pds::ui::macos
