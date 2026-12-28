#include "pds_ui/macos_liquid_glass.hpp"

#include <QWidget>

#ifdef Q_OS_MACOS
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#import <objc/runtime.h>

namespace {

static const char* kGlassTagKey = "com.patternstudio.pds.liquidGlassView";

bool isHeadlessWidget(QWidget* w) {
    if (!w || !w->internalWinId()) return true;
    NSView* view = reinterpret_cast<NSView*>(w->winId());
    if (!view || ![view isKindOfClass:[NSView class]]) return true;
    NSWindow* win = [view window];
    return (win == nil || ![win isKindOfClass:[NSWindow class]]);
}

void configureAppearanceAndTint(NSView* glassView, bool darkTheme, bool highContrastFrost, double cornerRadius) {
    if (!glassView) return;

    NSColor* tint = nil;
    if (darkTheme) {
        tint = highContrastFrost
            ? [NSColor colorWithCalibratedRed:0.10 green:0.12 blue:0.16 alpha:0.68]
            : [NSColor colorWithCalibratedRed:0.09 green:0.11 blue:0.15 alpha:0.38];
    } else {
        tint = highContrastFrost
            ? [NSColor colorWithCalibratedRed:0.96 green:0.97 blue:0.99 alpha:0.74]
            : [NSColor colorWithCalibratedRed:0.97 green:0.98 blue:1.00 alpha:0.42];
    }

    Class nsGlassClass = NSClassFromString(@"NSGlassEffectView");
    if (nsGlassClass && [glassView isKindOfClass:nsGlassClass]) {
        // Native macOS 26 Tahoe / macOS 27 Golden Gate NSGlassEffectView
        @try {
            [glassView setValue:@(cornerRadius) forKey:@"cornerRadius"];
        } @catch (...) {}
        @try {
            [glassView setValue:tint forKey:@"tintColor"];
        } @catch (...) {}
        // Golden Gate Liquid Glass style: 0 = regular/clear, 1 = prominent/frosted (safe KVC check)
        SEL styleSel = NSSelectorFromString(@"setStyle:");
        if ([glassView respondsToSelector:styleSel]) {
            NSInteger styleVal = highContrastFrost ? 1 : 0;
            ((void (*)(id, SEL, NSInteger))objc_msgSend)(glassView, styleSel, styleVal);
        }
    } else if ([glassView isKindOfClass:[NSVisualEffectView class]]) {
        NSVisualEffectView* vev = static_cast<NSVisualEffectView*>(glassView);
        vev.material = highContrastFrost
            ? NSVisualEffectMaterialHeaderView
            : NSVisualEffectMaterialUnderWindowBackground;
        vev.blendingMode = NSVisualEffectBlendingModeBehindWindow;
        vev.state = NSVisualEffectStateActive;
        vev.wantsLayer = YES;
        vev.layer.cornerRadius = cornerRadius;
        vev.layer.masksToBounds = YES;
    }
}

NSView* ensureGlassBacking(NSWindow* win, bool darkTheme, bool highContrastFrost, double cornerRadius, bool isPopup) {
    if (!win) return nil;
    NSView* contentView = [win contentView];
    if (!contentView) return nil;

    NSView* existing = objc_getAssociatedObject(win, kGlassTagKey);
    if (existing && [existing superview] == contentView) {
        configureAppearanceAndTint(existing, darkTheme, highContrastFrost, cornerRadius);
        return existing;
    }

    NSView* glassView = nil;
    Class nsGlassClass = NSClassFromString(@"NSGlassEffectView");
    if (nsGlassClass) {
        glassView = [[nsGlassClass alloc] initWithFrame:[contentView bounds]];
    } else {
        NSVisualEffectView* vev = [[NSVisualEffectView alloc] initWithFrame:[contentView bounds]];
        vev.material = isPopup
            ? NSVisualEffectMaterialPopover
            : NSVisualEffectMaterialUnderWindowBackground;
        vev.blendingMode = NSVisualEffectBlendingModeBehindWindow;
        vev.state = NSVisualEffectStateActive;
        glassView = vev;
    }

    if (!glassView) return nil;
    glassView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    configureAppearanceAndTint(glassView, darkTheme, highContrastFrost, cornerRadius);

    [contentView addSubview:glassView positioned:NSWindowBelow relativeTo:nil];
    objc_setAssociatedObject(win, kGlassTagKey, glassView, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return glassView;
}

} // namespace

namespace pds::ui::macos {

void configureLiquidGlassWindow(QWidget* window, bool darkTheme, bool highContrastFrost) {
    if (isHeadlessWidget(window)) return;
    @autoreleasepool {
        NSView* nsView = reinterpret_cast<NSView*>(window->winId());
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
        [win setOpaque:NO];
        [win setBackgroundColor:[NSColor clearColor]];
        [win setHasShadow:YES];
        [win setAppearance:[NSAppearance appearanceNamed:
            darkTheme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua]];

        ensureGlassBacking(win, darkTheme, highContrastFrost, 16.0, false);
        [win invalidateShadow];
    }
}

void updateLiquidGlassAppearance(QWidget* window, bool darkTheme, bool highContrastFrost) {
    if (isHeadlessWidget(window)) return;
    @autoreleasepool {
        NSView* nsView = reinterpret_cast<NSView*>(window->winId());
        NSWindow* win = [nsView window];
        if (!win) return;

        [win setAppearance:[NSAppearance appearanceNamed:
            darkTheme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua]];
        NSView* existing = objc_getAssociatedObject(win, kGlassTagKey);
        if (existing) {
            configureAppearanceAndTint(existing, darkTheme, highContrastFrost, 16.0);
        } else {
            ensureGlassBacking(win, darkTheme, highContrastFrost, 16.0, false);
        }
        [win invalidateShadow];
    }
}

void applyLiquidGlassToPopup(QWidget* popup, bool darkTheme, double cornerRadius) {
    if (isHeadlessWidget(popup)) return;
    @autoreleasepool {
        NSView* nsView = reinterpret_cast<NSView*>(popup->winId());
        NSWindow* win = [nsView window];
        if (!win) return;

        [win setOpaque:NO];
        [win setBackgroundColor:[NSColor clearColor]];
        [win setAppearance:[NSAppearance appearanceNamed:
            darkTheme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua]];
        ensureGlassBacking(win, darkTheme, false, cornerRadius, true);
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
