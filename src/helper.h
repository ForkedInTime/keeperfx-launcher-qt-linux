#pragma once

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QDirIterator>
#include <QUuid>
#include <QClipboard>
#include <QGuiApplication>

#include "clipboardfile.h"

#ifdef Q_OS_WINDOWS
    #include <windows.h>
#endif

#include <LIEF/PE.hpp>
#include <LIEF/logging.hpp>

class Helper
{
public:

    static bool isKeeperFxInstalled()
    {
        // Check for 'keeperfx.exe' file in app directory
        QFile keeperFxBin (QCoreApplication::applicationDirPath() + "/keeperfx.exe");
        if (keeperFxBin.exists()) {
            return true;
        }
        // Native Linux build: the engine is a native ELF named 'keeperfx' (no .exe).
        QFile keeperFxNative (QCoreApplication::applicationDirPath() + "/keeperfx");
        return (keeperFxNative.exists());
    }

    // True when the game directory is assembled by a system package manager
    // rather than owned by the launcher.
    //
    // The AUR package installs the engine to /usr/lib and the data trees to
    // /usr/share, then symlinks them into the game directory, so those files
    // are root-owned and read-only. The launcher's own updater extracts a
    // downloaded payload over that directory: it follows the symlinks, tries to
    // replace a root-owned file, and dies with "Cannot delete output file:
    // Permission denied" -- after a ~400 MB download that was never going to be
    // usable. Detecting the layout lets the caller say so instead.
    //
    // A symlink pointing back inside the game directory is the launcher's own
    // doing and does not count; only one escaping the directory means somebody
    // else owns the file.
    static bool isPackageManagedInstall()
    {
        const QString gameDir = QDir(QCoreApplication::applicationDirPath()).absolutePath();
        const QStringList probes = {"keeperfx", "fxdata", "campgns", "levels", "creatrs"};
        for (const QString &name : probes) {
            const QFileInfo info(gameDir + "/" + name);
            if (info.isSymLink() == false) {
                continue;
            }
            const QString target = QFileInfo(info.symLinkTarget()).absoluteFilePath();
            if (target.isEmpty() || target == gameDir || target.startsWith(gameDir + "/")) {
                continue;
            }
            return true;
        }
        return false;
    }

    static void removeLeftoverNewLauncher()
    {
#ifdef Q_OS_WINDOWS
        QString newLauncherPathString(QCoreApplication::applicationDirPath()
                                    + "/keeperfx-launcher-qt.exe");
#else
        QString newLauncherPathString(QCoreApplication::applicationDirPath()
                                    + "/keeperfx-launcher-qt");
#endif

        QFile newLauncherFile(newLauncherPathString);
        if (newLauncherFile.exists()) {
            newLauncherFile.remove();
        }
    }

    static int countFilesRecursive(const QDir &dir) {

        int count = 0;

        // Loop trough all files
        QDirIterator it(dir.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            ++count;
        }

        return count;
    }

    static bool isBinaryFile(const QString &filePath)
    {
        // Make sure file exists before continueing
        QFile file(filePath);
        if(file.exists() == false){
            return false;
        }

        // Save current logging state
        const auto previousLevel = LIEF::logging::get_level();

        // Disable logging temporarily (only if not already disabled)
        const bool wasEnabled = (previousLevel != LIEF::logging::LEVEL::OFF);
        if (wasEnabled) {
            LIEF::logging::disable();
        }

        try {
            std::unique_ptr<LIEF::Binary> bin{
                LIEF::Parser::parse(filePath.toStdString())
            };

            // Restore logging
            if (wasEnabled) {
                LIEF::logging::set_level(previousLevel);
            }

            return bin != nullptr;
        } catch (...) {

            // Restore logging
            if (wasEnabled) {
                LIEF::logging::set_level(previousLevel);
            }

            return false;
        }
    }

    static bool is64BitDLL(const std::string &dllPath)
    {
        try {
            auto pe = LIEF::PE::Parser::parse(dllPath);
            return LIEF::PE::Header::x86_64(pe->header().machine());
        } catch (const std::exception &e) {
            qWarning() << "LIEF error: " << e.what();
            return false; // Assume 32-bit or invalid file if parsing fails
        }
    }

    static bool is64BitDll(QString dllPath) {
        return Helper::is64BitDLL(dllPath.toStdString());
    }

    static bool checkForWritePermissionInDir(const QDir dir) {

        // Generate a random filename to test write permissions
        // Ex: ".write-permission-testfile-a90g7f2i.tmp"
        // The dot at the start means a hidden file on linux
        const QString fileName =
            ".write-permission-testfile-" +
            QUuid::createUuid().toString().remove('{').remove('}').remove('-').left(8) +
            ".tmp";

        QString filePath = dir.absoluteFilePath(fileName);
        qDebug() << "Testing file write permission:" << filePath;

        QFile file(filePath);

        // If for some magic reason this file already exists
        if(file.exists()){
            qWarning() << "Write permission file already exists:" << filePath;
            if(file.remove() == false){
                qWarning() << "Failed to remove existing write permission file:" << filePath;
                return false;
            }
        }

        // Check if we can write this file
        // This should also create the file
        if (file.open(QIODevice::WriteOnly)) {
            if(file.remove() == false) {
                qWarning() << "Failed to remove write permission test file:" << filePath;
            }
            return true;
        }

        qDebug() << "Directory not writable:" << filePath;
        return false;
    }

    static QFile getUnearthBinary()
    {
        const QString rootDir = QCoreApplication::applicationDirPath();
        const QStringList subdirs = {"unearth", "Unearth"};

#ifdef Q_OS_WINDOWS
        const QStringList filenames = {"unearth.exe"};
#else
        const QStringList filenames = {"unearth", "unearth.x86_64"};
#endif

        for (const QString &subdir : subdirs) {
            QDir dir(rootDir + QDir::separator() + subdir);
            if (!dir.exists())
                continue;

            const QStringList entries = dir.entryList(QDir::Files | QDir::NoSymLinks);
            for (const QString &entry : entries) {
                for (const QString &expected : filenames) {
                    if (entry.compare(expected, Qt::CaseInsensitive) == 0) {
                        return QFile(dir.absoluteFilePath(entry));
                    }
                }
            }
        }

        // Not found
        return QFile();
    }

    // Function to check if we are running under Wine
    static bool isRunningUnderWine()
    {
#ifdef Q_OS_WINDOWS
        HMODULE hModule = GetModuleHandleA("ntdll.dll");
        if (hModule) {
            // Check for Wine-specific function
            if (GetProcAddress(hModule, "wine_get_version")) {
                return true;
            }
        }
#endif
        return false;
    }

    // Function to get the Wine version as a QString
    static QString getWineVersion()
    {
#ifdef Q_OS_WINDOWS
        typedef const char *(__cdecl * wine_get_version_func)();
        HMODULE hModule = GetModuleHandleA("ntdll.dll");
        if (hModule) {
            wine_get_version_func wine_get_version = (wine_get_version_func) GetProcAddress(hModule, "wine_get_version");
            if (wine_get_version) {
                return QString::fromUtf8(wine_get_version());
            }
        }
#endif
        return QString();
    }

    // Function to get the Wine host machine name as a QString
    static QString getWineHostMachineName()
    {
#ifdef Q_OS_WINDOWS
        typedef const char *(__cdecl * wine_get_host_machine_name_func)();
        HMODULE hModule = GetModuleHandleA("ntdll.dll");
        if (hModule) {
            wine_get_host_machine_name_func wine_get_host_machine_name = (wine_get_host_machine_name_func) GetProcAddress(hModule, "wine_get_host_machine_name");
            if (wine_get_host_machine_name) {
                return QString::fromUtf8(wine_get_host_machine_name());
            }
        }
#endif
        return QString();
    }

    static bool makeBinaryExecutable(const QString &path)
    {
#ifdef Q_OS_UNIX

        QFile file(path);
        if (!file.exists()){
            return false;
        }

        // Get file permissions object
        QFile::Permissions perms = file.permissions();

        // Add execute bits for owner, group, and others
        perms |= QFileDevice::ExeOwner;
        perms |= QFileDevice::ExeGroup;
        perms |= QFileDevice::ExeOther;

        // Set file permissions
        return file.setPermissions(perms);

#else
        // On Windows executability is not a permission flag
        Q_UNUSED(path);
        return true;
#endif
    }

    // A process environment with our bundled-AppImage vars stripped. Under the AppImage we
    // run with LD_LIBRARY_PATH / QT_* / GIO_* pointing at our bundled libraries; if those
    // leak into a spawned SYSTEM tool (browser, file manager, the Unearth editor, ...) it
    // fails to start. Removing a var that isn't set is a no-op, so this is safe everywhere.
    static QProcessEnvironment cleanedEnvironment()
    {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        const QStringList bundledVars = {
            QStringLiteral("LD_LIBRARY_PATH"), QStringLiteral("LD_PRELOAD"),
            QStringLiteral("QT_PLUGIN_PATH"), QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH"),
            QStringLiteral("GIO_MODULE_DIR"), QStringLiteral("GTK_PATH"),
            QStringLiteral("GDK_PIXBUF_MODULE_FILE"), QStringLiteral("GSETTINGS_SCHEMA_DIR")
        };
        for (const QString &var : bundledVars) {
            env.remove(var);
        }
        // The launcher's own UI scale (main.cpp), not one the player set for it.
        if (env.contains(QStringLiteral("KFX_LAUNCHER_SET_QT_SCALE_FACTOR"))) {
            env.remove(QStringLiteral("QT_SCALE_FACTOR"));
            env.remove(QStringLiteral("KFX_LAUNCHER_SET_QT_SCALE_FACTOR"));
        }
        return env;
    }

    // startDetached() for launching an EXTERNAL/system binary with the cleaned environment.
    static bool startDetachedClean(const QString &program, const QStringList &args)
    {
        QProcess proc;
        proc.setProgram(program);
        proc.setArguments(args);
        proc.setProcessEnvironment(cleanedEnvironment());
        return proc.startDetached();
    }

    // Open a URL (or local file) in the user's default browser/app. On Linux we launch
    // xdg-open with the cleaned environment first (see cleanedEnvironment), falling back to
    // Qt's handler only if that can't start.
    static void openUrl(const QUrl &url)
    {
#ifdef Q_OS_UNIX
        if (startDetachedClean(QStringLiteral("xdg-open"),
                               {url.isLocalFile() ? url.toLocalFile() : url.toString()})) {
            return;
        }
        qWarning() << "Helper::openUrl: xdg-open failed; falling back to QDesktopServices";
#endif
        QDesktopServices::openUrl(url);
    }

    static bool isFileLocked(const QString &filePath) {

        // Make sure the file exists
        QFile file(filePath);
        if (!file.exists()) {
            return false;
        }

#ifdef Q_OS_WIN

        // Convert path to Windows native format and wide string
        std::wstring wPath = QDir::toNativeSeparators(filePath).toStdWString();

        // Try to open the file with write access
        HANDLE hFile = CreateFileW(
            wPath.c_str(),
            GENERIC_WRITE,
            0,                      // No sharing (requires exclusive write access)
            nullptr,
            OPEN_EXISTING,          // Do not create, only open existing
            FILE_ATTRIBUTE_NORMAL,
            nullptr
            );

        // Check if we failed to get a handle
        if (hFile == INVALID_HANDLE_VALUE) {

            DWORD errorCode = GetLastError();
            // 32: ERROR_SHARING_VIOLATION (file is open in another program)
            // 1224: ERROR_USER_MAPPED_FILE (executable is currently running)
            if (errorCode == ERROR_SHARING_VIOLATION || errorCode == ERROR_USER_MAPPED_FILE) {
                return true;
            }

            // Failed due to permissions and not a lock
            return false;
        }

        // File was succesfully opened for writing so let's close the handle again
        CloseHandle(hFile);
        return false;
#else
        // Fallback for non-Windows platforms using pure Qt
        // Append flag should guarantee the file won't be truncated
        return !file.open(QIODevice::Append);
#endif
    }

    // Puts a file (not its contents) on the clipboard, so it can be pasted into a file manager or a
    // chat window (from the team's launcher, ea5310e; the formats are ClipboardFile's).
    static bool copyFileToClipboard(const QString &filePath)
    {
        if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
            return false;
        }
        QClipboard *clipboard = QGuiApplication::clipboard();
        if (!clipboard) {
            return false;
        }
        clipboard->setMimeData(ClipboardFile::mimeData(QFileInfo(filePath).absoluteFilePath())); // the clipboard takes ownership
        return true;
    }
};
