// Test for the Settings window's display settings: what it shows and what Save writes to keeperfx.cfg,
// on the stable engine before DISPLAY_MODE (a display mode per view, INGAME_RES and FRONTEND_RES,
// exactly as before) and on the engine with it (one display mode, DISPLAY_MODE and RESOLUTION, and
// no INGAME_RES or FRONTEND_RES).
//
// This runs the real SettingsDialog, so it is built from the whole launcher but main.cpp (CMake target
// test_settingssave, not built by default):
//   cmake --build build --target test_settingssave && build/test_settingssave
// or LAUNCHER_BUILD_DIR=build tests/run.sh
//
// Settings are read from files next to the program, so for each case the test copies itself into a
// temporary folder with a version.txt and the .cfg files, runs that copy offscreen (it opens the
// window, checks it and presses Save), and then reads the keeperfx.cfg it left.
#include "settingsdialog.h"
#include "cfgmerge.h"
#include "kfxversion.h"
#include "launcheroptions.h"
#include "settings.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QLabel>
#include <QProcess>
#include <QRegularExpression>
#include <QPushButton>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

namespace {

int g_failures = 0;

void expect(bool ok, const QString &what)
{
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
    std::fflush(stdout);
    if (!ok) {
        ++g_failures;
    }
}

template <typename T> T *child(QWidget *window, const char *name)
{
    T *widget = window->findChild<T *>(name);
    if (!widget) {
        std::printf("  FAIL the window has no %s\n", name);
        std::exit(1);
    }
    return widget;
}

// --- The copy in its own folder: open the window, check it, Save ------------------------------

bool shown(QWidget *window, const char *name)
{
    return child<QWidget>(window, name)->isVisibleTo(window);
}

void checkWindow(QWidget *window, bool newDisplayMode, const QString &where)
{
    const QString engine = newDisplayMode ? "with DISPLAY_MODE" : "before DISPLAY_MODE";
    expect(shown(window, "comboBoxDisplayModeNew") == newDisplayMode && shown(window, "labelDisplayModeNew") == newDisplayMode,
           QString("%1: the one Display mode is shown only on the engine %2").arg(where, "with DISPLAY_MODE"));
    expect(shown(window, "comboBoxDisplayMode1") != newDisplayMode && shown(window, "labelDisplayMode") != newDisplayMode,
           QString("%1, engine %2: a display mode per view %3").arg(where, engine, newDisplayMode ? "is gone" : "is there"));
    expect(shown(window, "labelResolution_6") != newDisplayMode && shown(window, "comboBoxResolution1_2") != newDisplayMode
               && shown(window, "comboBoxDisplayMode3_2") != newDisplayMode,
           QString("%1, engine %2: the menu, movie and failsafe sizes %3").arg(where, engine, newDisplayMode ? "are gone" : "are there"));
    expect(shown(window, "comboBoxResolution1") && shown(window, "comboBoxResolution3"),
           QString("%1, engine %2: the views' sizes are there").arg(where, engine));
    const bool canLeaveOut = child<QComboBox>(window, "comboBoxResolution1")->findData("NONE") == -1
                             && child<QComboBox>(window, "comboBoxResolution2")->findData("NONE") != -1
                             && child<QComboBox>(window, "comboBoxResolution3")->findData("NONE") != -1;
    const bool cannotLeaveOut = child<QComboBox>(window, "comboBoxResolution2")->findData("NONE") == -1
                                && child<QComboBox>(window, "comboBoxResolution3")->findData("NONE") == -1;
    expect(newDisplayMode ? canLeaveOut : cannotLeaveOut,
           QString("%1, engine %2: the second and third size %3 None").arg(where, engine, newDisplayMode ? "can be" : "cannot be"));
}

int runOne(int argc, char **argv)
{
    QApplication app(argc, argv);
    LauncherOptions::processApp(app);
    app.setStyle(QStyleFactory::create("Fusion")); // as the launcher does
    const QString pick = argc > 1 ? QString::fromUtf8(argv[1]) : QString();

    Settings::load();
    KfxVersion::loadCurrentVersion();
    if (argc > 2 && QString(argv[2]) == "inject") {
        // Lines Settings::load() would have removed on this engine, there when the window opens
        Settings::setKfxSetting("INGAME_RES", "1280x800w32");
        Settings::setKfxSetting("FRONTEND_RES", "640x480w32 DESKTOP DESKTOP");
    }
    const bool newDisplayMode = KfxVersion::hasFunctionality("new_display_mode");

    SettingsDialog dialog;
    dialog.show();
    child<QTabWidget>(&dialog, "tabWidget")->setCurrentWidget(child<QWidget>(&dialog, "tab2_gfx"));
    app.processEvents();
    app.processEvents();
    checkWindow(&dialog, newDisplayMode, "opened");

    // Narrowed, the columns are laid out again one under the other: what is hidden stays hidden
    dialog.resize(qMin(dialog.width(), 700), dialog.height());
    app.processEvents();
    app.processEvents();
    checkWindow(&dialog, newDisplayMode, "narrowed");

    if (newDisplayMode) {
        auto *mode = child<QComboBox>(&dialog, "comboBoxDisplayModeNew");
        std::printf("    shows %s:", qPrintable(mode->currentData().toString()));
        for (const char *name : {"comboBoxResolution1", "comboBoxResolution2", "comboBoxResolution3"}) {
            std::printf(" %s", qPrintable(child<QComboBox>(&dialog, name)->currentData().toString()));
        }
        std::printf("\n");
        if (!pick.isEmpty()) {
            mode->setCurrentIndex(mode->findData(pick));
            expect(mode->currentData().toString() == pick, "the display mode can be changed to " + pick);
        }
        const QString current = mode->currentData().toString();
        const bool sized = current == "WINDOWED" || current == "FULLSCREEN";
        expect(child<QComboBox>(&dialog, "comboBoxResolution1")->isEnabled() == sized
                   && child<QLabel>(&dialog, "labelResolution")->isEnabled() == sized,
               QString("the views' sizes can be chosen %1 %2").arg(sized ? "for" : "not for", current));
    } else if (!pick.isEmpty()) {
        // On the engine before DISPLAY_MODE, `pick` is what the player picks in one row's size, as a
        // click does it (activated): "1280x800" for the first in-game row, "2:1280x800" for the second,
        // "f2:1280x800" for the second front end row, "=" for the size the row already shows
        QString where = pick.section(':', 0, -2);
        const QString size = pick.section(':', -1);
        const bool frontend = where.startsWith('f');
        const int number = where.isEmpty() ? 1 : where.mid(frontend ? 1 : 0).toInt();
        const QString name = QString("comboBoxResolution%1%2").arg(number).arg(frontend ? "_2" : "");
        auto *row = child<QComboBox>(&dialog, qPrintable(name));
        const int index = size == "=" ? row->currentIndex() : row->findData(size);
        row->setCurrentIndex(index);
        emit row->activated(index);
        expect(index >= 0 && row->currentIndex() == index, "the player can pick " + pick);
    }

    // Save, as the button does. A message box (none is expected) would wait for a click forever.
    QTimer closeMessages;
    QObject::connect(&closeMessages, &QTimer::timeout, [] {
        if (QWidget *modal = QApplication::activeModalWidget()) {
            std::printf("  FAIL Save showed a message\n");
            ++g_failures;
            modal->close();
        }
    });
    closeMessages.start(100);
    QPushButton *save = child<QDialogButtonBox>(&dialog, "buttonBox")->button(QDialogButtonBox::Save);
    save->setEnabled(true);
    save->click();
    app.processEvents(); // QSettings writes its changes from the event loop
    expect(!dialog.isVisible(), "Save closes the window");
    return g_failures == 0 ? 0 : 1;
}

// --- The test: one copy per case ---------------------------------------------------------------

QStringList words(const QString &value)
{
    return value.split(QRegularExpression(QStringLiteral("[ \t]+")), Qt::SkipEmptyParts);
}

QString valueIn(const QString &text, const QString &key)
{
    for (const QString &line : text.split('\n')) {
        QString k;
        QString v;
        if (CfgMerge::parseSetting(line, &k, &v) && k == key) {
            return v;
        }
    }
    return QString();
}

void write(const QString &path, const QByteArray &text)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(text) != text.size()) {
        std::printf("FAIL cannot write %s\n", qPrintable(path));
        std::exit(1);
    }
}

// keeperfx.cfg after the window is opened on this engine and saved (`pick`: the display mode chosen
// first; `inject`: INGAME_RES and FRONTEND_RES put back after Settings::load(), before the window opens)
QString afterSave(const char *engine, const char *cfg, const char *pick = "", bool inject = false)
{
    QTemporaryDir dir;
    const QString copy = dir.filePath("test_settingssave");
    if (!dir.isValid() || !QFile::copy(QCoreApplication::applicationFilePath(), copy)) {
        std::printf("FAIL cannot copy the test into a temporary folder\n");
        std::exit(1);
    }
    QFile::setPermissions(copy, QFile::permissions(copy) | QFile::ExeOwner);
    write(dir.filePath("version.txt"), QByteArray(engine) + "\n");
    write(dir.filePath("keeperfx.cfg"), cfg);
    write(dir.filePath("keeperfx-launcher-qt.cfg"), "");

    QProcess run;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("SETTINGSSAVE_RUN", "1");
    env.insert("QT_QPA_PLATFORM", "offscreen");
    env.insert("QT_LOGGING_RULES", "*.debug=false;*.info=false;*.warning=false");
    env.remove("QT_SCALE_FACTOR");
    run.setProcessEnvironment(env);
    run.setProcessChannelMode(QProcess::ForwardedOutputChannel);
    run.start(copy, {QString::fromUtf8(pick), inject ? "inject" : ""});
    run.waitForFinished(120000);
    if (run.exitStatus() != QProcess::NormalExit || run.exitCode() != 0) {
        ++g_failures;
    }

    QFile file(dir.filePath("keeperfx.cfg"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        std::printf("FAIL keeperfx.cfg is gone\n");
        std::exit(1);
    }
    return QString::fromUtf8(file.readAll());
}

} // namespace

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IOLBF, 0); // in order with the copies' lines
    if (qEnvironmentVariableIsSet("SETTINGSSAVE_RUN")) {
        return runOne(argc, argv);
    }
    QCoreApplication core(argc, argv);

    const char *playersCfg =
        "INSTALL_PATH=./\n"
        "SCREENSHOT=PNG\n"
        "INGAME_RES=1280x800w32 1024x768x32 DESKTOP_FULL\n"
        "FRONTEND_RES=640x480x32 800x600w32 DESKTOP\n"
        "DISPLAY_NUMBER=1\n";

    std::printf("the stable 1.4.0.6332 engine\n");
    {
        const QString cfg = afterSave("1.4.0.6332", playersCfg);
        expect(valueIn(cfg, "INGAME_RES") == "1280x800w32 1024x768x32 DESKTOP_FULL"
                   && valueIn(cfg, "FRONTEND_RES") == "640x480x32 800x600w32 DESKTOP",
               "Save writes the INGAME_RES and FRONTEND_RES it read");
        expect(valueIn(cfg, "DISPLAY_MODE").isNull() && valueIn(cfg, "RESOLUTION").isNull(), "and no DISPLAY_MODE or RESOLUTION");
    }
    {
        const QString cfg = afterSave("1.4.0.6332", (QByteArray(playersCfg) + "DISPLAY_MODE=FULLSCREEN\nRESOLUTION=1920x1080\n").constData());
        expect(valueIn(cfg, "INGAME_RES") == "1280x800w32 1024x768x32 DESKTOP_FULL"
                   && valueIn(cfg, "FRONTEND_RES") == "640x480x32 800x600w32 DESKTOP"
                   && valueIn(cfg, "DISPLAY_MODE").isNull() && valueIn(cfg, "RESOLUTION").isNull(),
               "with DISPLAY_MODE and RESOLUTION left over beside them, Save writes the same and removes those");
    }
    {
        const QString cfg = afterSave("1.4.0.6332", "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\nSCREENSHOT=PNG\n");
        // The rows left as they show, Save keeps the one entry going back wrote; it used to add the other
        // two rows as they first show (1024x768 fullscreen), sizes the player never chose
        expect(valueIn(cfg, "INGAME_RES") == "1280x800w32"
                   && valueIn(cfg, "FRONTEND_RES") == "640x480w32 1280x800w32 1280x800w32"
                   && valueIn(cfg, "DISPLAY_MODE").isNull() && valueIn(cfg, "RESOLUTION").isNull(),
               "gone back from WINDOWED 1280x800: the window shows and saves a 1280x800 window first, menus in it");
    }
    {
        const QString cfg = afterSave("1.4.0.6332", "INSTALL_PATH=./\nDISPLAY_MODE=SPAN_ALL\nRESOLUTION=1280x800\n");
        // No row shows ALL, so the rows as they first show are not what the player chose
        expect(valueIn(cfg, "INGAME_RES") == "ALL" && valueIn(cfg, "FRONTEND_RES") == "640x480w32 ALL ALL",
               "gone back from SPAN_ALL: Save keeps INGAME_RES=ALL and the menus' ALL, which no row shows");
    }
    {
        const QString cfg = afterSave("1.4.0.6332", "INSTALL_PATH=./\nINGAME_RES=1280x800w32 1024x768w32 800x600w32 640x480w32\n"
                                                    "FRONTEND_RES=640x480w32 800x600w32 1024x768w32\n");
        expect(valueIn(cfg, "INGAME_RES") == "1280x800w32 1024x768w32 800x600w32 640x480w32",
               "Save keeps a fourth INGAME_RES entry, past the three rows");
    }
    const char *spanAll = "INSTALL_PATH=./\nDISPLAY_MODE=SPAN_ALL\nRESOLUTION=1280x800\n";
    const char *fourEntries = "INSTALL_PATH=./\nINGAME_RES=1280x800w32 1024x768w32 800x600w32 640x480w32\n"
                              "FRONTEND_RES=640x480w32 800x600w32 1024x768w32\n";
    {
        const QString cfg = afterSave("1.4.0.6332", spanAll, "1280x800");
        // The row showed no mode of its own for ALL, so its first, Fullscreen
        expect(valueIn(cfg, "INGAME_RES") == "1280x800x32" && valueIn(cfg, "FRONTEND_RES") == "640x480w32 ALL ALL",
               "gone back from SPAN_ALL, a size picked in the first row is the one entry; the menus' line stays");
    }
    {
        const QString cfg = afterSave("1.4.0.6332", spanAll, "=");
        expect(valueIn(cfg, "INGAME_RES") != "ALL" && words(valueIn(cfg, "INGAME_RES")).size() == 1,
               "picking the size the first row already shows saves it, in place of ALL");
    }
    {
        const QString cfg = afterSave("1.4.0.6332", spanAll, "f2:1280x800");
        expect(valueIn(cfg, "INGAME_RES") == "ALL" && valueIn(cfg, "FRONTEND_RES") == "640x480w32 1280x800x32 ALL",
               "a size picked in the second menu row changes that entry only: the third stays ALL");
    }
    {
        const QString cfg = afterSave("1.4.0.6332", "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\n", "1024x768");
        expect(valueIn(cfg, "INGAME_RES") == "1024x768w32" && valueIn(cfg, "FRONTEND_RES") == "640x480w32 1280x800w32 1280x800w32",
               "gone back from WINDOWED, a size picked in the first row is still the one entry, no rows added");
    }
    {
        const QString cfg = afterSave("1.4.0.6332", fourEntries, "2:1280x800");
        expect(valueIn(cfg, "INGAME_RES") == "1280x800w32 1280x800w32 800x600w32 640x480w32",
               "a size picked in the second row changes that entry; the others, and the fourth, stay");
    }

    std::printf("the 1.4.0.6360 engine, with DISPLAY_MODE and RESOLUTION\n");
    {
        const QString cfg = afterSave("1.4.0.6360 alpha", playersCfg);
        expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800 1024x768 DESKTOP",
               "the player's INGAME_RES is shown and saved as DISPLAY_MODE=WINDOWED, RESOLUTION=1280x800 1024x768 DESKTOP");
        expect(valueIn(cfg, "INGAME_RES").isNull() && valueIn(cfg, "FRONTEND_RES").isNull(), "and no INGAME_RES or FRONTEND_RES");
    }
    {
        const QString cfg = afterSave("1.4.0.6360 alpha", "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\n", "", true);
        expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800"
                   && valueIn(cfg, "INGAME_RES").isNull() && valueIn(cfg, "FRONTEND_RES").isNull(),
               "Save itself removes an INGAME_RES and FRONTEND_RES that are there when the window opens");
    }
    {
        const char *windowed = "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\n";
        const QString cfg = afterSave("1.4.0.6360 alpha", windowed);
        expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800",
               "RESOLUTION=1280x800 opened and saved stays 1280x800: the rows left at None add no size");
    }
    {
        const QString cfg = afterSave("1.4.0.6360 alpha",
            "INSTALL_PATH=./\nDISPLAY_MODE=fullscreen\nRESOLUTION=1366X768 2560x1440 1366x769 DESKTOP\n", "");
        expect(valueIn(cfg, "DISPLAY_MODE") == "FULLSCREEN" && valueIn(cfg, "RESOLUTION") == "2560x1440 1366x769 DESKTOP",
               "as the engine reads them: DISPLAY_MODE in any case, a size it skips (1366X768) skipped, a custom size kept");
    }
    {
        const QString cfg = afterSave("1.4.0.6360 alpha",
            "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800 1024x768 800x600 640x480 DESKTOP\n");
        expect(valueIn(cfg, "RESOLUTION") == "1280x800 1024x768 800x600 640x480 DESKTOP",
               "sizes past the window's three rows are kept, in order");
    }
    {
        const QString cfg = afterSave("1.4.0.6360 alpha", "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\n", "SPAN_ALL");
        expect(valueIn(cfg, "DISPLAY_MODE") == "SPAN_ALL" && valueIn(cfg, "RESOLUTION") == "1280x800",
               "a display mode chosen in the window is saved, the sizes kept for when it is windowed again");
    }
    {
        const QString cfg = afterSave("1.4.0.6360 alpha", "INSTALL_PATH=./\nRESOLUTION=1280x800\n");
        expect(valueIn(cfg, "DISPLAY_MODE") == "BORDERLESS" && valueIn(cfg, "RESOLUTION") == "1280x800",
               "RESOLUTION without DISPLAY_MODE: shown and saved as the engine has it, borderless");
    }
    {
        const QString cfg = afterSave("1.4.0.6360 alpha", "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=\n");
        expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "DESKTOP",
               "an empty RESOLUTION= line, which the engine reads as the desktop's size, is shown and saved as DESKTOP");
    }
    {
        const QString cfg = afterSave("1.4.0.6360 alpha", "INSTALL_PATH=./\nSCREENSHOT=PNG\n");
        expect(valueIn(cfg, "DISPLAY_MODE") == "BORDERLESS" && valueIn(cfg, "RESOLUTION") == "DESKTOP",
               "a keeperfx.cfg with no display settings at all: what the engine uses then, borderless at the desktop's size");
    }

    if (g_failures > 0) {
        std::printf("\n%d settings save check(s) FAILED\n", g_failures);
        return 1;
    }
    std::printf("\nall settings save checks passed\n");
    return 0;
}
