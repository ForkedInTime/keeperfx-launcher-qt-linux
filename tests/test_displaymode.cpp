// Standalone tests for keeperfx.cfg's display settings on engines with DISPLAY_MODE and RESOLUTION
// (new_display_mode): INGAME_RES read the way the engine reads it (src/displaymode.h), and the real
// Settings::load() writing a player's INGAME_RES into the new keys before the release's defaults,
// which have both, are copied in.
//
// Settings::load() reads the files next to the program, so for those checks the test copies itself
// into a temporary folder for each case, with a version.txt and the .cfg files, and runs that copy.
// src/settings.cpp, settingscfgformat.cpp and kfxversion.cpp are compiled in; only ApiClient's three
// network entry points are stubbed, and nothing under test reaches them.
//
// Build and run:
//   tests/run.sh
#include "apiclient.h"
#include "cfgmerge.h"
#include "displaymode.h"
#include "kfxversion.h"
#include "settings.h"

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>

QJsonObject ApiClient::getLatestStable() { return QJsonObject(); }
QJsonObject ApiClient::getLatestAlpha() { return QJsonObject(); }
std::optional<QMap<QString, QString>> ApiClient::getGameFileList(KfxVersion::ReleaseType, QString) { return std::nullopt; }

static int g_failures = 0;

static void expect(bool ok, const QString &what)
{
	std::printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
	if (!ok) {
		++g_failures;
	}
}

static void expectTranslation(const char *ingameRes, const char *wantMode, const char *wantSizes, const char *what)
{
	QString mode = "(unset)";
	QString sizes = "(unset)";
	const bool translated = DisplayMode::translateLegacyResolutions(ingameRes, &mode, &sizes);
	const bool ok = wantMode ? (translated && mode == wantMode && sizes == wantSizes)
	                         : (!translated && mode == "(unset)" && sizes == "(unset)");
	expect(ok, QString("%1: \"%2\"").arg(what, ingameRes));
	if (!ok) {
		std::printf("       got %s, \"%s\" / \"%s\"; want %s\n", translated ? "translated" : "nothing", qPrintable(mode),
		            qPrintable(sizes), wantMode ? qPrintable(QString("%1 / %2").arg(wantMode, wantSizes)) : "nothing");
	}
}

// --- Settings::load() in a folder of its own ----------------------------------------------------

// The value `key` has in a .cfg file's text, as the launcher reads it; null if it has no line.
static QString valueIn(const QString &text, const QString &key)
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

static bool hasLine(const QString &text, const QString &key)
{
	return !valueIn(text, key).isNull();
}

static void write(const QString &path, const QByteArray &text)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(text) != text.size()) {
		std::printf("FAIL cannot write %s\n", qPrintable(path));
		std::exit(1);
	}
}

// A game folder of its own, with a copy of this test in it to start as the launcher
class GameFolder
{
public:
	GameFolder()
	{
		if (!dir.isValid() || !QFile::copy(QCoreApplication::applicationFilePath(), dir.filePath("test_displaymode"))) {
			std::printf("FAIL cannot copy the test into a temporary folder\n");
			std::exit(1);
		}
		const QString copy = dir.filePath("test_displaymode");
		QFile::setPermissions(copy, QFile::permissions(copy) | QFile::ExeOwner);
		put("keeperfx-launcher-qt.cfg", "CHECK_FOR_UPDATES_RELEASE=ALPHA\n");
	}

	// A file in the folder; null text: no such file
	void put(const char *name, const char *text)
	{
		if (text) {
			write(dir.filePath(name), text);
		} else {
			QFile::remove(dir.filePath(name));
		}
	}

	// keeperfx.cfg after the launcher starts once here. `launcherHolds`: the engine version the
	// launcher already holds (as right after an update or a change of release channel), or none.
	QString load(const char *launcherHolds = nullptr)
	{
		QProcess run;
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert("DISPLAYMODE_TEST_RUN", "1");
		env.insert("QT_LOGGING_RULES", "*.debug=false;*.info=false");
		run.setProcessEnvironment(env);
		run.setProcessChannelMode(QProcess::ForwardedChannels);
		run.start(dir.filePath("test_displaymode"), {launcherHolds ? launcherHolds : ""});
		if (!run.waitForFinished(60000) || run.exitStatus() != QProcess::NormalExit || run.exitCode() != 0) {
			std::printf("FAIL the launcher's settings did not load\n");
			std::exit(1);
		}
		QFile file(dir.filePath("keeperfx.cfg"));
		if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
			std::printf("FAIL keeperfx.cfg is gone\n");
			std::exit(1);
		}
		return QString::fromUtf8(file.readAll());
	}

private:
	QTemporaryDir dir;
};

// keeperfx.cfg after the launcher starts once in a folder with these files (`engine`: version.txt,
// none if null; `defaults`: _keeperfx.cfg, none if null)
static QString afterLoad(const char *engine, const char *cfg, const char *defaults, const char *launcherHolds = nullptr)
{
	GameFolder folder;
	folder.put("version.txt", engine ? (QByteArray(engine) + "\n").constData() : nullptr);
	folder.put("keeperfx.cfg", cfg);
	folder.put("_keeperfx.cfg", defaults);
	return folder.load(launcherHolds);
}

// The copy run by GameFolder::load(): the launcher's start, as far as the settings go
static int loadOnce(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc > 1 && argv[1][0] != '\0') {
		KfxVersion::currentVersion = KfxVersion::getVersionFromString(argv[1]);
	}
	Settings::load();
	QCoreApplication::processEvents(); // QSettings writes its changes from the event loop
	return 0;
}

// INGAME_RES as legacyResolutions() writes it for an engine from before DISPLAY_MODE, and what the
// engine with DISPLAY_MODE translates that back to
static void expectLegacy(const char *displayMode, const char *resolution, const char *want, const char *wantBackMode,
                         const char *wantBackSizes, const char *what)
{
	const QString ingameRes = DisplayMode::legacyResolutions(displayMode, resolution);
	QString mode, sizes;
	const bool back = DisplayMode::translateLegacyResolutions(ingameRes, &mode, &sizes);
	const bool ok = ingameRes == want && back && mode == wantBackMode && sizes == wantBackSizes;
	expect(ok, QString("%1: %2 \"%3\"").arg(what, displayMode, resolution));
	if (!ok) {
		std::printf("       got INGAME_RES=\"%s\", back as %s / \"%s\"; want \"%s\", back as %s / \"%s\"\n",
		            qPrintable(ingameRes), qPrintable(mode), qPrintable(sizes), want, wantBackMode, wantBackSizes);
	}
}

int main(int argc, char **argv)
{
	if (qEnvironmentVariableIsSet("DISPLAYMODE_TEST_RUN")) {
		return loadOnce(argc, argv);
	}
	QCoreApplication app(argc, argv);

	// --- INGAME_RES as the engine reads it (DisplaySettings_AddLegacyModeWord) ------------------
	std::printf("INGAME_RES\n");
	expectTranslation("DESKTOP DESKTOP_FULL 1920x1080x32", "BORDERLESS", "DESKTOP DESKTOP 1920x1080",
		"DESKTOP is borderless at the desktop's size; the first entry decides, later ones are sizes");
	expectTranslation("DESKTOP_FULL", "FULLSCREEN", "DESKTOP", "DESKTOP_FULL is real fullscreen at the desktop's size");
	expectTranslation("DESKTOP_FULL 1920x1080x32 1280x720w32", "FULLSCREEN", "DESKTOP 1920x1080 1280x720",
		"DESKTOP_FULL first: fullscreen, with the sizes after it");
	expectTranslation("desktop_full_x", "FULLSCREEN", "DESKTOP", "a word starting with DESKTOP_FULL, in any case, is fullscreen");
	expectTranslation("DESKTOP_FUL", "BORDERLESS", "DESKTOP", "DESKTOP_FUL is only DESKTOP: borderless");
	expectTranslation("1280x800w32", "WINDOWED", "1280x800", "WxHw32 is windowed");
	expectTranslation("1024x768x32", "FULLSCREEN", "1024x768", "WxHx32 is fullscreen");
	expectTranslation("ALL", "SPAN_ALL", "DESKTOP", "ALL is one window across every monitor");
	expectTranslation("640x480x32 1280x800w32 DESKTOP", "FULLSCREEN", "640x480 1280x800 DESKTOP",
		"every size is kept, in order, and the first entry decides the mode");
	expectTranslation("garbage", nullptr, nullptr, "a word the engine does not understand translates to nothing");
	expectTranslation("garbage 1280x800w32", "WINDOWED", "1280x800",
		"a word the engine does not understand is skipped and does not decide the mode");
	expectTranslation("", nullptr, nullptr, "empty translates to nothing");
	expectTranslation(" \t ", nullptr, nullptr, "only spaces and tabs translates to nothing");
	expectTranslation("desktop_Full All", "FULLSCREEN", "DESKTOP DESKTOP", "DESKTOP_FULL and ALL in any case");
	expectTranslation("all Desktop", "SPAN_ALL", "DESKTOP DESKTOP", "ALL and DESKTOP in any case");
	expectTranslation("1280X800W32 1024x768x32", "FULLSCREEN", "1024x768",
		"capital X or W is not understood (the engine's sscanf matches them as written)");
	expectTranslation("1280x800W32", nullptr, nullptr, "a capital W alone translates to nothing");
	expectTranslation("1280x800w32\t1920x1080x32", "WINDOWED", "1280x800 1920x1080", "entries apart by a tab");
	expectTranslation("1920x1080x32junk", "FULLSCREEN", "1920x1080", "the engine ignores what follows WxHxBPP");
	expectTranslation("1280x800x", nullptr, nullptr, "WxHx without a colour depth is not understood");
	expectTranslation("+1280x800w32", "WINDOWED", "1280x800", "a plus sign is a number to the engine");
	expectTranslation("0x0x32 1280x800w32", "FULLSCREEN", "DESKTOP 1280x800",
		"a size of 0 is the desktop's to the engine, so DESKTOP (RESOLUTION refuses 0x0)");
	expectTranslation("-640x480w32 1024x768x32", "WINDOWED", "320x480 1024x768",
		"a negative size still decides the mode; the engine raises it to 320x200 at least");
	expectTranslation("ALLx 1280x800w32", "SPAN_ALL", "DESKTOP 1280x800", "a word starting with ALL spans every monitor");

	// --- DISPLAY_MODE and RESOLUTION as the engine reads them ----------------------------------
	std::printf("DISPLAY_MODE and RESOLUTION\n");
	expect(DisplayMode::modeWord("windowed") == "WINDOWED", "DISPLAY_MODE in any case");
	expect(DisplayMode::modeWord("SPAN_ALL FULLSCREEN") == "SPAN_ALL", "DISPLAY_MODE: the first word counts");
	expect(DisplayMode::modeWord("span").isEmpty() && DisplayMode::modeWord("").isEmpty(),
		"DISPLAY_MODE: a word the engine does not know, or none, is no display mode");
	expect(DisplayMode::resolutionList("DESKTOP 1920x1080 1280x720") == QStringList({"DESKTOP", "1920x1080", "1280x720"}),
		"RESOLUTION: the release's default");
	expect(DisplayMode::resolutionList("desktop\t1280x800") == QStringList({"DESKTOP", "1280x800"}),
		"RESOLUTION: DESKTOP in any case, words apart by a tab");
	expect(DisplayMode::resolutionList("1920X1080 1920x1080w32 0x0 -1x5 1280x720") == QStringList({"1280x720"}),
		"RESOLUTION: capital X, anything after WxH, 0 and negative sizes are skipped");
	expect(DisplayMode::resolutionList("") == QStringList({"DESKTOP"}) && DisplayMode::resolutionList("foo") == QStringList({"DESKTOP"}),
		"RESOLUTION: with no size the engine understands, the desktop's");

	// --- DISPLAY_MODE and RESOLUTION written back as INGAME_RES, for an engine before them ------
	std::printf("back to INGAME_RES\n");
	expectLegacy("WINDOWED", "1280x800", "1280x800w32", "WINDOWED", "1280x800", "a window of a size");
	expectLegacy("WINDOWED", "1280x800 1024x768 DESKTOP", "1280x800w32 1024x768w32 DESKTOP", "WINDOWED",
		"1280x800 1024x768 DESKTOP", "every size in order; the desktop's size after the first is DESKTOP");
	expectLegacy("FULLSCREEN", "1920x1080 1280x720", "1920x1080x32 1280x720x32", "FULLSCREEN", "1920x1080 1280x720",
		"fullscreen at sizes");
	expectLegacy("FULLSCREEN", "DESKTOP", "DESKTOP_FULL", "FULLSCREEN", "DESKTOP", "fullscreen at the desktop's size is DESKTOP_FULL");
	expectLegacy("fullscreen", "DESKTOP 1280x720", "DESKTOP_FULL 1280x720x32", "FULLSCREEN", "DESKTOP 1280x720",
		"DISPLAY_MODE in any case");
	expectLegacy("BORDERLESS", "DESKTOP 1920x1080 1280x720", "DESKTOP", "BORDERLESS", "DESKTOP",
		"borderless is DESKTOP alone: its sizes open the same window");
	expectLegacy("SPAN_ALL", "1280x800", "ALL", "SPAN_ALL", "DESKTOP", "one window across every monitor is ALL alone");
	expectLegacy("", "", "DESKTOP", "BORDERLESS", "DESKTOP", "no display settings: borderless, as the engine has it");
	expectLegacy("sideways", "1280x800", "DESKTOP", "BORDERLESS", "DESKTOP", "a DISPLAY_MODE the engine does not know is borderless");
	expectLegacy("WINDOWED", "1280X800 junk", "DESKTOP", "BORDERLESS", "DESKTOP",
		"no size the engine understands is the desktop's; a window that size has no INGAME_RES, so DESKTOP");
	expectLegacy("WINDOWED", "DESKTOP 1280x800", "DESKTOP 1280x800w32", "BORDERLESS", "DESKTOP 1280x800",
		"a window at the desktop's size first comes back borderless (the older engines cannot open a 0x0 window)");

	// --- Settings::load(): INGAME_RES moves into the new keys before the defaults are copied ---
	std::printf("Settings::load()\n");
	const char *playersCfg =
		"; my own note\n"
		"INSTALL_PATH=./\n"
		"INGAME_RES=1280x800w32\n"
		"FRONTEND_RES=640x480x32 640x480x32 640x480x32\n"
		"SCREENSHOT=PNG\n";
	// The new release's keeperfx.cfg, as the AppImage and an update from the launcher leave it
	const char *newDefaults =
		"INSTALL_PATH=./\n"
		"\n"
		"; Window: WINDOWED, BORDERLESS (fullscreen window at desktop size), FULLSCREEN (real fullscreen) or SPAN_ALL (one window across every monitor).\n"
		"DISPLAY_MODE=BORDERLESS\n"
		"\n"
		"; Sizes for WINDOWED and FULLSCREEN: DESKTOP or WxH, e.g. 1920x1080. ALT+R steps through them. BORDERLESS always uses the desktop size.\n"
		"RESOLUTION=DESKTOP 1920x1080 1280x720\n"
		"\n"
		"DISPLAY_NUMBER=1\n"
		"SCREENSHOT=PNG\n";

	{
		const QString cfg = afterLoad("1.4.0.6360 alpha", playersCfg, newDefaults);
		expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800",
			"an old keeperfx.cfg with INGAME_RES=1280x800w32 is WINDOWED, 1280x800 on the new engine, not the defaults");
		expect(!hasLine(cfg, "INGAME_RES") && !hasLine(cfg, "FRONTEND_RES"), "INGAME_RES and FRONTEND_RES are gone");
		expect(valueIn(cfg, "DISPLAY_NUMBER") == "1", "the release's other new settings are still added");
		expect(cfg.startsWith("; my own note\nINSTALL_PATH=./\n"), "the player's own lines stay where they were");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha", playersCfg, newDefaults, "1.4.0.6332");
		expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800",
			"right after an update, while the launcher still holds the old version, the same");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha", playersCfg, nullptr);
		expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800"
			&& !hasLine(cfg, "INGAME_RES") && !hasLine(cfg, "FRONTEND_RES"),
			"without a _keeperfx.cfg (the AUR package) the same");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha",
			"INSTALL_PATH=./\nDISPLAY_MODE=FULLSCREEN\nINGAME_RES=1280x800w32\n", newDefaults);
		expect(valueIn(cfg, "DISPLAY_MODE") == "FULLSCREEN" && valueIn(cfg, "RESOLUTION") == "DESKTOP 1920x1080 1280x720"
			&& !hasLine(cfg, "INGAME_RES"),
			"with DISPLAY_MODE already set, INGAME_RES (which the engine ignores then) is not translated, only removed");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha", "INSTALL_PATH=./\nDISPLAY_MODE=sideways\nINGAME_RES=ALL\n", nullptr);
		expect(valueIn(cfg, "DISPLAY_MODE") == "SPAN_ALL" && valueIn(cfg, "RESOLUTION") == "DESKTOP",
			"a DISPLAY_MODE the engine does not know does not stop it reading INGAME_RES, so neither does it here");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha", "INSTALL_PATH=./\nINGAME_RES=garbage\n", newDefaults);
		expect(valueIn(cfg, "DISPLAY_MODE") == "BORDERLESS" && valueIn(cfg, "RESOLUTION") == "DESKTOP 1920x1080 1280x720"
			&& !hasLine(cfg, "INGAME_RES"),
			"an INGAME_RES the engine understands nothing of leaves the defaults, as the engine would");
	}
	{
		const char *migrated = "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\n";
		expect(afterLoad("1.4.0.6360 alpha", migrated, nullptr) == migrated, "a file already in the new keys is not touched");
	}
	{
		// The stable engine and its own release copy, which still has the old keys
		const char *stableDefaults = "INSTALL_PATH=./\nINGAME_RES=DESKTOP_FULL 1920x1080x32\nFRONTEND_RES=640x480x32\nSCREENSHOT=PNG\n";
		expect(afterLoad("1.4.0.6332", playersCfg, stableDefaults) == playersCfg, "the stable 1.4.0.6332 engine: keeperfx.cfg is not touched");
		expect(afterLoad("1.4.0.6359 alpha", playersCfg, nullptr) == playersCfg, "an engine before 1.4.0.6360: keeperfx.cfg is not touched");
	}

	// --- After an update from a launcher that does not know the new keys -----------------------
	std::printf("Settings::load() after an older launcher copied the defaults in\n");
	// What that launcher leaves: the player's lines, then the release's keys the file lacked
	const char *copiedState =
		"; my own note\n"
		"INSTALL_PATH=./\n"
		"INGAME_RES=1280x800w32\n"
		"FRONTEND_RES=640x480x32 640x480x32 640x480x32\n"
		"SCREENSHOT=PNG\n"
		"\n"
		"; Window: WINDOWED, BORDERLESS (fullscreen window at desktop size), FULLSCREEN (real fullscreen) or SPAN_ALL (one window across every monitor).\n"
		"DISPLAY_MODE=BORDERLESS\n"
		"\n"
		"; Sizes for WINDOWED and FULLSCREEN: DESKTOP or WxH, e.g. 1920x1080. ALT+R steps through them. BORDERLESS always uses the desktop size.\n"
		"RESOLUTION=DESKTOP 1920x1080 1280x720\n"
		"\n"
		"DISPLAY_NUMBER=1\n";
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha", copiedState, newDefaults);
		expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800"
			&& !hasLine(cfg, "INGAME_RES") && !hasLine(cfg, "FRONTEND_RES"),
			"INGAME_RES=1280x800w32 beside the defaults' DISPLAY_MODE and RESOLUTION: WINDOWED, 1280x800");
		expect(cfg.startsWith("; my own note\nINSTALL_PATH=./\n"), "the player's own lines stay where they were");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha",
			"INSTALL_PATH=./\nINGAME_RES=DESKTOP_FULL\nDISPLAY_MODE=BORDERLESS\nRESOLUTION=DESKTOP\n", nullptr);
		expect(valueIn(cfg, "DISPLAY_MODE") == "FULLSCREEN" && valueIn(cfg, "RESOLUTION") == "DESKTOP" && !hasLine(cfg, "INGAME_RES"),
			"without a _keeperfx.cfg the defaults are the engine's, BORDERLESS and DESKTOP: INGAME_RES=DESKTOP_FULL is FULLSCREEN");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha",
			"INSTALL_PATH=./\nINGAME_RES=1280x800w32\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1920x1080\n", newDefaults);
		expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1920x1080" && !hasLine(cfg, "INGAME_RES"),
			"DISPLAY_MODE and RESOLUTION set by hand beside INGAME_RES stay, as the engine reads them; INGAME_RES goes");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha",
			"INSTALL_PATH=./\nINGAME_RES=1280x800w32\nDISPLAY_MODE=BORDERLESS\nRESOLUTION=DESKTOP 1920x1080 1280x720\n",
			"INSTALL_PATH=./\nDISPLAY_MODE=FULLSCREEN\nRESOLUTION=DESKTOP 1920x1080 1280x720\n");
		expect(valueIn(cfg, "DISPLAY_MODE") == "BORDERLESS" && valueIn(cfg, "RESOLUTION") == "DESKTOP 1920x1080 1280x720"
			&& !hasLine(cfg, "INGAME_RES"),
			"a DISPLAY_MODE other than the release copy's was chosen, so it stays");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha", "INSTALL_PATH=./\nINGAME_RES=1280x800w32\nDISPLAY_MODE=BORDERLESS\n", newDefaults);
		expect(valueIn(cfg, "DISPLAY_MODE") == "BORDERLESS" && valueIn(cfg, "RESOLUTION") == "DESKTOP 1920x1080 1280x720"
			&& !hasLine(cfg, "INGAME_RES"),
			"DISPLAY_MODE alone, even the default's, was set by hand (a launcher copies both): it stays");
	}
	{
		const QString cfg = afterLoad("1.4.0.6360 alpha", "INSTALL_PATH=./\nINGAME_RES=1280x800w32\nRESOLUTION=1280x720\n", newDefaults);
		expect(valueIn(cfg, "DISPLAY_MODE") == "BORDERLESS" && valueIn(cfg, "RESOLUTION") == "1280x720" && !hasLine(cfg, "INGAME_RES"),
			"RESOLUTION without DISPLAY_MODE: the engine ignores INGAME_RES and is borderless; so is the file");
	}
	{
		QString key, value;
		expect(CfgMerge::parseSetting("RESOLUTION=", &key, &value) && key == "RESOLUTION" && value.isEmpty(),
			"an empty RESOLUTION= line is a setting to the launcher, as it is to the engine (which clears its sizes)");
		const QString cfg = afterLoad("1.4.0.6360 alpha", "INSTALL_PATH=./\nINGAME_RES=1280x800w32\nRESOLUTION=\n", newDefaults);
		expect(valueIn(cfg, "DISPLAY_MODE") == "BORDERLESS" && hasLine(cfg, "RESOLUTION") && valueIn(cfg, "RESOLUTION").isEmpty()
			&& !hasLine(cfg, "INGAME_RES"),
			"an empty RESOLUTION= line makes the engine ignore INGAME_RES (the desktop's size, borderless); the file the same");
	}

	// --- Back to an engine from before the new keys, and forward again ------------------------
	std::printf("Settings::load() going back to an older engine\n");
	const char *oldDefaults = "INSTALL_PATH=./\nFRONTEND_RES=640x480w32 DESKTOP DESKTOP\nINGAME_RES=DESKTOP DESKTOP_FULL 1920x1080x32\nSCREENSHOT=PNG\n";
	{
		GameFolder folder;
		folder.put("version.txt", "1.4.0.6332\n");
		folder.put("keeperfx.cfg", "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\nSCREENSHOT=PNG\n");
		folder.put("_keeperfx.cfg", oldDefaults);
		QString cfg = folder.load("1.4.0.6360 alpha"); // the launcher switching channels still holds the alpha
		expect(valueIn(cfg, "INGAME_RES") == "1280x800w32" && valueIn(cfg, "FRONTEND_RES") == "640x480w32 1280x800w32 1280x800w32"
			&& !hasLine(cfg, "DISPLAY_MODE") && !hasLine(cfg, "RESOLUTION"),
			"WINDOWED 1280x800 on 1.4.0.6332: INGAME_RES=1280x800w32, a 1280x800 window there, menus in it, and no new keys");

		cfg = folder.load();
		expect(valueIn(cfg, "INGAME_RES") == "1280x800w32", "started again on 1.4.0.6332: the same");

		folder.put("version.txt", "1.4.0.6360 alpha\n");
		folder.put("_keeperfx.cfg", newDefaults);
		cfg = folder.load("1.4.0.6332");
		expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800"
			&& !hasLine(cfg, "INGAME_RES") && !hasLine(cfg, "FRONTEND_RES"),
			"and back on 1.4.0.6360: WINDOWED 1280x800 again");
	}
	{
		const QString cfg = afterLoad("1.4.0.6332", "INSTALL_PATH=./\nDISPLAY_MODE=FULLSCREEN\nRESOLUTION=DESKTOP\n", nullptr);
		expect(valueIn(cfg, "INGAME_RES") == "DESKTOP_FULL" && valueIn(cfg, "FRONTEND_RES") == "640x480w32 DESKTOP_FULL DESKTOP_FULL"
			&& !hasLine(cfg, "DISPLAY_MODE") && !hasLine(cfg, "RESOLUTION"),
			"FULLSCREEN at the desktop's size on 1.4.0.6332, with no _keeperfx.cfg: DESKTOP_FULL");
	}
	{
		const char *stable = "INSTALL_PATH=./\nINGAME_RES=1024x768w32\nFRONTEND_RES=640x480w32 DESKTOP DESKTOP\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\nSCREENSHOT=PNG\n";
		expect(afterLoad("1.4.0.6332", stable, oldDefaults) == stable,
			"on 1.4.0.6332 an INGAME_RES that is there stays, and the new keys beside it are left for Save");
	}

	// --- No engine version to go by ------------------------------------------------------------
	std::printf("Settings::load() without an engine version\n");
	{
		GameFolder folder;
		folder.put("keeperfx.cfg", playersCfg);
		folder.put("_keeperfx.cfg", newDefaults);
		QString cfg = folder.load();
		expect(valueIn(cfg, "INGAME_RES") == "1280x800w32" && valueIn(cfg, "DISPLAY_MODE") == "BORDERLESS",
			"no version.txt: INGAME_RES is not translated (the defaults are copied in beside it, as before)");
		folder.put("version.txt", "1.4.0.6360 alpha\n");
		cfg = folder.load();
		expect(valueIn(cfg, "DISPLAY_MODE") == "WINDOWED" && valueIn(cfg, "RESOLUTION") == "1280x800" && !hasLine(cfg, "INGAME_RES"),
			"with version.txt back, the copied defaults give way: WINDOWED 1280x800");
	}
	{
		const char *alpha = "INSTALL_PATH=./\nDISPLAY_MODE=WINDOWED\nRESOLUTION=1280x800\n";
		GameFolder folder;
		folder.put("keeperfx.cfg", alpha);
		folder.put("keeperfx", ""); // an engine binary: the launcher's own guess at the version is an old one
		expect(folder.load() == alpha, "no version.txt beside an engine binary: DISPLAY_MODE and RESOLUTION are not written back");
		folder.put("version.txt", "not a version\n");
		expect(folder.load() == alpha, "a version.txt with no version in it: the same");
		expect(folder.load("1.4.0.6332") == alpha, "nor when the launcher holds an older version");
	}

	if (g_failures > 0) {
		std::printf("\n%d display mode test(s) FAILED.\n", g_failures);
		return 1;
	}
	std::printf("\nall display mode tests passed\n");
	return 0;
}
