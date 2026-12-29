#include "pds_ui/macos_liquid_glass.hpp"

#include <QGuiApplication>
#include <QWidget>
#include <cstdint>

#ifdef Q_OS_MACOS
#import <AppKit/AppKit.h>

namespace {

NSView* nsViewFromWidget(QWidget* w) {
    if (!w) return nil;
    return (__bridge NSView*)reinterpret_cast<void*>(static_cast<std::uintptr_t>(w->winId()));
}

bool isHeadlessWidget(QWidget* w) {
    if (!w || !w->internalWinId()) return true;
    if (QGuiApplication::platformName() != QLatin1String("cocoa")) return true;
    NSView* view = nsViewFromWidget(w);
    if (!view || ![view isKindOfClass:[NSView class]]) return true;
    NSWindow* win = [view window];
    return (win == nil || ![win isKindOfClass:[NSWindow class]]);
}

NSColor* windowBackgroundColor(bool darkTheme, bool highContrastFrost) {
    if (darkTheme) {
        return highContrastFrost
            ? [NSColor colorWithSRGBRed:0x16 / 255.0 green:0x1B / 255.0 blue:0x22 / 255.0 alpha:1.0]
            : [NSColor colorWithSRGBRed:0x1E / 255.0 green:0x23 / 255.0 blue:0x2B / 255.0 alpha:1.0];
    }
    return [NSColor colorWithSRGBRed:0xF3 / 255.0 green:0xF2 / 255.0 blue:0xF1 / 255.0 alpha:1.0];
}

void applyWindowChrome(NSWindow* win, bool darkTheme, bool highContrastFrost) {
    if (!win) return;
    [win setAppearance:[NSAppearance appearanceNamed:
        darkTheme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua]];
    [win setOpaque:YES];
    [win setBackgroundColor:windowBackgroundColor(darkTheme, highContrastFrost)];
    [win setHasShadow:YES];
}

} // namespace

namespace pds::ui::macos {

void configureLiquidGlassWindow(QWidget* window, bool darkTheme, bool highContrastFrost) {
    if (isHeadlessWidget(window)) return;
    @autoreleasepool {
        NSView* nsView = nsViewFromWidget(window);
        NSWindow* win = [nsView window];
        if (!win) return;

        NSWindowStyleMask mask = [win styleMask];
        mask |= (NSWindowStyleMaskTitled |
                 NSWindowStyleMaskClosable |
                 NSWindowStyleMaskMiniaturizable |
                 NSWindowStyleMaskResizable |
                 NSWindowStyleMaskFullSizeContentView);
        [win setStyleMask:mask];
        [win setTitlebarAppearsTransparent:YES];
        [win setTitleVisibility:NSWindowTitleHidden];
        if (@available(macOS 11.0, *)) {
            win.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
        }
        applyWindowChrome(win, darkTheme, highContrastFrost);
        [win setFrame:[win frame] display:YES];
        [win invalidateShadow];
    }
}

void updateLiquidGlassAppearance(QWidget* window, bool darkTheme, bool highContrastFrost) {
    if (isHeadlessWidget(window)) return;
    @autoreleasepool {
        NSView* nsView = nsViewFromWidget(window);
        NSWindow* win = [nsView window];
        if (!win) return;

        applyWindowChrome(win, darkTheme, highContrastFrost);
        [win invalidateShadow];
    }
}

void applyLiquidGlassToPopup(QWidget* popup, bool darkTheme, double /*cornerRadius*/) {
    if (isHeadlessWidget(popup)) return;
    @autoreleasepool {
        NSView* nsView = nsViewFromWidget(popup);
        NSWindow* win = [nsView window];
        if (!win) return;

        [win setAppearance:[NSAppearance appearanceNamed:
            darkTheme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua]];
        [win setHasShadow:YES];
    }
}

} // namespace pds::ui::macos

#else

namespace pds::ui::macos {

void configureLiquidGlassWindow(QWidget*, bool, bool) {}
void updateLiquidGlassAppearance(QWidget*, bool, bool) {}
void applyLiquidGlassToPopup(QWidget*, bool, double) {}

} // namespace pds::ui::macos

#endif
