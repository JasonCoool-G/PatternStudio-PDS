#include "pds_ui/main_window.hpp"
#include "pds_ui/cad_canvas_widget.hpp"
#include "pds_ui/fluent_theme.hpp"
#include "pds_guide/rich_tooltip.hpp"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QMessageBox>
#include <QObject>
#include <exception>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

void ensureConsoleIfHeadlessFlag(bool attach) {
#ifdef _WIN32
    if (attach) {
        AttachConsole(ATTACH_PARENT_PROCESS);
    }
#else
    (void)attach;
#endif
}

class FileOpenFilter : public QObject {
public:
    explicit FileOpenFilter(pds::ui::MainWindow* win, QObject* parent = nullptr)
        : QObject(parent), win_(win) {}

    QString pendingFile;

protected:
    bool eventFilter(QObject* obj, QEvent* event) override {
        if (event && event->type() == QEvent::FileOpen) {
            auto* foe = static_cast<QFileOpenEvent*>(event);
            const QString path = foe->file();
            if (!path.isEmpty()) {
                if (win_) {
                    win_->openProject(path);
                } else {
                    pendingFile = path;
                }
                return true;
            }
        }
        return QObject::eventFilter(obj, event);
    }

private:
    pds::ui::MainWindow* win_ = nullptr;
};

} // namespace

int main(int argc, char* argv[]) {
    try {
        QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
            Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

        QApplication app(argc, argv);
        pds::ui::FluentTheme::applyToApplication(&app, true); // AutoCAD eye-care dark default!
        app.setApplicationName("PatternStudio");
        app.setOrganizationName("PatternStudio");

        QCommandLineParser parser;
        parser.setApplicationDescription("PatternStudio — Modern 2D Apparel CAD");
        parser.addHelpOption();
        parser.addPositionalArgument("file", "Optional .pds / .pdsx / .dxf file to open.");

        QCommandLineOption smokeOpt("smoke-test", "Run automated smoke test and exit.");
        QCommandLineOption sampleOpt("load-sample", "Load built-in sample index (0|1|2).", "index");
        QCommandLineOption uiModeOpt("ui-mode", "Override startup UI mode without persisting (classic|modern).", "mode");
        QCommandLineOption themeOpt("theme", "Override startup theme without persisting (dark|light).", "theme");
        QCommandLineOption classicShotOpt("classic-screenshot", "Save Classic PDS UI screenshot PNG and exit.", "path");
        QCommandLineOption modernShotOpt("modern-screenshot", "Save Modern Ribbon UI screenshot PNG and exit.", "path");
        QCommandLineOption prefShotOpt("preferences-screenshot", "Save PreferencesDialog screenshot PNG and exit.", "path");
        QCommandLineOption shotOpt("screenshot", "Save MainWindow screenshot PNG and exit.", "path");
        QCommandLineOption nestShotOpt("nesting-screenshot", "Save NestingDialog screenshot PNG and exit.", "path");
        QCommandLineOption f5ShotOpt("f5-screenshot", "Save F5 inner/outer seam screenshot PNG and exit.", "path");
        QCommandLineOption walkShotOpt("walk-screenshot", "Save Walk mode screenshot PNG and exit.", "path");
        QCommandLineOption zoomSeamOpt("zoom-seam-screenshot", "Save zoomed side-by-side seam comparison PNG and exit.", "path");
        QCommandLineOption ctrlWOpt("ctrl-w-screenshot", "Save Click-to-Walk + Ctrl+W floating dialog PNG and exit.", "path");
        QCommandLineOption toolboxOpt("toolbox-screenshot", "Save 12-category ToolboxAccordion PNG and exit.", "path");
        QCommandLineOption bizDiffOpt("biz-diff-screenshot", "Save realistic adjustment + Original Diff + History PNG and exit.", "path");
        QCommandLineOption catiaOpt("catia-autocad-screenshot", "Save AutoCAD dark + 12 CATIA toolbars + Fabric Tree + cursor hint PNG and exit.", "path");
        QCommandLineOption intF5Opt("internal-f5-screenshot", "Save closed internal-shape F5 seam comparison PNG and exit.", "path");
        QCommandLineOption r7DrawerOpt("r7-drawer-screenshot", "Save Round 7 expanded right drawer + animated QMenu PNG and exit.", "path");
        parser.addOption(smokeOpt);
        parser.addOption(sampleOpt);
        parser.addOption(uiModeOpt);
        parser.addOption(themeOpt);
        parser.addOption(classicShotOpt);
        parser.addOption(modernShotOpt);
        parser.addOption(prefShotOpt);
        parser.addOption(shotOpt);
        parser.addOption(nestShotOpt);
        parser.addOption(f5ShotOpt);
        parser.addOption(walkShotOpt);
        parser.addOption(zoomSeamOpt);
        parser.addOption(ctrlWOpt);
        parser.addOption(toolboxOpt);
        parser.addOption(bizDiffOpt);
        parser.addOption(catiaOpt);
        parser.addOption(intF5Opt);
        parser.addOption(r7DrawerOpt);
        parser.process(app);

        const bool isSmoke = parser.isSet(smokeOpt);
        const bool isClassicShot = parser.isSet(classicShotOpt);
        const bool isModernShot = parser.isSet(modernShotOpt);
        const bool isPrefShot = parser.isSet(prefShotOpt);
        const bool isShot = parser.isSet(shotOpt);
        const bool isNestShot = parser.isSet(nestShotOpt);
        const bool isF5Shot = parser.isSet(f5ShotOpt);
        const bool isWalkShot = parser.isSet(walkShotOpt);
        const bool isZoomSeam = parser.isSet(zoomSeamOpt);
        const bool isCtrlW = parser.isSet(ctrlWOpt);
        const bool isToolbox = parser.isSet(toolboxOpt);
        const bool isBizDiff = parser.isSet(bizDiffOpt);
        const bool isCatia = parser.isSet(catiaOpt);
        const bool isIntF5 = parser.isSet(intF5Opt);
        const bool isR7Drawer = parser.isSet(r7DrawerOpt);
        const bool isAnyHeadless = isSmoke || isClassicShot || isModernShot || isPrefShot ||
                                   isShot || isNestShot || isF5Shot || isWalkShot || isZoomSeam ||
                                   isCtrlW || isToolbox || isBizDiff || isCatia || isIntF5 || isR7Drawer;
        ensureConsoleIfHeadlessFlag(isAnyHeadless);

        pds::ui::MainWindow win;
        FileOpenFilter fileOpenFilter(&win, &app);
        app.installEventFilter(&fileOpenFilter);

        if (parser.isSet(themeOpt)) {
            const QString tv = parser.value(themeOpt).trimmed().toLower();
            if (tv == "light") win.setDarkTheme(false, false);
            else if (tv == "dark") win.setDarkTheme(true, false);
        }
        if (parser.isSet(uiModeOpt)) {
            const QString mv = parser.value(uiModeOpt).trimmed().toLower();
            if (mv == "modern") win.setUiMode(pds::ui::UiMode::Modern, false);
            else if (mv == "classic") win.setUiMode(pds::ui::UiMode::ClassicPds, false);
        }

        const QStringList positional = parser.positionalArguments();
        const bool hasPositionalFile = !positional.isEmpty() && QFileInfo::exists(positional.first());
        if (hasPositionalFile && !isAnyHeadless) {
            win.openProject(positional.first());
        } else {
            int sampleIdx = 1;
            if (parser.isSet(sampleOpt)) {
                sampleIdx = qBound(0, parser.value(sampleOpt).toInt(), 2);
            }
            win.loadSamplePattern(sampleIdx);
        }

        if (isSmoke) {
            const auto& doc = win.history().document();
            if (doc.pieces.empty()) {
                return 2;
            }
            win.show();
            app.processEvents();
            win.canvas()->fitAll();
            app.processEvents();
            return 0;
        }

        if (isClassicShot) {
            const QString path = parser.value(classicShotOpt);
            const bool ok = win.saveClassicUiScreenshot(path);
            return ok ? 0 : 14;
        }

        if (isModernShot) {
            const QString path = parser.value(modernShotOpt);
            const bool ok = win.saveModernUiScreenshot(path);
            return ok ? 0 : 15;
        }

        if (isPrefShot) {
            const QString path = parser.value(prefShotOpt);
            const bool ok = win.savePreferencesScreenshot(path);
            return ok ? 0 : 16;
        }

        if (isShot) {
            const QString path = parser.value(shotOpt);
            const bool ok = win.saveWindowScreenshot(path);
            return ok ? 0 : 3;
        }

        if (isNestShot) {
            const QString path = parser.value(nestShotOpt);
            const bool ok = win.saveNestingScreenshot(path);
            return ok ? 0 : 4;
        }

        if (isF5Shot) {
            const QString path = parser.value(f5ShotOpt);
            const bool ok = win.saveF5Screenshot(path);
            return ok ? 0 : 5;
        }

        if (isWalkShot) {
            const QString path = parser.value(walkShotOpt);
            const bool ok = win.saveWalkScreenshot(path);
            return ok ? 0 : 6;
        }

        if (isZoomSeam) {
            const QString path = parser.value(zoomSeamOpt);
            const bool ok = win.saveZoomSeamScreenshot(path);
            return ok ? 0 : 7;
        }

        if (isCtrlW) {
            const QString path = parser.value(ctrlWOpt);
            const bool ok = win.saveCtrlWScreenshot(path);
            return ok ? 0 : 8;
        }

        if (isToolbox) {
            const QString path = parser.value(toolboxOpt);
            const bool ok = win.saveToolboxScreenshot(path);
            return ok ? 0 : 9;
        }

        if (isBizDiff) {
            const QString path = parser.value(bizDiffOpt);
            const bool ok = win.saveBizDiffScreenshot(path);
            return ok ? 0 : 10;
        }

        if (isCatia) {
            const QString path = parser.value(catiaOpt);
            const bool ok = win.saveCatiaAutoCadScreenshot(path);
            return ok ? 0 : 11;
        }

        if (isIntF5) {
            const QString path = parser.value(intF5Opt);
            const bool ok = win.saveInternalF5Screenshot(path);
            return ok ? 0 : 12;
        }

        if (isR7Drawer) {
            const QString path = parser.value(r7DrawerOpt);
            const bool ok = win.saveDrawerMenuScreenshot(path);
            return ok ? 0 : 13;
        }

        win.show();
        return app.exec();
    } catch (const std::exception& ex) {
        QMessageBox::critical(nullptr, QStringLiteral("启动异常"), QString::fromUtf8(ex.what()));
        return 10;
    } catch (...) {
        return 11;
    }
}
