#include "settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QScreen>
#include <QSettings>
#include <QWidget>
#include <QWindow>

#include "displaymode.h"
#include "kfxversion.h"
#include "settingscfgformat.h"

QSettings *Settings::kfxSettings;
QSettings *Settings::launcherSettings;

// clang-format off

QMap<QString, QVariant> Settings::defaultLauncherSettingsMap = {

    // Launcher settings
    // "CHECK_FOR_UPDATES_RELEASE" is hardcoded in 'copyMissingLauncherSettings()'
    {"CHECK_FOR_UPDATES_ENABLED", true},
    {"CHECK_FOR_UPDATES_INTERVAL_DAYS", 0},
    {"CHECK_FOR_UPDATES_LAST_TIMESTAMP", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
    {"AUTO_UPDATE", false},
    {"BACKUP_SAVES", false},
    {"WEBSITE_INTEGRATION_ENABLED", true},
    {"CRASH_REPORTING_ENABLED", true},
    {"CRASH_REPORTING_CONTACT", ""},
    {"OPEN_ON_GAME_SCREEN", false},
    {"GAME_HEAVY_LOG_ENABLED", false},
    {"PLAY_BUTTON_THEME", "dk-orange"},
    {"LAUNCHER_LANGUAGE", QLocale(QLocale::system().uiLanguages().value(0, QLocale::system().name())).name().left(2)}, // Get 2 letter language identifier
    {"SHOW_DIR_NAME_IN_WINDOW_TITLE", false},
    {"AUTO_REMOVE_LEFTOVER_FILES", false},
    {"CDN_ENDPOINT", "keeperfx.net"},
    {"LAUNCHER_UI_SCALE", "1.0"}, // whole-launcher UI scale (accessibility); applied via QT_SCALE_FACTOR at startup
    {"EXTRA_GAME_LAUNCH_OPTIONS", ""},

    // Stuff to remember
    {"SUPPRESS_ORIGINAL_DK_FOUND_MESSAGEBOX", false},
    {"SUPPRESS_MISSING_MUSIC_MESSAGEBOX", false},
    {"SUPPRESS_DISCORD_COMMUNITY_MESSAGEBOX", false},

    // Game executable parameters
    // These also go in the launcher config
    {"GAME_PARAM_NO_SOUND", false},
    {"GAME_PARAM_USE_CD_MUSIC", false},
    {"GAME_PARAM_NO_INTRO", false},
    {"GAME_PARAM_ALEX", false},
    {"GAME_PARAM_FPS", "20"},
    {"GAME_PARAM_HUMAN_PLAYER", "0"},
    {"GAME_PARAM_VID_SMOOTH", false},
    {"GAME_PARAM_PACKET_SAVE_ENABLED", false},
    {"GAME_PARAM_PACKET_SAVE_FILE_NAME", "packetsave.pck"},
};

QMap<QString, QString> Settings::gameSettingsParameterMap = {
    {"GAME_PARAM_NO_SOUND", "-nosound"},
    {"GAME_PARAM_USE_CD_MUSIC", "-cd"},
    {"GAME_PARAM_ALEX", "-alex"},
    // {"GAME_PARAM_VID_SMOOTH", "-vidsmooth"}, // Hardcoded: newer engines ignore it
    // {"GAME_PARAM_ALT_INPUT", "-altinput"}, // Hardcoded: engines with CAPTURE_CURSOR read the config instead
    // {"GAME_PARAM_FPS", "-fps %d"}, // Hardcoded
    // {"GAME_PARAM_HUMAN_PLAYER", "-human %d"}, // Hardcoded
    // {"GAME_PARAM_PACKET_SAVE_FILE_NAME", "-packetsave %s"}, // Hardcoded
    // {"GAME_PARAM_NO_INTRO", "-nointro"}, // Hardcoded
};

// clang-format on

QMap<QString, QString> Settings::localeToGameLanguageMap = {
    {"en", "ENG"},
    {"it", "ITA"},
    {"fr", "FRE"},
    {"es", "SPA"},
    {"nl", "DUT"},
    {"de", "GER"},
    {"pl", "POL"},
    {"sv", "SWE"},
    {"ja", "JPN"},
    {"ru", "RUS"},
    {"ko", "KOR"},
    {"cs", "CZE"},
    {"la", "LAT"},
    {"uk", "UKR"},
    {"pt", "POR"},
    {"zh-Hans", "CHI"}, // Simplified Chinese
    {"zh-Hant", "CHT"}, // Traditional Chinese
};

// Lists of strings that are truthy or falsy.
// We use these lists to typecast a boolean config value to an actual C++ boolean.
// This makes it easier to handle within the launcher codebase.
QStringList Settings::trueStrings = { "TRUE", "ON", "YES", "ENABLED", "ALWAYS" };
QStringList Settings::falseStrings = { "FALSE", "OFF", "NO", "DISABLED", "NEVER" };

// This is a list of KFX settings where we will force a string instead of doing boolean typecasting.
// Sometimes a KFX setting uses strings but also has one of the boolean strings as an option.
QStringList Settings::forceStringKfxSettings =
{
    "RESIZE_MOVIES",
    "ZOOM_TO_MOUSE",
    "ROTATE_AROUND_MOUSE",
};

// The engine's built-in default for a key that keeperfx.cfg has no line for (a cfg older than the
// key). Read as "off" or empty, Save wrote that back and changed the game: VSync and relative mouse
// mode off, sizes and ports written empty (which the engine reads as 0). An empty value counts as
// missing, so a "KEY=" left by an earlier Save reads the same way.
QMap<QString, QString> Settings::engineDefaultKfxSettingsMap = {
    {"VSYNC", "ON"},                         // bflib_video.c: vsync_enabled = 1
    {"RELATIVE_MOUSE_MODE", "ON"},           // main.cpp sets Ft_RelativeMouseMode before reading the cfg
    {"CAPTURE_CURSOR", "ON"},                // bflib_mouse.cpp: lbMouseGrab = true
    {"DELTA_TIME", "ON"},
    {"LOCK_CURSOR_IN_POSSESSION", "ON"},
    {"CURSOR_EDGE_CAMERA_PANNING", "ON"},
    {"STARTUP", "LEGAL FX INTRO"},
    {"MAX_ZOOM_DISTANCE", "100"},            // no line: the isometric view zooms out as far as 100 allows
    {"CREATURE_STATUS_SIZE", "16"},
    {"LINE_BOX_SIZE", "150"},
    {"HAND_SIZE", "100"},
    {"GUI_BLINK_RATE", "1"},
    {"NEUTRAL_FLASH_RATE", "1"},
    {"MULTIPLAYER_PORT", "5556"},
    {"API_PORT", "5599"},
    {"DISPLAY_MODE", "BORDERLESS"},          // DisplaySettings.cpp: kind = DWK_Borderless
    {"RESOLUTION", "DESKTOP"},               // DisplaySettings.cpp: an empty list is the desktop's size
};

QVariant Settings::getKfxSetting(QAnyStringView key)
{
    // Get value as a string
    QVariant value = kfxSettings->value(key);
    QString valueString = value.toString();

    // No line (or an empty one): read what the engine falls back to
    if (valueString.trimmed().isEmpty()) {
        auto engineDefault = Settings::engineDefaultKfxSettingsMap.constFind(key.toString());
        if (engineDefault != Settings::engineDefaultKfxSettingsMap.constEnd()) {
            valueString = engineDefault.value();
            value = valueString;
        }
    }

    // Fix for specific KeeperFX settings that use "ON"/"OFF" but should remain strings
    if (Settings::forceStringKfxSettings.contains(key)) {
        return valueString;
    }

    // Convert to upper case for boolean comparison
    QString checkString = valueString.toUpper();

    // True strings
    if (Settings::trueStrings.contains(checkString)) {
        return true;
    }

    // False strings
    if (Settings::falseStrings.contains(checkString)) {
        return false;
    }

    // Return the string value directly
    return value;
}

void Settings::setKfxSetting(QAnyStringView key, const QVariant &value)
{
    if (value.typeId() == QMetaType::Type::Bool && value == true) {
        kfxSettings->setValue(key, "TRUE");
        return;
    }

    if (value.typeId() == QMetaType::Type::Bool && value == false) {
        kfxSettings->setValue(key, "FALSE");
        return;
    }

    kfxSettings->setValue(key, value);
}

void Settings::removeKfxSetting(QAnyStringView key)
{
    if(kfxSettings->contains(key)){
        kfxSettings->remove(key);
    }
}

QVariant Settings::getLauncherSetting(QAnyStringView key)
{
    return launcherSettings->value(key);
}

void Settings::setLauncherSetting(QAnyStringView key, const QVariant &value)
{
    launcherSettings->setValue(key, value);
}

QFile Settings::getKfxConfigFile()
{
    return QFile(kfxSettings->fileName());
}

void Settings::load()
{
    // Get the CFG format used by the original keeperfx.cfg
    QSettings::Format settingsCfgFormat = SettingsCfgFormat::registerFormat();

    // Check if we need to load config files from the user appdata config
    if(KfxVersion::hasFunctionality("use_appdata_configs")){

        qInfo() << "Using AppData configs";

        kfxSettings = new QSettings(settingsCfgFormat, QSettings::UserScope, "keeperfx", "keeperfx");
        launcherSettings = new QSettings(settingsCfgFormat, QSettings::UserScope, "keeperfx", "launcher");

        // Display settings in the keys the installed engine reads first: the defaults copied next
        // carry its keys, which would otherwise take the place of the player's own
        migrateDisplaySettings();

        // Load default settings from config file in application directory
        // This is only done when we use config files in the appdata
        // Otherwise this file would be the one where we update our own settings
        copyMissingDefaultSettings();

    } else {

        kfxSettings = new QSettings(QCoreApplication::applicationDirPath() + "/keeperfx.cfg", settingsCfgFormat);
        launcherSettings = new QSettings(QCoreApplication::applicationDirPath() + "/keeperfx-launcher-qt.cfg", settingsCfgFormat);

        // Display settings in the keys the installed engine reads first: the defaults copied next
        // carry its keys, which would otherwise take the place of the player's own
        migrateDisplaySettings();
    }

    // Copy missing alpha settings from the '_keeperfx.cfg' file
    copyMissingAlphaSettings();

    // Log the paths
    qInfo() << "KeeperFX Settings File:" << kfxSettings->fileName();
    qInfo() << "Launcher Settings File:" << launcherSettings->fileName();

    // Copy missing launcher settings
    Settings::copyMissingLauncherSettings();
}

void Settings::copyMissingSettings(QSettings *fromSettingsFile, QSettings *toSettingsFile)
{
    // File not loaded
    if (fromSettingsFile->allKeys().isEmpty()) {
        qDebug() << "New settings file not loaded. File not found or it contains no keys";
        return;
    }

    // Loop through all keys in the new settings file default 'keeperfx.cfg'
    foreach (const QString &key, fromSettingsFile->allKeys()) {
        // Get the value
        QVariant value = fromSettingsFile->value(key);
        QString valueString = value.toString();

        // Fix RESIZE_MOVIES
        if (key == "RESIZE_MOVIES") {
            if (valueString == "ON" || valueString == "YES" || valueString == "TRUE") {
                value = "FIT";
            }
        }

        // Check if user kfx settings misses this key
        if (!toSettingsFile->contains(key)) {
            // Copy the setting
            toSettingsFile->setValue(key, value);
            qDebug() << "Copied setting:" << key << "=" << value.toString();
        }
    }
}

// From the engine with DISPLAY_MODE and RESOLUTION on, INGAME_RES and FRONTEND_RES are gone. The engine
// still reads INGAME_RES while neither new key is set, but the release's defaults have both, so copying
// them in would silently replace the player's own INGAME_RES with the defaults' display mode and sizes.
// This writes the player's INGAME_RES into the new keys first, as the engine reads it (displaymode.h),
// also when an older launcher has already copied the defaults' new keys in beside it. Going back to an
// engine from before the new keys, it writes them back as INGAME_RES the same way.
void Settings::migrateDisplaySettings()
{
    // The engine in the game's folder now, from its version.txt: at the launcher's start no version
    // is loaded yet, and right after an update the loaded one is the version before it. Without a
    // version.txt nothing is changed either way (the other ways of finding the version guess an old
    // one); the defaults copied in meanwhile are recognised once it is back.
    const QString installed = KfxVersion::getVersionFromString(KfxVersion::getVersionStringFromVersionTxt()).version;
    if (installed == KfxVersion::VersionInfo().version) { // what it is when there is no version number to read
        qInfo() << "Display settings left as they are: no engine version in version.txt";
        return;
    }

    const QString ingameRes = kfxSettings->value("INGAME_RES").toString();
    const QString displayMode = kfxSettings->value("DISPLAY_MODE").toString();
    const QString resolution = kfxSettings->value("RESOLUTION").toString();

    DisplayMode::Change change;
    if (KfxVersion::hasFunctionality("new_display_mode", installed)) {
        // The defaults an older launcher would have copied in: the release's own copy's
        DisplayMode::Defaults defaults;
        const QString releaseCfgPath = QCoreApplication::applicationDirPath() + "/_keeperfx.cfg";
        if (QFile::exists(releaseCfgPath)) {
            QSettings releaseCfg(releaseCfgPath, SettingsCfgFormat::registerFormat());
            defaults.displayMode = releaseCfg.value("DISPLAY_MODE", defaults.displayMode).toString();
            defaults.resolution = releaseCfg.value("RESOLUTION", defaults.resolution).toString();
        }
        change = DisplayMode::migrate(*kfxSettings, defaults);
    } else {
        change = DisplayMode::restoreLegacy(*kfxSettings);
    }

    switch (change) {
    case DisplayMode::Change::None:
        break;
    case DisplayMode::Change::Translated:
        qInfo() << "INGAME_RES" << ingameRes << "replaced by DISPLAY_MODE" << kfxSettings->value("DISPLAY_MODE").toString()
                << "and RESOLUTION" << kfxSettings->value("RESOLUTION").toString();
        break;
    case DisplayMode::Change::ReplacedCopiedDefaults:
        qInfo() << "DISPLAY_MODE" << displayMode << "and RESOLUTION" << resolution
                << "are the defaults copied in beside INGAME_RES" << ingameRes << "; replaced by DISPLAY_MODE"
                << kfxSettings->value("DISPLAY_MODE").toString() << "and RESOLUTION" << kfxSettings->value("RESOLUTION").toString();
        break;
    case DisplayMode::Change::KeptChosen:
        qInfo() << "DISPLAY_MODE" << displayMode << "and RESOLUTION" << resolution
                << "are not the defaults and stay, as the engine reads them; INGAME_RES" << ingameRes << "removed";
        break;
    case DisplayMode::Change::NothingUnderstood:
        qInfo() << "INGAME_RES" << ingameRes << "has no entry the engine understands; removed";
        break;
    case DisplayMode::Change::Restored:
        qInfo() << "DISPLAY_MODE" << displayMode << "and RESOLUTION" << resolution << "written back as INGAME_RES"
                << kfxSettings->value("INGAME_RES").toString() << "for engine" << installed;
        break;
    }
}

void Settings::copyMissingDefaultSettings()
{
    // This is only useful when we use config files in the user appdata dir
    if(KfxVersion::hasFunctionality("use_appdata_configs") == false){
        return;
    }

    // Try and load default KFX settings from 'keeperfx.cfg' in the app dir
    QSettings *defaultKfxSettings = new QSettings(
        QCoreApplication::applicationDirPath() + "/keeperfx.cfg",
        SettingsCfgFormat::registerFormat()
    );

    copyMissingSettings(defaultKfxSettings, kfxSettings);
}

void Settings::copyMissingAlphaSettings()
{
    QString alphaSettingsFilePath(QCoreApplication::applicationDirPath() + "/_keeperfx.cfg");

    // Check if settings file exists
    QFile alphaSettingsFile(alphaSettingsFilePath);
    if(alphaSettingsFile.exists() == false){
        return;
    }

    // Copy new settings
    QSettings *newAlphaSettings = new QSettings(alphaSettingsFilePath, SettingsCfgFormat::registerFormat());
    copyMissingSettings(newAlphaSettings, kfxSettings);
}

void Settings::copyMissingLauncherSettings()
{
    // Loop trough default launcher settings
    for (auto it = defaultLauncherSettingsMap.begin(); it != defaultLauncherSettingsMap.end(); ++it) {

        // Check if we are missing this setting
        if (!launcherSettings->contains(it.key())) {

            // Copy the setting
            launcherSettings->setValue(it.key(), it.value());
            qDebug() << "Copied launcher setting from defaults:" << it.key() << "=" << it.value().toString();
        }
    }

    // Set correct release type path
    QString updateReleaseTypeKey("CHECK_FOR_UPDATES_RELEASE");
    QString updateReleaseTypeValue;
    if(!launcherSettings->contains(updateReleaseTypeKey)){

        // Get current version from KeeperFX binary
        if(KfxVersion::loadCurrentVersion() == true){
            updateReleaseTypeValue = KfxVersion::currentVersion.type == KfxVersion::ReleaseType::ALPHA ? "ALPHA" : "STABLE";
        } else {
            updateReleaseTypeValue = "STABLE";
        }

        // Set key
        launcherSettings->setValue(updateReleaseTypeKey, updateReleaseTypeValue);
        qDebug() << "Set launcher setting automatically:" << updateReleaseTypeKey << "=" << updateReleaseTypeValue;
    }
}

QStringList Settings::getGameSettingsParameters()
{
    QStringList paramList;

    // Loop trough parameters
    for (auto it = Settings::gameSettingsParameterMap.begin(); it != Settings::gameSettingsParameterMap.end(); ++it) {
        if (Settings::getLauncherSetting(it.key()).toBool() == true) {
            paramList << it.value();
        }
    }

    // Add no intro
    // We hardcode this one because it's different for game versions that have the STARTUP cfg option
    if (KfxVersion::hasFunctionality("startup_config_option") == false) {
        if (Settings::getLauncherSetting("GAME_PARAM_NO_INTRO").toBool() == true) {
            paramList << "-nointro";
        }
    }

    // Add alt input
    // Engines with the CAPTURE_CURSOR config key are told through it (the settings dialog
    // writes it); older ones only understand the command line switch
    if (KfxVersion::hasFunctionality("capture_cursor_config_option") == false) {
        if (Settings::getLauncherSetting("GAME_PARAM_ALT_INPUT").toBool() == true) {
            paramList << "-altinput";
        }
    }

    // Add video smoothing
    // Engines from 1.4.0.6151 on ignore -vidsmooth and log a warning for it; the setting is
    // kept, so an older engine still gets it
    if (KfxVersion::hasFunctionality("vidsmooth_ignored") == false) {
        if (Settings::getLauncherSetting("GAME_PARAM_VID_SMOOTH").toBool() == true) {
            paramList << "-vidsmooth";
        }
    }

    // Add FPS
    QString fps = Settings::getLauncherSetting("GAME_PARAM_FPS").toString();
    if (fps != Settings::defaultLauncherSettingsMap["GAME_PARAM_FPS"]) {
        paramList << "-fps" << fps;
    }

    // Add human player
    QString humanPlayer = Settings::getLauncherSetting("GAME_PARAM_HUMAN_PLAYER").toString();
    if (humanPlayer != Settings::defaultLauncherSettingsMap["GAME_PARAM_HUMAN_PLAYER"]) {
        paramList << "-human" << humanPlayer;
    }

    // Add packetsave
    if (Settings::getLauncherSetting("GAME_PARAM_PACKET_SAVE_ENABLED") == true) {
        QString packetSaveFileName = Settings::getLauncherSetting("GAME_PARAM_PACKET_SAVE_FILE_NAME").toString();
        if (packetSaveFileName.isEmpty() == false) {
            paramList << "-packetsave" << packetSaveFileName;
        }
    }

    // Add custom launch options
    QString extraGameLaunchOptions = Settings::getLauncherSetting("EXTRA_GAME_LAUNCH_OPTIONS").toString();
    if(extraGameLaunchOptions.isEmpty() == false){
        for(const QString &part : extraGameLaunchOptions.split(" ")){
            if(part.isEmpty() == false){
                paramList << part;
            }
        }
    }

    return paramList;
}

bool Settings::autoSetGameLanguageToLocaleLanguage()
{
    // Get system locale language as string
    QString localeLanguage = QLocale::system().bcp47Name();

    // Check if we have this language in our map
    if (localeToGameLanguageMap[localeLanguage].isEmpty()) {
        return false;
    }

    // Update game language
    Settings::setKfxSetting("LANGUAGE", localeToGameLanguageMap[localeLanguage]);

    return true;
}

bool Settings::autoSetMaxFpsToScreenRefreshRate(QWidget *widget)
{
    // Make sure the current game version supports it
    if (KfxVersion::hasFunctionality("max_frames_per_second") == false) {
        return false;
    }

    QScreen *screen = nullptr;

    // Try to get screen from optionally passed widget
    if (widget && widget->windowHandle()){
        screen = widget->windowHandle()->screen();
    }

    // Otherwise try to get primary screen
    if(!screen){
        screen = QGuiApplication::primaryScreen();
    }

    // No screen found
    if(!screen){
        qWarning() << "Failed to find screen when trying to find refresh rate for automatically setting max fps";
        return false;
    }

    // Try to get refresh rate of screen
    int refreshRate = qRound(screen->refreshRate());
    if(refreshRate == 0){
        return false;
    }

    // Make sure we at least have the FPS of the default game speed
    if (refreshRate < 20) {
        refreshRate = 20;
    }

    // Let's also limit it to something reasonable: the fastest monitors sold run at 500 Hz.
    // (This is only the fallback the engine uses when it cannot read the rate itself;
    // it used to stop at 200, which would cap a 240 or 360 Hz monitor.)
    if(refreshRate > 500) {
        refreshRate = 500;
    }

    // Add automatic monitor refresh rate determinitation built into KeeperFX
    if (KfxVersion::hasFunctionality("auto_determine_monitor_refresh_rate") == true) {
        Settings::setKfxSetting("FRAMES_PER_SECOND", QString("AUTO ") + QString::number(refreshRate));
        return true;
    }

    Settings::setKfxSetting("FRAMES_PER_SECOND", refreshRate);
    return true;
}

// The engine's default renderer became OpenGL (it falls back to the software renderer on
// its own where OpenGL cannot start). A keeperfx.cfg written before then says
// RENDERER=SOFTWARE because that was the shipped default, and copying missing keys never
// touches a key that is there, so nothing would ever move it. Move it once, the first time
// this launcher sees an engine with the new default; whatever the player picks from then
// on is kept.
bool Settings::applyOpenGlDefaultOnce()
{
    if (KfxVersion::hasFunctionality("opengl_default") == false) {
        return false;
    }
    const QString doneKey("RENDERER_OPENGL_DEFAULT_APPLIED");
    if (launcherSettings->value(doneKey).toBool() == true) {
        return false;
    }
    launcherSettings->setValue(doneKey, true);
    if (getKfxSetting("RENDERER").toString().compare("SOFTWARE", Qt::CaseInsensitive) != 0) {
        return false;
    }
    setKfxSetting("RENDERER", QString("OPENGL"));
    qInfo() << "Renderer set to OPENGL once: the engine's new default (RENDERER=SOFTWARE was the old one)";
    return true;
}

void Settings::resetKfxSettings()
{
    if (!Settings::kfxSettings) {
        return;
    }

    // This edition: the settings go back to the defaults, which with configs in the game's
    // folder are the release's own copy, '_keeperfx.cfg'. Without one there is nothing to go
    // back to and the settings stay: the file keeps every line a setting is not cleared from,
    // and a keeperfx.cfg with no settings in it would leave the game without INSTALL_PATH until
    // the launcher's next start.
    if (KfxVersion::hasFunctionality("use_appdata_configs") == false
        && QFile::exists(QCoreApplication::applicationDirPath() + "/_keeperfx.cfg") == false) {
        qInfo() << "No defaults to reset keeperfx.cfg to, keeping its settings";
        return;
    }

    Settings::kfxSettings->clear();
    Settings::copyMissingDefaultSettings();
    Settings::copyMissingAlphaSettings();
}

void Settings::resetLauncherSettings()
{
    if (!Settings::launcherSettings) {
        return;
    }

    // Back to the defaults: every setting that has one, and the release channel, which
    // copyMissingLauncherSettings works out again. The records without a default stay, such as
    // RENDERER_OPENGL_DEFAULT_APPLIED (without it the next start would move a RENDERER=SOFTWARE
    // the player chose back to OPENGL) and MAP_EDITOR_VERSION. They also stayed while the file
    // writer kept every line it was not given a value for.
    for (auto it = defaultLauncherSettingsMap.begin(); it != defaultLauncherSettingsMap.end(); ++it) {
        Settings::launcherSettings->remove(it.key());
    }
    Settings::launcherSettings->remove("CHECK_FOR_UPDATES_RELEASE");
    Settings::copyMissingLauncherSettings();
}
