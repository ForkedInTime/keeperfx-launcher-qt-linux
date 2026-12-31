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

// keeperfx.cfg after the launcher starts once in a folder with these files (no defaults: no
// _keeperfx.cfg). `staleVersion`: the launcher already holds the engine version it started with
// (1.4.0.6332), as after an update.
static QString afterLoad(const char *engine, const char *cfg, const char *defaults, bool staleVersion = false)
{
	QTemporaryDir dir;
	const QString copy = dir.filePath("test_displaymode");
	if (!dir.isValid() || !QFile::copy(QCoreApplication::applicationFilePath(), copy)) {
		std::printf("FAIL cannot copy the test into a temporary folder\n");
		std::exit(1);
	}
	QFile::setPermissions(copy, QFile::permissions(copy) | QFile::ExeOwner);
	write(dir.filePath("version.txt"), QByteArray(engine) + "\n");
	write(dir.filePath("keeperfx.cfg"), cfg);
	write(dir.filePath("keeperfx-launcher-qt.cfg"), "CHECK_FOR_UPDATES_RELEASE=ALPHA\n");
	if (defaults) {
		write(dir.filePath("_keeperfx.cfg"), defaults);
	}

	QProcess run;
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	env.insert("DISPLAYMODE_TEST_RUN", "1");
	env.insert("QT_LOGGING_RULES", "*.debug=false;*.info=false");
	run.setProcessEnvironment(env);
	run.setProcessChannelMode(QProcess::ForwardedChannels);
	run.start(copy, {staleVersion ? "stale" : "fresh"});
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

// The copy run by afterLoad(): the launcher's start, as far as the settings go
static int loadOnce(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc > 1 && QString(argv[1]) == "stale") {
		KfxVersion::currentVersion = KfxVersion::getVersionFromString("1.4.0.6332");
	}
	Settings::load();
	QCoreApplication::processEvents(); // QSettings writes its changes from the event loop
	return 0;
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
		const QString cfg = afterLoad("1.4.0.6360 alpha", playersCfg, newDefaults, true);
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
		const char *oldDefaults = "INSTALL_PATH=./\nINGAME_RES=DESKTOP_FULL 1920x1080x32\nFRONTEND_RES=640x480x32\nSCREENSHOT=PNG\n";
		expect(afterLoad("1.4.0.6332", playersCfg, oldDefaults) == playersCfg, "the stable 1.4.0.6332 engine: keeperfx.cfg is not touched");
		expect(afterLoad("1.4.0.6359 alpha", playersCfg, nullptr) == playersCfg, "an engine before 1.4.0.6360: keeperfx.cfg is not touched");
	}

	if (g_failures > 0) {
		std::printf("\n%d display mode test(s) FAILED.\n", g_failures);
		return 1;
	}
	std::printf("\nall display mode tests passed\n");
	return 0;
}
