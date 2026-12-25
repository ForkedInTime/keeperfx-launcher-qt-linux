#include <QApplication>
#include <QFileInfo>
#include <QIcon>
#include <QGuiApplication>
#include <QProcess>
#include <QSettings>
#include <QSslConfiguration>

#include <QPalette>
#include <QStyleFactory>
#include <QFontDatabase>
#include <QThread>
#include <QMessageBox>
#include <QLockFile>
#include <QDir>

using namespace Qt::StringLiterals;

#include "crashdialog.h"
#include "helper.h"
#include "launchermainwindow.h"
#include "launcheroptions.h"
#include "logger.h"
#include "settings.h"
#include "translator.h"
#include "version.h"

// Add launcher version in ELF section on UNIX
#ifdef Q_OS_UNIX
const char keeperfx_launcher_version_string[] __attribute__((used, retain, section(".keeperfx-launcher.version"))) = LAUNCHER_VERSION;
#endif

void setDarkTheme()
{
    // Set the app to the Fusion theme style
    qApp->setStyle(QStyleFactory::create("Fusion"));

    // Create a palette with our color scheme
    QPalette darkPalette;
    darkPalette.setColor(QPalette::Window, QColor(53, 53, 53));
    darkPalette.setColor(QPalette::WindowText, Qt::white);
    darkPalette.setColor(QPalette::Base, QColor(42, 42, 42));
    darkPalette.setColor(QPalette::AlternateBase, QColor(66, 66, 66));
    darkPalette.setColor(QPalette::ToolTipBase, Qt::white);
    darkPalette.setColor(QPalette::ToolTipText, Qt::white);
    darkPalette.setColor(QPalette::Text, Qt::white);
    darkPalette.setColor(QPalette::Button, QColor(53, 53, 53));
    darkPalette.setColor(QPalette::ButtonText, Qt::white);
    darkPalette.setColor(QPalette::BrightText, Qt::red);
    darkPalette.setColor(QPalette::Link, QColor(255, 66, 23));
    darkPalette.setColor(QPalette::Highlight, QColor(42, 130, 218));
    darkPalette.setColor(QPalette::HighlightedText, Qt::black);
    darkPalette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(110, 110, 110));
    darkPalette.setColor(QPalette::Disabled, QPalette::Text, QColor(100, 100, 100));
    darkPalette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(100, 100, 100));

    // 3D bevel and line colors
    darkPalette.setColor(QPalette::Light, QColor(70, 70, 70));
    darkPalette.setColor(QPalette::Dark, QColor(35, 35, 35));
    darkPalette.setColor(QPalette::Shadow, QColor(20, 20, 20));

    // Set application to use the new pallete
    qApp->setPalette(darkPalette);

    qApp->setStyleSheet(R"(
        QToolTip {
            background-color: rgb(42, 42, 42);
            color: white;
            border: 1px solid rgb(80, 80, 80);
            padding: 6px;
            font-size: 11pt;
        }
        Line {
            border-bottom: 5px;
        }
    )");
}

#ifndef Q_OS_WINDOWS
#include <unistd.h> // readlink
// Apply the user's saved "Launcher size" BEFORE QApplication is constructed —
// Qt only reads QT_SCALE_FACTOR during application init. This is what lets a
// player enlarge the whole launcher for readability (Settings > Launcher).
static void applySavedUiScale()
{
    // Respect an explicit environment override (e.g. power users / debugging)
    if (qEnvironmentVariableIsSet("QT_SCALE_FACTOR")) {
        return;
    }

    // QCoreApplication isn't up yet, so resolve our own binary's directory
    // directly to find the launcher config that sits next to it.
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) {
        return;
    }
    const QString cfgPath =
        QFileInfo(QString::fromLocal8Bit(buf, static_cast<int>(n))).absolutePath()
        + "/keeperfx-launcher-qt.cfg";

    QFile cfgFile(cfgPath);
    if (!cfgFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    const QByteArray needle = "LAUNCHER_UI_SCALE=";
    while (!cfgFile.atEnd()) {
        const QByteArray line = cfgFile.readLine().trimmed();
        if (!line.startsWith(needle)) {
            continue;
        }
        const QString value = QString::fromLatin1(line.mid(needle.size())).trimmed();
        bool ok = false;
        const double scale = value.toDouble(&ok);
        if (ok && scale > 1.0 && scale <= 3.0) {
            qputenv("QT_SCALE_FACTOR", value.toLatin1());
            // Marks the variable as the launcher's own, so the programs it starts do
            // not inherit it (Helper::cleanedEnvironment): a terminal would be scaled
            // with it, and a restarted launcher would take it for an explicit override
            // and stop reading its own setting.
            qputenv("KFX_LAUNCHER_SET_QT_SCALE_FACTOR", "1");
        }
        break;
    }
}
#endif

int main(int argc, char *argv[])
{
#ifndef Q_OS_WINDOWS
    // Must run before QApplication is created.
    applySavedUiScale();
#endif

    // Create the App
    QApplication app(argc, argv);
    QApplication::setApplicationName("KeeperFX Launcher");
    QApplication::setApplicationVersion(LAUNCHER_VERSION);

    // Give the window an identity, so taskbars and docks show KeeperFX instead of
    // a generic placeholder. Two mechanisms are needed and neither substitutes
    // for the other:
    //
    //  * setWindowIcon attaches the icon to the window. X11 taskbars read this,
    //    and it works however the launcher was started.
    //  * setDesktopFileName sets the Wayland app_id. Wayland compositors ignore
    //    window-supplied icons entirely and instead look up the .desktop entry
    //    whose basename matches the app_id -- so without this a Wayland dock
    //    shows a placeholder no matter how good the icon is. The name must match
    //    the entry the AppImage installs (keeperfx-linux-alpha.desktop); it is
    //    not the application name, and carries no .desktop suffix.
    QApplication::setWindowIcon(QIcon(":/res/icons/icon_128x128.png"));
    QGuiApplication::setDesktopFileName(u"keeperfx-linux-alpha"_s);

    // Parse launcher options
    LauncherOptions::processApp(app);

    // Check if we need to write debug logs to a logfile
    Logger::setupHandler();

    // Start the log
    qInfo().noquote() << "KeeperFX Launcher " << LAUNCHER_VERSION;

    // Create Qt objects for this application binary
    QFile appFile(QCoreApplication::applicationFilePath());
    QFileInfo appFileInfo(QCoreApplication::applicationFilePath());

    // Check if this launcher instance is a new launcher binary
    // We do this because when the launcher gets updated it drops a binary with "-new" in its name
    // This way we can check if we are the new instance of the launcher and overwrite the old one
    if (appFileInfo.baseName() == "keeperfx-launcher-qt-new") {
        qDebug() << "We are the \"-new\" launcher and should copy ourselves";

        // Get original binary path
#ifdef Q_OS_WINDOWS
        QString defaultAppBinString(QCoreApplication::applicationDirPath()
                                    + "/keeperfx-launcher-qt.exe");
#else
        QString defaultAppBinString(QCoreApplication::applicationDirPath()
                                    + "/keeperfx-launcher-qt");
#endif

        // Make sure original launcher is removed
        QFile defaultAppBinFile(defaultAppBinString);
        if (defaultAppBinFile.exists()) {

            // Try a few times to delete it
            int removalTries = 0;
            do {
                if(defaultAppBinFile.remove() == true){
                    qDebug() << "Old launcher removed";
                    break;
                }
                removalTries++;
                QThread::msleep(200);
            }
            while(removalTries < 15);

            // Check if "-new" launcher is removed
            if(defaultAppBinFile.exists()){
                qWarning() << "Failed to remove old launcher:" << defaultAppBinString;
            }
        }

        // Copy this updated launcher in place of the old one
        appFile.copy(defaultAppBinString);
        qDebug() << "Copied \"-new\" launcher as default launcher";

        // Start the copied launcher
        // This one needs to be detached because we're removing the "-new" binary
        QProcess::startDetached(defaultAppBinString, LauncherOptions::getArguments());
        return 0;

    } else if (appFileInfo.baseName() == "keeperfx-launcher-qt") {
        // We are the default launcher binary
        // So we can remove the "-new" one if it exists

        // Get -new binary path
#ifdef Q_OS_WINDOWS
        QString newAppBinString(QCoreApplication::applicationDirPath()
                                + "/keeperfx-launcher-qt-new.exe");
#else
        QString newAppBinString(QCoreApplication::applicationDirPath()
                                + "/keeperfx-launcher-qt-new");
#endif

        // Check if "-new" launcher exists and remove it
        QFile newAppBin(newAppBinString);
        if (newAppBin.exists()) {

            // Try a few times to delete it
            int removalTries = 0;
            do {
                if(newAppBin.remove() == true){
                    qDebug() << "Launcher \"-new\" removed";
                    break;
                }
                removalTries++;
                QThread::msleep(200);
            }
            while(removalTries < 15);

            // Check if "-new" launcher is removed
            if(newAppBin.exists()){
                qWarning() << "Failed to remove '-new' launcher:" << newAppBinString;
            }
        }
    }

    // Detect if we need to switch from wayland to xcb (on UNIX)
    // We prefer xcb because wayland is missing a few features we'd like:
    // - position our window in the middle of the screen
    // - show the monitor number on the screen when selecting what monitor to play the game on
#ifdef Q_OS_UNIX
    /*if (qgetenv("QT_QPA_PLATFORM") != "xcb" && QGuiApplication::platformName() == "wayland") {
        qDebug() << "Switching from 'wayland' to 'xcb' by spawning child process";
        // Prevent child Qt application from reusing the session manager
        qunsetenv("SESSION_MANAGER");
        // Set platform to xcb
        qputenv("QT_QPA_PLATFORM", "xcb");
        // Run new process and pipe return value
        return QProcess::execute(QCoreApplication::applicationFilePath(), LauncherOptions::getArguments());
    }*/
#endif


    // Info: Active command line options
    if (LauncherOptions::activeOptions.empty() == false) {
        qInfo().noquote() << "Active command line option(s):" << LauncherOptions::activeOptions.join(" ");
    }

    // Info: Log some stuff
    qInfo() << "Launcher Binary:" << QCoreApplication::applicationFilePath();
    qInfo() << "Launcher Directory:" << QCoreApplication::applicationDirPath();
    qInfo() << "Launcher Version:" << LAUNCHER_VERSION;

    // Info: OS
#ifdef Q_OS_WINDOWS
    qInfo() << "Launcher Build: Windows";
#else
    qInfo() << "Launcher Build: UNIX";
#endif

    // Info: Log Qt stuff
    qInfo() << "Compiled with Qt version:" << QT_VERSION_STR;
    qInfo() << "Running with Qt version:" << qVersion();

    // Info: Platform
    qInfo() << "Platform:" << QGuiApplication::platformName();

    // Info: Root on linux
#ifdef Q_OS_LINUX
    if (QString("root") == QString(qgetenv("USER").toLower())) {
        qInfo() << "Running as root";
    }
#endif

    // Info: Running as flatpak
    // This can be the case if you are developing in a QtCreator flatpak
    // We need this info to start the game with a different command
    // The flatpak should be given the '--filesystem=host' permission
    if (qEnvironmentVariableIsSet("FLATPAK_ID")) {
        qInfo() << "Running inside Flatpak:" << qgetenv("FLATPAK_ID");
    }

// Info: Running under Wine
#ifdef Q_OS_WINDOWS
    if (Helper::isRunningUnderWine()) {
        qInfo() << "Running under Wine";
        qInfo() << "Wine version:" << Helper::getWineVersion();
        qInfo() << "Wine host:" << Helper::getWineHostMachineName();
    }
#endif

    // Info: The font used for the launcher UI
    qInfo() << "Using UI font:" << QString(qApp->font().family() + " (" + QString::number(qApp->font().pointSize()) + "pt)");

    // Setup SSL verification
    QSslConfiguration sslConfig = QSslConfiguration::defaultConfiguration();
    if (LauncherOptions::isSet("disable-tls-verification") == true) {
        // Disable certificate verification
        sslConfig.setPeerVerifyMode(QSslSocket::VerifyNone);
        sslConfig.setProtocol(QSsl::AnyProtocol);
        qInfo() << "TLS certificate verification disabled (--disable-tls-verification)";
    } else {
        // Use Mozilla's CA bundle
        sslConfig.setCaCertificates(QSslCertificate::fromPath(":/res/cert/cacert.pem"));
        qInfo() << "TLS certificate verification uses Mozilla's CA bundle";
    }
    QSslConfiguration::setDefaultConfiguration(sslConfig);

    // Info: The amount of loaded Certificate Authorities
    if (LauncherOptions::isSet("disable-tls-verification") == false) {
        qDebug() << "Loaded CAs:" << QSslConfiguration::defaultConfiguration().caCertificates().size();
    }

    // Load the launcher and kfx settings
    // Also try and copy over defaults
    Settings::load();

    // Check if we need to load a translation file
    if (LauncherOptions::isSet("translation-file") || LauncherOptions::isSet("language-file")) {
        // Get translation file path
        QString translationFilePath;
        if (LauncherOptions::isSet("translation-file")) {
            translationFilePath = LauncherOptions::getValue("translation-file");
        } else if (LauncherOptions::isSet("language-file")) {
            translationFilePath = LauncherOptions::getValue("language-file");
        }

        qInfo() << "Loading translation file directly:" << translationFilePath;

        // Create and install translator
        Translator *translator = new Translator;
        if (translator->loadPoFile(translationFilePath)) {
            app.installTranslator(translator);
        } else {
            translator->deleteLater();
        }

    } else {
        // Get wanted launcher language either from --language parameter or from the launcher configuration.
        // If the launcher configuration does not exist yet it will try and select the system language.
        QString launcherLanguage = LauncherOptions::isSet("language") ? LauncherOptions::getValue("language") : Settings::getLauncherSetting("LAUNCHER_LANGUAGE").toString();

        // Create and install translator if language is not English
        if (launcherLanguage != "en") {
            qInfo() << "Loading launcher translation:" << launcherLanguage;
            Translator *translator = new Translator;
            if (translator->loadLanguage(launcherLanguage)) {
                app.installTranslator(translator);
            } else {
                translator->deleteLater();
            }
        }
    }

    // Force dark theme
    setDarkTheme();

    // Check if we want to force a crash report dialog
    // This is useful for development
    if (LauncherOptions::isSet("crash-report") == true) {
        qDebug() << "Forcing a crash report dialog (crash-report)";
        // Load game version because we need it to submit crash reports
        if (KfxVersion::loadCurrentVersion() == true) {
            CrashDialog dialog;
            dialog.exec();
        } else {
            qWarning() << "Failed to determine KeeperFX version. This is required for crash reports";
            QMessageBox::warning(nullptr,
                // Use QCoreApplication::translate() here because we can't use tr() outside of a Qt object
                QCoreApplication::translate("main", "KeeperFX Error", "MessageBox Title"),
                QCoreApplication::translate("main", "Failed to determine the KeeperFX version. This is required to submit a crash report.", "MessageBox Text")
            );
        }
        return 0;
    }

    // Single-instance guard. Running two launchers lets a user start two copies of
    // the game — separate saves fighting over the same files. One at a time. The lock
    // reaches here only after the "-new"/default self-update reconciliation and the
    // crash-report path (both return earlier), so it never blocks an update handoff.
    // tryLock's timeout + QLockFile's PID-liveness staleness cover a crashed launcher
    // and the brief overlap while an updated instance takes over. --allow-multiple
    // overrides it for development/troubleshooting.
    QLockFile singleInstanceLock(QDir::tempPath() + "/keeperfx-launcher-qt.lock");
    singleInstanceLock.setStaleLockTime(0); // rely on PID liveness, not a fixed timeout
    if (!LauncherOptions::isSet("allow-multiple")) {
        if (!singleInstanceLock.tryLock(2000)) {
            qWarning() << "Another KeeperFX Launcher instance is already running";
            QMessageBox::information(
                nullptr,
                QCoreApplication::translate("main", "KeeperFX Launcher", "MessageBox Title"),
                QCoreApplication::translate("main",
                    "KeeperFX Launcher is already running.\n\n"
                    "Only one instance can run at a time.", "MessageBox Text"));
            return 0;
        }
    }

    // Create the main window and show it
    LauncherMainWindow mainWindow;
    mainWindow.show();
    // Nudge the window to the front on show. raise()/activateWindow() are honoured on
    // X11/Windows; on Wayland the compositor may ignore them (it logs "does not support
    // raise()") — harmless there, helpful everywhere else.
    mainWindow.raise();
    mainWindow.activateWindow();

    // Execute main event loop
    return app.exec();
}
