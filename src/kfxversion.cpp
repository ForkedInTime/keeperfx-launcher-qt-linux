#include "kfxversion.h"
#include "apiclient.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QJsonObject>

#include <LIEF/PE.hpp>

#define MIN_VERSION_NEW_CONFIG

const QMap<QString, QString> KfxVersion::versionFunctionaltyMap = {

    // In KFX already
    {"direct_enet_connect", "1.0.0"}, // '-connect' parameter
    {"splash_screen_ordering", "1.2.0.4427"},
    {"ukrainian_game_language", "1.2.0.4471"},
    {"portuguese_game_language", "1.2.0.4625"},
    {"player_colors_purple_orange_black", "1.0.0.3729"},
    {"startup_config_option", "1.2.0.4427"},
    {"mod_support", "1.2.0.4658"},
    {"tag_mode", "1.2.0.4714"},
    {"exit_on_lua_error", "1.2.0.4479"},
    {"flee_imprison_defaults", "1.2.0.4681"},
    {"max_frames_per_second", "1.2.0.4653"},
    {"start_without_mods_param", "1.2.0.4753"},
    {"gui_and_neutral_blink_speed", "1.2.0.4529"},
    {"auto_determine_monitor_refresh_rate", "1.3.0.4793"},
    {"enet_ipv6_support", "1.3.1.4877"},
    {"save_file_struct_lua", "1.2.0.4479"},
    {"save_file_struct_30_char_name", "1.3.1.4881"},
    {"mouse_sensitivity_no_multiplier", "1.3.2.5120"},
    {"zoom_towards_mouse", "1.4.0.4323"},
    {"rotate_around_mouse", "1.4.0.4323"},
    {"vsync", "1.4.0.5295"},
    {"relative_mouse_mode_toggle", "1.4.0.5300"},
    {"capture_cursor_config_option", "1.4.0.5332"},
    // The six below are gated on FORK build numbers (git rev-list --count of the
    // alpha merge that brought the engine key in), not upstream's counts.
    // Stable hotfixes count up from their own tag (5652, 5653, 5656, ...), so a
    // gate set too low opens a control on a stable engine that lacks the key.
    {"opengl_renderer", "1.4.0.5694"},         // RENDERER, 2026-09-16 sync
    {"map_fade_animation", "1.4.0.5728"},      // PARCHMENT_MAP_FADE, 2026-09-21 sync
    {"viewport_mode", "1.4.0.5694"},           // VIEWPORT_MODE, 2026-09-16 sync
    {"max_zoom_distance", "1.4.0.4410"},       // MAX_ZOOM_DISTANCE predates this fork (upstream, March 2025)
    {"packetsave_max_filesize", "1.4.0.5728"}, // PACKETSAVE_MAX_SIZE, 2026-09-21 sync; renamed a week later:
    {"replay_autosave", "1.4.0.5748"},         // REPLAY_MAX_SIZE + MAX_REPLAYS, 2026-09-28 sync
    {"replays", "1.4.0.5854"},                 // replays saved as replays/<folder>/*.fxpkt: merge 6d2be1a0c, 2026-10-10 sync (first release 6010)
    // RENDERER defaults to OPENGL from this build on (the engine falls back to
    // SOFTWARE on its own where OpenGL cannot start).
    {"opengl_default", "1.4.0.6075"},
    // VARIABLE_REFRESH (AUTO/ON/OFF): the alpha merge that brings the engine key in (6086).
    {"variable_refresh", "1.4.0.6086"},
    // -vidsmooth does nothing from the 2026-11-05 upstream sync on (6151): the engine only
    // logs that the parameter no longer works, so "Smoothen edges" is hidden there.
    {"vidsmooth_ignored", "1.4.0.6151"},
    {"new_display_mode", "1.4.0.6360"},        // DISPLAY_MODE + RESOLUTION, 2026-12-28 sync
    {"matchmaking_server", "1.4.0.5339"},
    {"multiplayer_port", "1.4.0.5350"},

    // Absolute Config path is temporary disabled because we still want support for multiple KFX installations
    {"absolute_config_path", "999.999.999"}, // '-config' absolute path was added in 1.2.0.4408

    // Not yet supported
    {"start_campaign_directly", "999.999.999"},     // https://github.com/dkfans/keeperfx/issues/3924
    {"load_save_directly", "999.999.999"},          // TODO: https://github.com/dkfans/keeperfx/issues/3481
    {"packetsave_while_packetload", "999.999.999"}, // TODO

    // Use configuration files in the user appdata
    // Temporary disabled until KeeperFX can also handle this
    {"use_appdata_configs", "999.999.999"}, // TODO
};

KfxVersion::VersionInfo KfxVersion::currentVersion;

QString KfxVersion::getVersionString(const QFile& binary){

    // Make sure this binary file exists
    if(binary.exists() == false){
        return QString();
    }

    // Get filepath
    QString filePath = binary.fileName();
    qDebug() << "Checking app version for file:" << filePath;

    // Parse the PE file using LIEF
    // We use a library here instead of Windows calls to be consistent accross platforms
    // TODO: When we release a unix version of KeeperFX we should parse ELF data instead
    //       But for now we use the Windows binary with Wine so we should just read the PE data
    std::unique_ptr<LIEF::PE::Binary> peFile = LIEF::PE::Parser::parse(filePath.toStdString());

    // Check if PE file parser is made
    if (!peFile) {
        qDebug() << "Error: Unable to parse PE file:" << filePath;
        return QString();
    }

    // Check if the PE file has resources
    if (!peFile->has_resources()) {
        qDebug() << "Error: No resources found in the PE file.";
        return QString();
    }

    // Get the resource manager
    auto manager = peFile->resources_manager();
    if(!manager){
        qDebug() << "Error: Failed to get PE file resource manager.";
        return QString();
    }

    // Get the versions
    auto versions = manager->version();
    if (versions.empty()) {
        qDebug() << "Error: No version information found in resources.";
        return QString();
    }

    // Capture the first version entry (assuming there's at least one)
    std::ostringstream oss;
    oss << versions.front(); // Get the first ResourceVersion

    // Get as string
    QString resourcesInfo = QString::fromStdString(oss.str());

    // Make sure string is not empty
    if(resourcesInfo.isEmpty()){
        return QString();
    }

    // Define regex pattern to match 'ProductVersion'
    QRegularExpression regex (R"(ProductVersion:\s*(.+?)\s*?[\\\n])");
    QRegularExpressionMatch match = regex.match(resourcesInfo);

    // Get regex match
    if (match.hasMatch()) {
        qDebug() << "Grabbed ProductVersion" << match.captured(1) << "from" << filePath;
        return match.captured(1);
    } else {
        qWarning() << "Error: Version not found in PE file";
    }

    return QString();
}

QString KfxVersion::getVersionStringFromAppDir()
{
    const QString appDir = QCoreApplication::applicationDirPath();

    // Native Linux build (keeperfx-alpha): the real engine version is written to
    // version.txt next to the binary. Prefer it ALWAYS — a native ELF has no
    // Windows PE ProductVersion, and a "keeperfx.exe" here may just be a symlink to
    // the native binary (created so Unearth's "Save & Play" can find the game),
    // which LIEF cannot parse. Reading version.txt first avoids that trap.
    const QString v = getVersionStringFromVersionTxt();
    if (v.isEmpty() == false) {
        return v;
    }

    // Native binary present but no version.txt: assume the current alpha line.
    if (QFile::exists(appDir + "/keeperfx")) {
        return QStringLiteral("1.3.2.5180 alpha");
    }

    // Otherwise (real Windows build): read the PE ProductVersion from keeperfx.exe.
    return KfxVersion::getVersionString(QFile(appDir + "/keeperfx.exe"));
}

QString KfxVersion::getVersionStringFromVersionTxt()
{
    QFile verFile(QCoreApplication::applicationDirPath() + "/version.txt");
    if (verFile.exists() && verFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString::fromUtf8(verFile.readAll()).trimmed();
    }
    return QString();
}

KfxVersion::VersionInfo KfxVersion::getVersionFromString(QString versionString)
{
    VersionInfo versionInfo;
    versionInfo.fullString = versionString;

    // Use regex to get the version from the string
    // Catches 1.2.3 and 1.2.3.4
    QRegularExpression regex (R"([0-9]+\.[0-9]+\.[0-9]+(?:\.[0-9]+)?)");
    QRegularExpressionMatch match = regex.match(versionString);

    // Check if regex has a match
    if (match.hasMatch() == false) {
        return versionInfo;
    }

    // Get version
    versionInfo.version = match.captured(0);

    // Get the type of the release
    //
    // "Stable" means the string carries a version and nothing else. Release tags
    // arrive with a leading "v" (v1.4.0.5408) while version.txt has none, so that
    // is normalised away first -- compared raw, a tagged stable does not match and
    // falls through to UNKNOWN, which checkForKfxUpdate() skips entirely.
    QString normalizedVersionString = versionString.trimmed();
    if (normalizedVersionString.startsWith('v', Qt::CaseInsensitive)) {
        normalizedVersionString = normalizedVersionString.mid(1).trimmed();
    }
    if (versionInfo.version == normalizedVersionString) {
        versionInfo.type = KfxVersion::ReleaseType::STABLE;
        // Every part is kept, including the build number.
        //
        // Upstream can truncate to x.y.z because their stables really are semantic
        // releases (1.3.0, 1.4.0). This fork's builds are identified by the fourth
        // part, on a base upstream controls through version.mk, so discarding it
        // makes every stable on 1.4.0 look identical: the installed version would
        // always compare older than the release it already is, and the launcher
        // would offer an endless update to itself.
        versionInfo.fullString = versionInfo.version;
    } else if (versionString.toLower().contains("alpha")) {
        versionInfo.type = KfxVersion::ReleaseType::ALPHA;
    } else if (versionString.toLower().contains("prototype")) {
        versionInfo.type = KfxVersion::ReleaseType::PROTOTYPE;
    } else {
        versionInfo.type = KfxVersion::ReleaseType::UNKNOWN;
    }

    return versionInfo;
}

bool KfxVersion::loadCurrentVersion()
{
    // Get the version
    QString versionString = getVersionStringFromAppDir();
    VersionInfo version = getVersionFromString(versionString);

    // Check if version is valid
    if(version.type == ReleaseType::UNKNOWN){
        return false;
    }

    // Remember the current Kfx version
    currentVersion = version;

    return true;
}

bool KfxVersion::isVersionLowerOrEqual(const QString &version1, const QString &version2) {

    // Get version parts
    QStringList version1Parts = version1.split(".");
    QStringList version2Parts = version2.split(".");

    // Normalize version parts to equal sizes
    int maxLength = qMax(version1Parts.size(), version2Parts.size());
    while (version1Parts.size() < maxLength) version1Parts.append("0");
    while (version2Parts.size() < maxLength) version2Parts.append("0");

    // Loop trough the version parts
    for (int i = 0; i < maxLength; ++i) {

        // Check if version is newer or older
        if (version1Parts[i].toInt() < version2Parts[i].toInt()) {
            return true;
        } else if (version1Parts[i].toInt() > version2Parts[i].toInt()) {
            return false;
        }
    }

    // Versions are equal
    return true;
}

bool KfxVersion::isVersionHigherOrEqual(const QString &version1, const QString &version2)
{
    // Get version parts
    QStringList version1Parts = version1.split(".");
    QStringList version2Parts = version2.split(".");

    // Normalize version parts to equal sizes
    int maxLength = qMax(version1Parts.size(), version2Parts.size());
    while (version1Parts.size() < maxLength)
        version1Parts.append("0");
    while (version2Parts.size() < maxLength)
        version2Parts.append("0");

    // Loop trough the version parts
    for (int i = 0; i < maxLength; ++i) {
        // Check if version is newer or older
        if (version1Parts[i].toInt() > version2Parts[i].toInt()) {
            return true;
        } else if (version1Parts[i].toInt() < version2Parts[i].toInt()) {
            return false;
        }
    }

    // Versions are equal
    return true;
}

bool KfxVersion::isNewerVersion(const QString &version1, const QString &version2)
{
    // Get version parts
    QStringList version1Parts = version1.split(".");
    QStringList version2Parts = version2.split(".");

    // Normalize version parts to equal sizes
    int maxLength = qMax(version1Parts.size(), version2Parts.size());
    while (version1Parts.size() < maxLength) version1Parts.append("0");
    while (version2Parts.size() < maxLength) version2Parts.append("0");

    // Loop trough the version parts, most significant first
    for (int i = 0; i < maxLength; ++i) {

        const int part1 = version1Parts[i].toInt();
        const int part2 = version2Parts[i].toInt();

        // Check if version is newer
        if (part1 > part2) {
            return true;
        }

        // A lower part settles it -- everything after it is less significant.
        // Without this the loop carries on and a large build number rescues an
        // older base, so 1.3.0.9999 reports as newer than 1.4.0.0. A version.mk
        // bump by upstream could then offer users a downgrade.
        if (part1 < part2) {
            return false;
        }
    }

    return false;
}

bool KfxVersion::isUpdateOffered(ReleaseType channel, const VersionInfo &latest, const VersionInfo &installed)
{
    // A newer release on the chosen channel is always offered
    if (isNewerVersion(latest.version, installed.version)) {
        return true;
    }

    // Switching back to stable is an explicit choice, so the stable is offered even when the
    // installed alpha is newer. Switching to alpha is not: here every stable is promoted from the
    // alpha line, so an alpha no newer than the installed stable holds nothing it lacks, and right
    // after a promotion the latest alpha (6013) is older than the stable (6062). Offering it then
    // was a downgrade.
    return channel == ReleaseType::STABLE && installed.type != ReleaseType::STABLE;
}

bool KfxVersion::checkIfAlphaUpdateNeedsNewStable(const QString &version1, const QString &version2)
{
    // Split versions
    QStringList v1 = version1.split(".");
    QStringList v2 = version2.split(".");

    // Compare only first 3 version parts (major, minor, patch)
    for (int i = 0; i < 3; ++i)
    {
        // Check if they are different
        if (v1[i].toInt() != v2[i].toInt()) {
            return true;
        }
    }

    return false;
}

std::optional<KfxVersion::VersionInfo> KfxVersion::getLatestVersion(KfxVersion::ReleaseType type)
{
    // Only check version for stable and alpha
    if (type != KfxVersion::ReleaseType::STABLE && type != KfxVersion::ReleaseType::ALPHA) {
        return std::nullopt;
    }

    // Variables
    QString version;
    QString downloadUrl;
    QString patchUrl;
    QString fullVersionString;

    // Handle stable
    if (type == KfxVersion::ReleaseType::STABLE) {
        // Get release
        QJsonObject stableRelease = ApiClient::getLatestStable();
        if (stableRelease.isEmpty()) {
            return std::nullopt;
        }

        // Set vars
        version = stableRelease["version"].toString();
        downloadUrl = stableRelease["download_url"].toString();
        patchUrl = stableRelease["patch_url"].toString();
        fullVersionString = version;
    }

    // Handle alpha
    if (type == KfxVersion::ReleaseType::ALPHA) {
        // Get release
        QJsonObject alphaRelease = ApiClient::getLatestAlpha();
        if (alphaRelease.isEmpty()) {
            return std::nullopt;
        }

        // Set vars
        version = alphaRelease["version"].toString();
        downloadUrl = alphaRelease["download_url"].toString();
        patchUrl = alphaRelease["patch_url"].toString();
        fullVersionString = version + " Alpha";
    }

    // Return latest version information
    return VersionInfo{
        .type = type,
        .version = version,
        .fullString = fullVersionString,
        .downloadUrl = downloadUrl,
        .patchUrl = patchUrl
    };
}

std::optional<QMap<QString, QString>> KfxVersion::getGameFileMap(KfxVersion::ReleaseType type, QString version)
{
    // Only check version for stable and alpha
    if (type != KfxVersion::ReleaseType::STABLE && type != KfxVersion::ReleaseType::ALPHA) {
        return std::nullopt;
    }

    // Get release file map
    auto fileMap = ApiClient::getGameFileList(type, version);
    if (!fileMap) {
        return std::nullopt;
    }

    return fileMap;
}

bool KfxVersion::hasFunctionality(QString functionalityString)
{
    return hasFunctionality(functionalityString, currentVersion.version);
}

bool KfxVersion::hasFunctionality(QString functionalityString, const QString &version)
{
    // Get version parts
    QStringList version1Parts = version.split(".");
    QStringList version2Parts = versionFunctionaltyMap.value(functionalityString).split(".");

    // Normalize version parts to equal sizes
    int maxLength = qMax(version1Parts.size(), version2Parts.size());
    while (version1Parts.size() < maxLength)
        version1Parts.append("0");
    while (version2Parts.size() < maxLength)
        version2Parts.append("0");

    // Loop trough the version parts
    for (int i = 0; i < maxLength; ++i) {

        // Skip patch version (<major>.<minor>.<PATCH>.<build>)
        // We do this so the launcher does not think a patch has any
        // new functionality that was introduced after the latest minor version.
        // For example:
        // - 1.3.0
        // - 1.3.0.1 -> bugfix
        // - 1.3.0.2 -> new functionality
        // - 1.3.1 -> only contains the bugfix from 1.3.0.1
        if(maxLength >= 2 && i == 2){
            continue;
        }

        // Check if version is newer or older
        if (version1Parts[i].toInt() > version2Parts[i].toInt()) {
            return true;
        } else if (version1Parts[i].toInt() < version2Parts[i].toInt()) {
            return false;
        }
    }

    // Versions are equal
    return true;
}
