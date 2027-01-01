#include "launchermainwindow.h"
#include "./ui_launchermainwindow.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QFile>
#include <QJsonArray>
#include <QEvent>
#include <QGridLayout>
#include <QScrollArea>
#include <QMargins>
#include <QResizeEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMovie>
#include <QObject>
#include <QProcess>
#include <QPushButton>
#include <QShortcut>
#include <QTimer>
#include <QUrl>
#include <QWindow>
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>

#include "apiclient.h"
#include "packagedupdate.h"
#include "campaign.h"
#include "certificate.h"
#include "clickablelabel.h"
#include "copydkfilesdialog.h"
#include "directconnectdialog.h"
#include "dkfiles.h"
#include "downloadmapeditordialog.h"
#include "downloadmusicdialog.h"
#include "enetservertestdialog.h"
#include "fileremover.h"
#include "fileremoverdialog.h"
#include "game.h"
#include "crashcontext.h"
#include "helper.h"
#include "imagehelper.h"
#include "installkfxdialog.h"
#include "kfxversion.h"
#include "launcheroptions.h"
#include "logviewerdialog.h"
#include "modmanager.h"
#include "modmanagerdialog.h"
#include "workshopbrowserdialog.h"
#include "newsarticlewidget.h"
#include "replaydialog.h"
#include "savefile.h"
#include "scannetworkdialog.h"
#include "settings.h"
#include "settingsdialog.h"
#include "updatedialog.h"
#include "version.h"
#include "workshopitemwidget.h"

#define MAX_WORKSHOP_ITEMS_SHOWN 4
// Two of these are now our own releases, prepended to upstream's. At 3 the Tux
// Edition entries would leave room for a single keeperfx.net article, which is not
// a fair trade for news our players still want.
#define MAX_NEWS_ARTICLES_SHOWN 5

LauncherMainWindow::LauncherMainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::LauncherMainWindow)
    , game(new Game(parent))
{
    ui->setupUi(this);

    // Connect signals and slots
    connect(this, &LauncherMainWindow::kfxNetRetrieval, this, &LauncherMainWindow::onKfxNetRetrieval, Qt::QueuedConnection);
    connect(this, &LauncherMainWindow::kfxNetImagesLoaded, this, &LauncherMainWindow::onKfxNetImagesLoaded, Qt::QueuedConnection);
    connect(this, &LauncherMainWindow::updateFound, this, &LauncherMainWindow::onUpdateFound);
    connect(this, &LauncherMainWindow::packagedUpdateFound, this, &LauncherMainWindow::onPackagedUpdateFound);
    connect(this, &LauncherMainWindow::showUpdateIcon, this, &LauncherMainWindow::onShowUpdateIcon);
    connect(this, &LauncherMainWindow::filesToRemoveFound, this, &LauncherMainWindow::onFilesToRemoveFound);
    connect(game, &Game::gameEnded, this, &LauncherMainWindow::onGameEnded);

    // Clear placeholders
    ui->versionLabel->setText("");
    ui->spinnerLabel->setText("");
    clearLatestFromKfxNet();

    // Add enabled and disabled caret icon to "play extra" button
    // Note: The normal icon file is also set in the .ui file
    QIcon caretDownIcon;
    caretDownIcon.addFile("://res/img/caret-down.png", QSize(), QIcon::Normal);
    caretDownIcon.addFile("://res/img/caret-down-disabled.png", QSize(), QIcon::Disabled);
    ui->playExtraButton->setIcon(caretDownIcon);

    // The window is resizable, with the old fixed size as its minimum.
    //
    // It used to call setFixedSize(), but that is only honoured under X11 -- Wayland
    // compositors ignore it, so on a Wayland desktop the window was already draggable
    // and simply looked broken when enlarged, because the content did not follow. That
    // is the worst of both worlds: unsupported on one display server and unpolished on
    // the other. Growing is now deliberate and the panels expand with it.
    //
    // The minimum is the original design size, so the layout can never be dragged
    // smaller than it was built for.
    // The default (1100x700, set in the .ui) is the narrowest window that fits four
    // workshop cards in one row: each is 209 logical px wide by its own layout, so a
    // row of four needs an 870px panel beside the fixed 200px sidebar. Note these are
    // LOGICAL pixels -- at 125% desktop scaling the window is ~1375 physical.
    // The minimum stays lower so the window can still be squeezed onto a small screen;
    // reflowWorkshopGrid() drops to fewer columns rather than clipping.
    // setWindowFlag() re-creates the native window, which discards the size setupUi()
    // applied from the .ui -- so the window came up narrower than designed and the
    // grid had room for one column fewer than intended. Restore it afterwards.
    const QSize designSize = size();
    setMinimumSize(750, 500);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    resize(designSize);

    // See eventFilter(): the workshop grid must re-lay out when its panel changes
    // width, which happens after the window has already been resized.
    ui->KfxWorkshopItemList->installEventFilter(this);

    // Raise and activate window
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    raise();
    activateWindow();

    // Create clickable version label
    ClickableLabel *clickableVersionLabel = new ClickableLabel(this);
    clickableVersionLabel->setBaseColor(QColor(0x99, 0x99, 0x99));
    clickableVersionLabel->setFont(ui->versionLabel->font());
    clickableVersionLabel->setToolTip(tr("Click to check for updates", "Version label tooltip text"));
    connect(clickableVersionLabel, &ClickableLabel::clicked, this, &LauncherMainWindow::forceKfxUpdateCheck);

    // Replace version label with clickable one
    ui->versionLabel->parentWidget()->layout()->replaceWidget(ui->versionLabel, clickableVersionLabel);
    ui->versionLabel->deleteLater();
    ui->versionLabel = clickableVersionLabel;

    // Load animated loading spinner GIF
    QMovie* movie = new QMovie(":/res/img/spinner.gif");
    if (movie->isValid()) {
        // Load GIF into the placeholder label
        ui->spinnerLabel->setMovie(movie);
        movie->start();
    } else {
        // Fallback to text
        ui->spinnerLabel->setText(tr("Loading...", "Fallback text label"));
    }

    // Clear version update spinner label
    ui->versionUpdateSpinnerLabel->setText("");

    // Show the loading spinner during startup
    showLoadingSpinner();

    // Load the latest workshop items and news from the website
    // We do this a bit early for performance reasons which
    // also makes it so everything is already loaded if the user is installing
    loadLatestFromKfxNet();

    // Create a refresh shortcut (F5) for refreshing the main panel
    QShortcut *shortcut = new QShortcut(QKeySequence(Qt::Key_F5), this);
    shortcut->setAutoRepeat(false);
    connect(shortcut, &QShortcut::activated, this, &LauncherMainWindow::loadLatestFromKfxNet);

    // Move window to main screen
    QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.isEmpty() == false) {
        int screenIndex = 0;

        // Set launcher to same screen as game
        if (Settings::getLauncherSetting("OPEN_ON_GAME_SCREEN").toBool() == true) {
            screenIndex = Settings::getKfxSetting("DISPLAY_NUMBER").toInt() - 1;
            if (screenIndex >= screens.size()) {
                screenIndex = 0;
            }
        }

        this->setScreen(screens[screenIndex]);
    }

    // Set in middle of screen if not on Wayland
    if (QGuiApplication::platformName() != "wayland") {
        QRect geometry = this->screen()->geometry();
        this->move(
            // We use left() and top() here because the position is absolute and not relative to the screen
            geometry.left() + ((geometry.width() - this->width()) / 2),
            geometry.top() + ((geometry.height() - this->height()) / 2) - 50); // minus 50 to put it a bit higher
    }

    // Let user know if this launcher is a prototype
    if(LAUNCHER_IS_PROTOTYPE){
        QMessageBox::information(this,
            tr("KeeperFX Launcher", "MessageBox Title"),
            tr("This launcher version is a prototype and should only be used for testing.", "MessageBox Text"));
    }

    // Check if an original DK executable is found
    // This should not be the case and probably means the user installed KeeperFX into
    // the Dungeon Keeper directory which might cause problems.
    // It's also possible for the user to surpress the messagebox.
    if (DkFiles::isOriginalDkExecutableFound() && Settings::getLauncherSetting("SUPPRESS_ORIGINAL_DK_FOUND_MESSAGEBOX").toBool() == false) {
        qDebug() << "Original DK executable(s) found: Asking if user is wants to ignore or abort";

        // Create messagebox
        QMessageBox msgBox;
        msgBox.setWindowTitle(tr("KeeperFX Error", "MessageBox Title"));
        msgBox.setText(tr("The launcher has detected that it might have been installed in the original Dungeon Keeper directory. "
                          "There is a chance you will encounter issues and will be unable to play the game."
                          "\n\n"
                          "KeeperFX should be installed in its own directory as it is a standalone game.",
                          "MessageBox Text"));
        msgBox.setIcon(QMessageBox::Warning);
        msgBox.setStandardButtons(QMessageBox::Ignore | QMessageBox::Abort);
        msgBox.setDefaultButton(QMessageBox::Abort);

        // Add "Don't show this again" checkbox
        QCheckBox dontShowAgain(tr("Don't show this again", "Messagebox Checkbox label"));
        dontShowAgain.setStyleSheet("margin-top: 12px;");
        msgBox.setCheckBox(&dontShowAgain);

        // Show the dialog and get the result
        int result = msgBox.exec();

        // Handle the result
        if (result == QMessageBox::Abort) {
            qDebug() << "Original DK executable(s) found: User chose to abort";

            // Exit the application
            this->hide();
            QTimer::singleShot(0, []() { QCoreApplication::exit(1); });
            return;
        } else {
            qDebug() << "Original DK executable(s) found: User chose to ignore";

            // Check if user wants to not show the dialog again
            if (dontShowAgain.isChecked()) {
                Settings::setLauncherSetting("SUPPRESS_ORIGINAL_DK_FOUND_MESSAGEBOX", true);
            }
        }
    }

    // Autostart music download procedure when '--download-music' launcher option is set
    // We do this before the --install one because the installer might already move them over
    if (LauncherOptions::isSet("download-music")) {
        DownloadMusicDialog downloadMusicDialog(this);
        downloadMusicDialog.exec();

        // Remove --download-music from parameter list because the user might trigger a launcher restart after installation
        LauncherOptions::removeArgumentOption("download-music");
    }

    // Autostart install procedure when '--install' launcher option is set
    if(LauncherOptions::isSet("install")){
        InstallKfxDialog installKfxDialog(this);
        installKfxDialog.exec();

        // Remove --install from parameter list because the user might trigger a launcher restart after installation
        LauncherOptions::removeArgumentOption("install");

        // Check if a new launcher was downloaded
        // This will restart the launcher if needed
        checkForNewLauncher();
    } else {
        // If '--install' is not forced we check if we need to install
        if (Helper::isKeeperFxInstalled() == false) {
            qDebug() << "'keeperfx.exe' seems to be missing, asking if user wants a fresh install";
            if (askForKeeperFxInstall() == true) {
                qDebug() << "User wants fresh install, opening kfx install dialog";
                InstallKfxDialog installKfxDialog(this);
                installKfxDialog.exec();

                // Check if a new launcher was downloaded
                // This will restart the launcher if needed
                checkForNewLauncher();
            }
        }
    }

    // Check if we need to copy over DK files
    // Only do this if keeperfx is installed
    if (Helper::isKeeperFxInstalled() == true && DkFiles::isCurrentAppDirValidDkDir() == false) {
        qDebug() << "One or more original DK files not found, opening copy dialog";
        CopyDkFilesDialog copyDkFilesWindow(this);
        copyDkFilesWindow.exec();
    }

    // Check if the background music is present
    // The copy dialog above is the only other place that offers the music download, and
    // it only opens when the original DK files are missing. An installation that is
    // otherwise complete therefore never gets its music re-checked: reinstalling over an
    // existing directory, cancelling or failing the music download, or copying the DK
    // files over by hand all leave the game running without music and without a way to
    // fix it from the launcher. It's also possible for the user to suppress this.
    if (Helper::isKeeperFxInstalled() == true
        && DkFiles::isAnyMusicPresent() == false
        && Settings::getLauncherSetting("SUPPRESS_MISSING_MUSIC_MESSAGEBOX").toBool() == false) {
        qDebug() << "Music files not found: Asking if user wants to download them";

        // Create messagebox
        QMessageBox msgBox;
        msgBox.setWindowTitle(tr("KeeperFX", "MessageBox Title"));
        msgBox.setText(tr("The background music files are missing, so the game will play without music."
                          "\n\n"
                          "The music is not part of the KeeperFX download. It can be downloaded separately, "
                          "or copied from an original Dungeon Keeper installation."
                          "\n\n"
                          "Do you want to download the music now?",
                          "MessageBox Text"));
        msgBox.setIcon(QMessageBox::Question);
        msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
        msgBox.setDefaultButton(QMessageBox::Yes);

        // Add "Don't show this again" checkbox
        QCheckBox dontShowAgain(tr("Don't show this again", "Messagebox Checkbox label"));
        dontShowAgain.setStyleSheet("margin-top: 12px;");
        msgBox.setCheckBox(&dontShowAgain);

        // Show the dialog and get the result
        int result = msgBox.exec();

        // Store the preference before acting on the answer, so that a user who declines
        // and ticks the box is not asked again on the next start
        if (dontShowAgain.isChecked()) {
            Settings::setLauncherSetting("SUPPRESS_MISSING_MUSIC_MESSAGEBOX", true);
        }

        // Handle the result
        if (result == QMessageBox::Yes) {
            qDebug() << "Music files not found: User chose to download";
            DownloadMusicDialog downloadMusicDialog(this);
            downloadMusicDialog.exec();
        } else {
            qDebug() << "Music files not found: User chose to ignore";
        }
    }

    // Load keeperfx version if keeperfx is installed
    if (Helper::isKeeperFxInstalled()) {
        if (KfxVersion::loadCurrentVersion() == true) {
            // Refresh GUI
            refreshKfxVersionInGui();

            // An engine that defaults to OpenGL: move an old shipped SOFTWARE default once
            Settings::applyOpenGlDefaultOnce();

        } else {
            // Failed to get KeeperFX version
            // Asking the user if they want to reinstall
            qDebug() << "Failed to load KeeperFX version";
            int result = QMessageBox::question(this,
                                               tr("KeeperFX Error", "MessageBox Title"),
                                               tr("The launcher failed to determine the version of KeeperFX. "
                                                  "Your installation may be corrupted or outdated.\n\n"
                                                  "Would you like to reinstall KeeperFX?",
                                                  "MessageBox Text"));

            if (result == QMessageBox::Yes) {
                // Start Automatic KeeperFX (web) installation
                qDebug() << "User wants to reinstall KeeperFX";
                InstallKfxDialog installKfxDialog(this);
                installKfxDialog.exec();

                // Try and get the version again
                if (KfxVersion::loadCurrentVersion() == true) {
                    // Refresh GUI
                    refreshKfxVersionInGui();

                } else {
                    // Still an error even after reinstalling KeeperFX
                    // We can't fix this so we'll tell the user to report it
                    QMessageBox::warning(this,
                                         tr("KeeperFX Error", "MessageBox Title"),
                                         tr("The launcher failed to grab the version of KeeperFX. "
                                            "Please report this error to the KeeperFX team.",
                                            "MessageBox Text"));
                }
            }
        }
    }

    // Load the extra menu for the button next to the play button
    setupPlayExtraMenu();

    // Handle buttons that should be aware of the current installation
    // This will enable/disable specific buttons whether the logfile and the KFX binary exist
    refreshInstallationAwareButtons();
    refreshLogfileButton();

    // Start checking periodically if the logfile exists
    // This continious checking is not required but it's an interesting little gimmick
    QTimer *logfileButtonRefreshTimer = new QTimer();
    connect(logfileButtonRefreshTimer, &QTimer::timeout, this, &LauncherMainWindow::refreshLogfileButton);
    logfileButtonRefreshTimer->start(2500);

    // Verify the binaries against known certificates
    verifyBinaryCertificates();

    // Automatically check for updates if that's enabled
    if (Settings::getLauncherSetting("CHECK_FOR_UPDATES_ENABLED") == true) {
        checkForKfxUpdate();
    } else {
        // Check if there are any files that should be removed
        // We do this if we're not checking for updates because when checking for updates we do this as well
        checkForFileRemoval();
    }
}

LauncherMainWindow::~LauncherMainWindow()
{
    delete ui;
}

void LauncherMainWindow::showLoadingSpinner()
{
    // Hide the elements in the main panel view
    ui->KfxNewsList->hide();
    ui->KfxWorkshopItemList->hide();
    ui->latestWorkshopItemsLabel->hide();
    ui->latestNewsLabel->hide();
    ui->LogoWidget->hide();

    // Show the spinner
    // Because all the rest is hidden this will nicely show in the middle
    ui->spinnerLabel->show();
}

void LauncherMainWindow::hideLoadingSpinner(bool showOnlineContent)
{
    // Hide the spinner
    ui->spinnerLabel->hide();

    if(showOnlineContent){

        // Show workshop items if there are some
        if(ui->KfxWorkshopItemList->children().length() > 0){
            ui->latestWorkshopItemsLabel->show();
            ui->KfxWorkshopItemList->show();
        }

        // Show news articles if there are some
        if(ui->KfxNewsList->children().length() > 0){
            ui->latestNewsLabel->show();
            ui->KfxNewsList->show();
        }
    }
    else
    {
        ui->LogoWidget->show();
    }
}

void LauncherMainWindow::setupPlayExtraMenu()
{
    QMenu *menu = new QMenu(this);

    // Play map action
    // TODO: disabled until implemented
    /*menu->addAction(tr("Play map"),
                    [this]() {
                        // Handle play map logic here
                        qDebug() << "Play map selected!";
                    })
        ->setDisabled(true); // TODO: disabled until implemented*/

    // Play campaign action
    if (KfxVersion::hasFunctionality("start_campaign_directly") == true) {
        this->campaignMenu = menu->addMenu(tr("Play campaign", "Menu"));
        menu->addMenu(campaignMenu);
        refreshCampaignMenu();
    }

    // Add 'Load game'
    // We store this menu in the main window so we can reload the saves when the game ends
    if (KfxVersion::hasFunctionality("load_save_directly") == true) {
        this->saveFilesMenu = menu->addMenu(tr("Load save game", "Menu"));
        menu->addMenu(saveFilesMenu);
        refreshSaveFilesMenu();
    }

    // Direct connect (MP) action
    if (KfxVersion::hasFunctionality("direct_enet_connect") == true) {
        menu->addAction(tr("Direct connect (MP)", "Menu"), [this]() {
            qDebug() << "Direct connect (MP) selected!";
            // Open the dialog
            DirectConnectDialog dialog(this);
            if (dialog.exec() == QDialog::Accepted) {
                startGame(Game::StartType::DIRECT_CONNECT, dialog.getIp(), dialog.getPort());
            }
        });
    }

    // Scan local network (MP)
    /*menu->addAction(tr("Scan local network (MP)", "Menu"), [this]() {
        qDebug() << "Scan local network (MP) selected!";
        // Open the scan dialog
        ScanNetworkDialog dialog(this);
        if (dialog.exec() == QDialog::Accepted) {
            // Start the game
            startGame(Game::StartType::DIRECT_CONNECT, dialog.getIp(), dialog.getPort());
        }
    });*/

    // Test internet lobby (MP)
    /*menu->addAction(tr("Test internet lobby (MP)", "Menu"), [this]() {
        qDebug() << "Test internet lobby (MP) selected!";
        // Open the dialog
        EnetServerTestDialog dialog(this);
        dialog.exec();
    });*/

    // Replays: the engine saves them as replays/<folder>/*.fxpkt since fork build 5854; the old
    // "Run packetfile" looked for *.pck in the game folder and found none of them
    if (KfxVersion::hasFunctionality("replays") == true) {
        menu->addAction(tr("Replays…", "Menu"), [this]() {
            qDebug() << "Replays selected!";
            ReplayDialog dialog(this);
            if (dialog.exec() == QDialog::Accepted) {
                startGame(Game::StartType::LOAD_REPLAY, dialog.getReplayFileName());
            }
        });
    }

    // Start without mods action
    if (KfxVersion::hasFunctionality("start_without_mods_param") == true) {
        menu->addAction(tr("Start without mods", "Menu"), [this]() {
            qDebug() << "Start without mods selected!";
            // Start the game
            startGame(Game::StartType::START_WITHOUT_MODS);
        });
    }

    // Heavylog toggle
    QFile heavyLogBin(QCoreApplication::applicationDirPath() + "/keeperfx_hvlog.exe");
    if (heavyLogBin.exists()) {
        // Create menu item
        QAction *heavyLogAction = menu->addAction(tr("Heavylog", "Menu"));
        heavyLogAction->setCheckable(true);
        // Store if heavylog is enabled
        bool heavyLogEnabled = Settings::getLauncherSetting("GAME_HEAVY_LOG_ENABLED").toBool();
        // Set toggle state of menu item
        heavyLogAction->setChecked(heavyLogEnabled);
        // Update play button
        ui->playButton->setText(heavyLogEnabled ? "  " + tr("Play (hvlog)", "Button text") : tr("Play", "Button text"));
        // Connect heavylog toggle
        connect(heavyLogAction, &QAction::triggered, this, [this, heavyLogAction]() {
            bool enabled = heavyLogAction->isChecked();
            ui->playButton->setText(enabled ? "  " + tr("Play (hvlog)", "Button text") : tr("Play", "Button text"));
            // Update settings to remember this
            Settings::setLauncherSetting("GAME_HEAVY_LOG_ENABLED", enabled);
        });
    }

    // View logs. Sits beside Heavylog because that is what a user has just switched on
    // when they want to read one -- and until now there was no way to read either log
    // from inside the launcher at all, only by knowing where the game directory is.
    menu->addAction(tr("View logs", "Menu"), [this]() {
        LogViewerDialog::showLauncherLog(this);
    });

    // Download music action
    // Kept unconditional so a user whose music dir is empty always has a way to fix it.
    // Without this the download is only reachable via the '--download-music' argument or
    // by making the launcher believe the original DK files went missing.
    menu->addSeparator();
    menu->addAction(tr("Download music", "Menu"), [this]() {
        qDebug() << "Download music selected!";
        DownloadMusicDialog downloadMusicDialog(this);
        downloadMusicDialog.exec();
    });

    // Attach the menu to the button
    ui->playExtraButton->setMenu(menu);
}

void LauncherMainWindow::refreshSaveFilesMenu()
{
    if (KfxVersion::hasFunctionality("load_save_directly") == false) {
        return;
    }

    // Clear any old loaded saves
    this->saveFilesMenu->clear();

    // Add saves to 'Load game'
    QList<SaveFile *> saveFileList = SaveFile::getAll();
    if (saveFileList.empty()) {
        this->saveFilesMenu->setDisabled(true);
    } else {
        this->saveFilesMenu->setDisabled(false);
        for (auto &saveFile : saveFileList) {
            this->saveFilesMenu->addAction(saveFile->toString(), [this, saveFile]() {
                // Handle loading the save file
                qDebug() << "Loading save file:" << saveFile;
                // TODO: startGame(Game::StartType::LOAD_SAVE, saveFile->saveName);
            });
        }
    }
}

void LauncherMainWindow::refreshCampaignMenu()
{
    if (KfxVersion::hasFunctionality("start_campaign_directly") == false) {
        return;
    }

    // Clear any old loaded campaigns in the list
    this->campaignMenu->clear();

    // Add campaigns to 'Start campaign'
    QList<Campaign *> campaignList = Campaign::getAll();
    if (campaignList.empty()) {
        this->campaignMenu->setDisabled(true);
    } else {
        this->campaignMenu->setDisabled(false);
        for (auto &campaign : campaignList) {
            this->campaignMenu->addAction(campaign->toString(), [this, campaign]() {
                // Start campaign
                qDebug() << "Starting campaign:" << campaign->toString();
                startGame(Game::StartType::CAMPAIGN, campaign->campaignShortName);
            });
        }
    }
}

void LauncherMainWindow::refreshInstallationAwareButtons() {
    bool isKfxInstalled = Helper::isKeeperFxInstalled();
    ui->settingsButton->setDisabled(isKfxInstalled == false);
    ui->playButton->setDisabled(isKfxInstalled == false);
    ui->playExtraButton->setDisabled(isKfxInstalled == false);

    // Play button theme
    QString playButtonTheme = Settings::getLauncherSetting("PLAY_BUTTON_THEME").toString();
    if (playButtonTheme == "qt-fusion-dark") {
        ui->playButton->setStyleSheet("");
        ui->playExtraButton->setStyleSheet("QPushButton::menu-indicator{image:none;width:0px;height:0px;}");
    } else {
        QFile styleSheetFile(QString(":/theme/res/play-button-theme/%1.css").arg(playButtonTheme));
        if (styleSheetFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QString styleSheetString = QString::fromUtf8(styleSheetFile.readAll());
            if (styleSheetString.isEmpty() == false) {
                ui->playButton->setStyleSheet(styleSheetString);
                ui->playExtraButton->setStyleSheet(styleSheetString);
            }
        } else {
            qWarning() << "Failed to load play button theme stylesheet:" << styleSheetFile.fileName();
        }
    }

    // Unearth (Map Editor) button visibility
#ifdef Q_OS_WINDOWS
    // On Windows only show the button if the editor is already present.
    QFile unearthBinary = Helper::getUnearthBinary();
    ui->unearthButton->setVisible(unearthBinary.exists());
#else
    // On Linux the button is always shown; clicking it offers to download
    // and install the Unearth map editor when it is not yet present.
    ui->unearthButton->setVisible(true);
#endif

    // Mods button visibility
    ui->modsButton->setVisible(ModManager::isModsFunctionalityAvailable());
}

void LauncherMainWindow::refreshLogfileButton() {
    QFile logFile(QCoreApplication::applicationDirPath() + "/keeperfx.log");
    ui->logFileButton->setDisabled(logFile.exists() == false);
}

void LauncherMainWindow::on_logFileButton_clicked()
{
    // Use default text editor to open keeperfx.log file
    QString logFilePath = QCoreApplication::applicationDirPath() + "/keeperfx.log";
    QFile logFile(logFilePath);
    if (logFile.exists()) {
        Helper::openUrl(QUrl::fromLocalFile(logFilePath));
    } else {
        qWarning() << "File does not exist: " << logFilePath;
    }
}

void LauncherMainWindow::on_workshopButton_clicked()
{
    // Use default browser to open the workshop URL
    QUrl url("https://keeperfx.net/workshop");
    Helper::openUrl(url);
}

bool LauncherMainWindow::askForKeeperFxInstall()
{
    // Ask if user wants to install KeeperFX
    int result = QMessageBox::question(this, "KeeperFX", tr("The launcher is unable to find 'keeperfx.exe'.\n\nDo you want to download and install KeeperFX?", "MessageBox Text"));

    // Check if user declines
    if(result != QMessageBox::Yes){

        // Ask if they are sure
        result = QMessageBox::question(this, tr("Confirmation", "MessageBox Title"), tr("Are you sure?\n\nYou will be unable to play KeeperFX.", "MessageBox Text"));
        if(result == QMessageBox::Yes){

            // User does not want to install KeeperFX
            return false;
        }
    }

    // User wants to install KeeperFX
    return true;
}

void LauncherMainWindow::on_settingsButton_clicked() {

    // Remember
    QString oldReleaseVersion = Settings::getLauncherSetting("CHECK_FOR_UPDATES_RELEASE").toString();
    bool oldUpdateCheckEnabled = Settings::getLauncherSetting("CHECK_FOR_UPDATES_ENABLED").toBool();
    QString oldLauncherLanguage = Settings::getLauncherSetting("LAUNCHER_LANGUAGE").toString();
    bool websiteIntegration = Settings::getLauncherSetting("WEBSITE_INTEGRATION_ENABLED").toBool();

    // Open settings dialog
    SettingsDialog settingsDialog(this);
    settingsDialog.exec();

    // Refresh buttons and version UI
    refreshInstallationAwareButtons();
    refreshKfxVersionInGui(); // This also updates the window title

    // Check if launcher language has changed
    if(oldLauncherLanguage != Settings::getLauncherSetting("LAUNCHER_LANGUAGE").toString()){

        // Ask user if they want to restart their launcher
        qDebug() << "Launcher language has changed so asking for launcher restart";
        int result = QMessageBox::question(this,
                                           tr("Language has changed", "MessageBox Title"),
                                           tr("The launcher has to restart to change its language. Do you want to do that now?", "MessageBox Text"));
        if (result == QMessageBox::Yes) {

            qDebug() << "Restarting launcher to change the language";

            // Remove possible --language parameter because it would be weird if it were still active after changing the language
            LauncherOptions::removeArgumentOption("language");

            // Hide this launcher's window and pipe the exit code from the new launcher process to the exit of this one
            // We do this because we want to allow users to keep a handle on the original process
            this->hide();
            QCoreApplication::exit(QProcess::execute(QCoreApplication::applicationFilePath(), LauncherOptions::getArguments()));
            return;
        }
    }

    // Check if we need to check for updates when the settings dialog has closed.
    // We'll check for updates if at least one of the following conditions is met:
    // - If automatic update checks were disabled and have been enabled now
    // - If the 'Game Release Channel' has changed (Ex.: Stable to Alpha)
    if(
        (Settings::getLauncherSetting("CHECK_FOR_UPDATES_ENABLED").toBool() == true && oldUpdateCheckEnabled == false)
        || oldReleaseVersion != Settings::getLauncherSetting("CHECK_FOR_UPDATES_RELEASE").toString()
    ){
        qDebug() << "Settings regarding updates have been enabled or changed so asking for update";
        checkForKfxUpdate(true);
    }

    // Website integration
    if (websiteIntegration != Settings::getLauncherSetting("WEBSITE_INTEGRATION_ENABLED").toBool()) {
        showLoadingSpinner(); // This also hides everything
        loadLatestFromKfxNet();
    }
}

void LauncherMainWindow::clearLatestFromKfxNet()
{
    // Delete all news articles and labels within the parent widget.
    // We don't delete all childeren in the main window because the layout is part of it too.
    // We also don't use "delete later" because we check if the list is empty afterwards.

    for (NewsArticleWidget *widget : ui->KfxNewsList->findChildren<NewsArticleWidget*>()) {
        delete widget;
    }
    for (WorkshopItemWidget *widget : ui->KfxWorkshopItemList->findChildren<WorkshopItemWidget*>()) {
        delete widget;
    }
    for (QLabel *label : ui->KfxNewsList->findChildren<QLabel*>()) {
        delete label;
    }
    for (QLabel *label : ui->KfxWorkshopItemList->findChildren<QLabel*>()) {
        delete label;
    }
}

void LauncherMainWindow::loadLatestFromKfxNet()
{
    // Check if website integration is disabled
    if (Settings::getLauncherSetting("WEBSITE_INTEGRATION_ENABLED") == false) {
        hideLoadingSpinner(false);
        return;
    }

    // Make sure we're not already loading
    if (isLoadingLatestFromKfxNet) {
        return;
    }

    // Remember that we are loading
    isLoadingLatestFromKfxNet = true;

    // Make sure the loading spinner is shown
    showLoadingSpinner();

    // Clear the existing data in the lists
    clearLatestFromKfxNet();

    // Create thread so we don't block the main thread
    QThread::create([this]() {
        // Get latest workshop items and news from the website
        // We use QtConcurrent so they are loaded in separate threads
        auto fetchWorkshopItems = QtConcurrent::run([this]() { return ApiClient::getJsonResponse(QUrl("/v1/workshop/latest")); });
        auto fetchLatestNews = QtConcurrent::run([this]() { return ApiClient::getJsonResponse(QUrl("/v1/news/latest")); });
        // Our own releases. keeperfx.net carries the Windows project's news, so without
        // this the panel never mentions a Tux Edition build at all -- even though the
        // updater is installing them.
        auto fetchTuxNews = QtConcurrent::run([]() { return ApiClient::getTuxEditionNews(); });

        // Wait for both threads to finish
        fetchWorkshopItems.waitForFinished();
        fetchLatestNews.waitForFinished();
        fetchTuxNews.waitForFinished();

        // Put our releases ahead of upstream's articles in the same array, so everything
        // downstream -- thumbnail prefetch, widget construction -- handles both without
        // knowing the difference. Upstream's news is kept rather than replaced: their
        // engine changes reach our players too.
        QJsonDocument mergedNews = fetchLatestNews.result();
        const QJsonArray tuxArticles = fetchTuxNews.result();
        if (tuxArticles.isEmpty() == false) {
            QJsonObject newsObj = mergedNews.object();
            QJsonArray combined = tuxArticles;
            for (const QJsonValue &article : newsObj["articles"].toArray()) {
                combined.append(article);
            }
            newsObj["articles"] = combined;
            mergedNews = QJsonDocument(newsObj);
        }

        // Emit a signal to pass the data to the main thread
        QMetaObject::invokeMethod(
            this, [this, fetchWorkshopItems, mergedNews]() { emit kfxNetRetrieval(fetchWorkshopItems.result(), mergedNews); }, Qt::QueuedConnection);
        
    })->start();
}

void LauncherMainWindow::onKfxNetRetrieval(QJsonDocument workshopItems, QJsonDocument latestNews)
{
    // Create a thread so we don't lock the main thread while grabbing the images
    QThread::create([this, workshopItems, latestNews]() {
        QMutex mapMutex;
        QThreadPool *threadPool = QThreadPool::globalInstance();

        QList<QJsonObject> workshopItemList;
        QList<QJsonObject> newsArticleList;

        QMap<QString, QPixmap> pixmapMap;

        QSize workshopItemThumbnailSize(80, 80);
        QSize newsArticleThumbnailSize(100, 100);

        if (workshopItems.isEmpty() == false) {
            QJsonObject workshopItemsObj = workshopItems.object();
            QJsonArray workshopItemsArray = workshopItemsObj["workshop_items"].toArray();

            // Loop trough workshop items
            int currentLoopCount = 0;
            for (int i = 0; i < workshopItemsArray.size(); ++i) {

                const QJsonValue workshopItemValue = workshopItemsArray[i];

                // Only allow the max amount of items
                if (currentLoopCount++ >= MAX_WORKSHOP_ITEMS_SHOWN) {
                    break;
                }

                // Get workshop item as object
                QJsonObject workshopItem = workshopItemValue.toObject();
                workshopItemList.append(workshopItem);

                // Get thumbnail URL
                QString thumbnailUrl;
                if (workshopItem["thumbnail"].isNull() == false) {
                    thumbnailUrl = workshopItem["thumbnail"].toString();
                } else {
                    // The API returns a default image for items without one so we can just use it
                    thumbnailUrl = workshopItem["image"].toString();
                }

                // Start a thread to get the pixmap and convert it to an image
                threadPool->start([thumbnailUrl, workshopItemThumbnailSize, &pixmapMap, &mapMutex]() {
                    QPixmap pixmap = ImageHelper::getOnlineScaledPixmap(QUrl(thumbnailUrl), workshopItemThumbnailSize);

                    // Use a mutex to protect shared access to the QMap
                    QMutexLocker locker(&mapMutex);
                    pixmapMap[thumbnailUrl] = pixmap;
                });
            }
        }

        if (latestNews.isEmpty() == false) {
            QJsonObject latestNewsArticleObj = latestNews.object();
            QJsonArray newsArticlesArray = latestNewsArticleObj["articles"].toArray();

            // Loop trough news articles
            int currentLoopCount = 0;
            for (int i = 0; i < newsArticlesArray.size(); ++i) {

                const QJsonValue newsArticleValue = newsArticlesArray[i];

                // Only allow the max amount of items
                if (currentLoopCount++ >= MAX_NEWS_ARTICLES_SHOWN) {
                    break;
                }

                // Get workshop item as object
                QJsonObject newsArticle = newsArticleValue.toObject();
                newsArticleList.append(newsArticle);

                // Get thumbnail URL
                QString thumbnailUrl = newsArticle["image"].toString();

                // Start a thread to get the pixmap and convert it to an image
                threadPool->start([thumbnailUrl, newsArticleThumbnailSize, &pixmapMap, &mapMutex]() {
                    QPixmap pixmap = ImageHelper::getOnlineScaledPixmap(QUrl(thumbnailUrl), newsArticleThumbnailSize);

                    // Use a mutex to protect shared access to the QMap
                    QMutexLocker locker(&mapMutex);
                    pixmapMap[thumbnailUrl] = pixmap;
                });
            }
        }

        // Wait for all tasks to finish
        threadPool->waitForDone();

        // Emit signal so we can update the GUI
        QMetaObject::invokeMethod(
            this, [this, workshopItemList, newsArticleList, pixmapMap]() { emit kfxNetImagesLoaded(workshopItemList, newsArticleList, pixmapMap); }, Qt::QueuedConnection);
    })->start();
}

void LauncherMainWindow::onKfxNetImagesLoaded(QList<QJsonObject> workshopItemList, QList<QJsonObject> newsArticleList, QMap<QString, QPixmap> pixmapMap)
{
    // Create widget lists
    QList<QWidget *> workshopItemWidgets;
    QList<QWidget *> newsArticleWidgets;

    if (workshopItemList.isEmpty() == false) {
        for (const QJsonObject &workshopItem : workshopItemList) {
            // Create the widget
            WorkshopItemWidget *workshopItemWidget = new WorkshopItemWidget(this);
            workshopItemWidget->setTitle(workshopItem["name"].toString());
            workshopItemWidget->setType(workshopItem["category"].toString());
            workshopItemWidget->setDate(workshopItem["created_timestamp"].toString());
            workshopItemWidget->setAuthor(workshopItem["submitter"].toObject()["username"].toString());
            workshopItemWidget->setTargetUrl(workshopItem["url"].toString());

            // No minimum is imposed here: the card's own layout (an 80px thumbnail
            // beside title/type/date/author) already fixes it at about 300px, and a
            // smaller number was simply ignored -- which is why the grid collapsed to
            // a single column. Only cap the upper end, so surplus width becomes extra
            // COLUMNS via reflowWorkshopGrid() rather than absurdly wide cards.
            workshopItemWidget->setMaximumWidth(340);
            workshopItemWidget->setFixedHeight(110);

            // Set image
            if (workshopItem["thumbnail"].isNull() == false) {
                workshopItemWidget->setImagePixmap(pixmapMap[workshopItem["thumbnail"].toString()]);
            } else {
                workshopItemWidget->setImagePixmap(pixmapMap[workshopItem["image"].toString()]);
            }

            // Add the widget to the list
            workshopItemWidgets.append(workshopItemWidget);
        }
    }

    if (newsArticleList.isEmpty() == false) {
        for (const QJsonObject &newsArticle : newsArticleList) {
            // Create the widget
            NewsArticleWidget *newsArticleWidget = new NewsArticleWidget(this);
            newsArticleWidget->setTitle(newsArticle["title"].toString());
            newsArticleWidget->setDate(newsArticle["created_timestamp"].toString());
            newsArticleWidget->setTargetUrl(newsArticle["url"].toString());

            if (newsArticle["excerpt"].isNull() == false) {
                newsArticleWidget->setExcerpt(newsArticle["excerpt"].toString());
            } else {
                newsArticleWidget->setExcerpt("");
            }

            // News cards are one per row and read as a headline plus an excerpt, so
            // they take the panel width -- but only up to a point. Beyond roughly
            // 900px the excerpt becomes a single unreadable line stretched across
            // the screen, which is a different kind of bad layout.
            newsArticleWidget->setMinimumWidth(420);
            newsArticleWidget->setMaximumWidth(900);
            newsArticleWidget->setFixedHeight(110);

            // The API returns a default image for items without one so we can just pass it
            newsArticleWidget->setImagePixmap(pixmapMap[newsArticle["image"].toString()]);

            // Add the widget to the list
            newsArticleWidgets.append(newsArticleWidget);
        }
    }

    // Disable updating UI widgets while adding child widgets
    ui->KfxWorkshopItemList->setUpdatesEnabled(false);
    ui->KfxNewsList->setUpdatesEnabled(false);

    // Add widgets
    for (QWidget *widget : workshopItemWidgets) {
        ui->KfxWorkshopItemList->layout()->addWidget(widget);
    }
    // QLayout::addWidget() drops every card into column 0 of the grid, so they end
    // up in a single tall stack no matter how wide the panel is. Lay them out
    // properly now that they all exist.
    reflowWorkshopGrid();

    for (QWidget *widget : newsArticleWidgets) {
        ui->KfxNewsList->layout()->addWidget(widget);
    }

    // Enable updating UI widgets after adding child widgets
    ui->KfxWorkshopItemList->setUpdatesEnabled(true);
    ui->KfxNewsList->setUpdatesEnabled(true);

    this->hideLoadingSpinner(true);
    isLoadingLatestFromKfxNet = false;
}

void LauncherMainWindow::reflowWorkshopGrid()
{
    QGridLayout *grid = qobject_cast<QGridLayout *>(ui->KfxWorkshopItemList->layout());
    if (grid == nullptr) {
        return;
    }
    // Resizing the cards below resizes the panel, which fires the resize filter that
    // calls this again. Bail out of the nested call instead of recursing until the
    // stack runs out.
    if (workshopReflowInProgress) {
        return;
    }
    workshopReflowInProgress = true;

    // Collect the cards in their current order, without destroying them.
    QList<QWidget *> cards;
    while (QLayoutItem *item = grid->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            cards.append(w);
        }
        delete item;
    }
    if (cards.isEmpty()) {
        workshopReflowInProgress = false;
        return;
    }

    // How many fit across, and how wide may each then be?
    //
    // Two values matter and they are not the same. sizeHint() is what a card wants
    // (its thumbnail plus a readable text column); minimumSizeHint() is the least its
    // internal layout will accept. Sizing the column count off the minimum -- as this
    // first did -- packs in one card too many, and since the panel has its horizontal
    // scrollbar disabled the surplus is silently CLIPPED rather than scrolled.
    const QWidget *sample = cards.first();
    const int cardWidth = qMax(sample->sizeHint().width(), sample->minimumSizeHint().width());
    const int spacing = grid->horizontalSpacing() >= 0 ? grid->horizontalSpacing() : 3;
    const QMargins margins = grid->contentsMargins();

    // Measure against the scroll area's VIEWPORT, not this panel's own width.
    //
    // The panel's width is a consequence of the column count, not an input to it.
    // The scroll area is widgetResizable with its horizontal scrollbar always off,
    // so Qt never shrinks the panel below the grid's own minimum -- and at N columns
    // that minimum is N cards wide. Measuring width() therefore reads back the
    // answer from last time: once the grid reached four columns it reported four
    // columns' worth at every window size, the count could never fall, and narrowing
    // the window clipped the last card instead of wrapping it onto a second row.
    // The viewport is the real constraint and does not move with the grid.
    int panelWidth = ui->KfxWorkshopItemList->width();
    if (const QScrollArea *area = findChild<QScrollArea *>()) {
        if (const QWidget *viewport = area->viewport()) {
            // The panel is inset from the viewport by the margins of everything
            // between them; measure that rather than assuming it.
            const QWidget *contents = area->widget();
            const int inset = (contents != nullptr)
                                  ? qMax(0, contents->width() - ui->KfxWorkshopItemList->width())
                                  : 0;
            panelWidth = qMin(panelWidth, viewport->width() - inset);
        }
    }
    const int available = panelWidth - margins.left() - margins.right();

    int columns = (available + spacing) / (cardWidth + spacing);
    columns = qBound(1, columns, cards.size());

    // Then pin every card to exactly the column width. Without this they render at
    // their own preferred size, which need not divide into the space available, and
    // the last one in each row gets cut off at the panel edge.
    const int columnWidth = (available - (columns - 1) * spacing) / columns;
    for (QWidget *card : cards) {
        card->setMaximumWidth(qMax(columnWidth, sample->minimumSizeHint().width()));
    }

    for (int i = 0; i < cards.size(); ++i) {
        grid->addWidget(cards[i], i / columns, i % columns);
    }
    for (int c = 0; c < columns; ++c) {
        grid->setColumnStretch(c, 1);
    }

    workshopReflowInProgress = false;
}

void LauncherMainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    reflowWorkshopGrid();
}

bool LauncherMainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // The window's own resizeEvent fires before the scroll area passes its viewport
    // width down to this panel, so reflowing there alone measures a width that is
    // still the .ui's design value -- which is why the grid collapsed to one column
    // at any window size. Watch the panel itself and reflow when IT is resized.
    if (watched == ui->KfxWorkshopItemList && event->type() == QEvent::Resize) {
        reflowWorkshopGrid();
    }
    return QMainWindow::eventFilter(watched, event);
}

void LauncherMainWindow::checkForNewLauncher()
{
    // Check for a possible updated launcher
    // On Windows we can query the file info of a new launcher binary
    // But on Linux we just check if a new launcher binary exists

    // TODO: figure out if we can check the launcher version on linux?

#ifdef Q_OS_WINDOWS

    // Windows binary
    QString newAppBinString(QCoreApplication::applicationDirPath() + "/keeperfx-launcher-qt-new.exe");

    // Check if a new launcher binary exists
    QFile newAppBin(newAppBinString);
    if (newAppBin.exists()) {

        // Get the version of the new launcher
        QString newLauncherVersion = KfxVersion::getVersionString(newAppBin);
        if(newLauncherVersion.isEmpty()){

            qDebug() << "A new launcher binary was found but we failed to grab its version";
            qDebug() << "We'll start it just in case";

            // Start the new launcher
            // This needs to be detached because we are going the remove the current running launcher
            QProcess::startDetached(newAppBinString, LauncherOptions::getArguments());
            QApplication::quit();
            return;

        } else {

            qDebug() << "New launcher found:" << newAppBinString << QString("v" + newLauncherVersion);
            qDebug() << "Current launcher version:" << LAUNCHER_VERSION;

            // Check if new launcher is newer
            if(KfxVersion::isNewerVersion(newLauncherVersion, LAUNCHER_VERSION)){

                qDebug() << "Starting new launcher because it is newer";
                // Start the new launcher
                // This needs to be detached because we are going the remove the current running launcher
                QProcess::startDetached(newAppBinString, LauncherOptions::getArguments());
                QApplication::quit();
                return;

            } else {

                // The new launcher can be removed because it is not newer than our one
                newAppBin.remove();
                qDebug() << "New launcher is removed because it is older";
            }
        }
    }

#else
    // Linux binary
    QString newAppBinString(QCoreApplication::applicationDirPath() + "/keeperfx-launcher-qt-new");

    // Check if a new launcher binary exists
    QFile newAppBin(newAppBinString);
    if (newAppBin.exists()) {

        qDebug() << "New launcher found. Starting it now";

        // Start the new launcher
        // This needs to be detached because we are going the remove the current running launcher
        QProcess::startDetached(newAppBinString, LauncherOptions::getArguments());
        QApplication::quit();
        return;
    }

#endif
}

void LauncherMainWindow::checkForFileRemoval()
{
    // Check if we need to skip leftover file removal
    if (LauncherOptions::isSet("skip-file-removal") == true) {
        qDebug() << "Skipping leftover file removal (skip-file-removal)";
        return;
    }

    // Remove 'save/deleteme.txt'
    // We remove it manually because this will almost always be present after an install (or update)
    QFile saveDeleteMeFile(QCoreApplication::applicationDirPath() + "/save/deleteme.txt");
    if (saveDeleteMeFile.exists()) {
        saveDeleteMeFile.remove();
    }

    // Spawn a thread for the file removal
    // We do this in a thread so we can already show the launcher main window in the meanwhile
    QThread::create([this]() {

        // Check if file exists that contains files that should be removed
        QString fileRemovalFilename = QString("launcher-auto-file-removal.txt");
        QFile fileRemovalFile(QCoreApplication::applicationDirPath() + "/" + fileRemovalFilename);
        if (fileRemovalFile.exists()) {

            // Get files to remove based on KfxVersion
            QStringList filesToRemove = FileRemover::processFile(fileRemovalFile, KfxVersion::currentVersion.version);

            // If there are files that should be removed
            if(filesToRemove.length() > 0){
                qDebug() << "Files found that should be removed:" << filesToRemove;

                // Emit signal for file removal
                emit this->filesToRemoveFound(filesToRemove);

            } else {
                qDebug() << "No files to remove found.";
            }
        } else {
            qInfo() << "File-removal file not found:" << fileRemovalFilename;
        }

    })->start();
}

void LauncherMainWindow::onFilesToRemoveFound(QStringList filesToRemove)
{
    // Workaround to make sure main launcher window is visible
    if (!this->isVisible()) {
        QTimer::singleShot(100, this, [this, filesToRemove]() {
            emit this->filesToRemoveFound(filesToRemove);
        });
        return;
    }

    // Check if user wants to remove leftover files automatically (silently)
    if(Settings::getLauncherSetting("AUTO_REMOVE_LEFTOVER_FILES") == true){
        qDebug() << "Removing leftover files automatically without user interaction";

        // Loop through the list of files
        for (const QString &filePath : std::as_const(filesToRemove)) {

            // Get the file
            QFile file(QCoreApplication::applicationDirPath() + "/" + filePath);
            if (file.exists()) {

                // Remove the file
                if (file.remove()) {
                    qDebug() << "Removed leftover file:" << filePath;
                } else {
                    // There isn't really a need to tell the user here
                    // If they get into trouble the logs will tell us there's a problem here
                    qWarning() << "Failed to remove leftover file:" << filePath;
                }
            }
        }
        return;
    }

    // Show file removal dialog
    FileRemoverDialog fileRemoverDialog(this, filesToRemove);
    fileRemoverDialog.exec();
}

void LauncherMainWindow::onUpdateFound(KfxVersion::VersionInfo versionInfo)
{
    // Hide update icon
    this->onShowUpdateIcon(false);

    // Start updater
    bool autoUpdate = Settings::getLauncherSetting("AUTO_UPDATE") == true;
    UpdateDialog updateDialog(this, versionInfo, autoUpdate);
    updateDialog.exec();

    // Reload current version
    if (KfxVersion::loadCurrentVersion() == true) {
        refreshKfxVersionInGui();
    }

    // Check if a new launcher was downloaded
    // This will restart the launcher if needed
    checkForNewLauncher();

    // Verify the binaries against known certificates
    verifyBinaryCertificates();

    // Check if there are any files that should be removed
    checkForFileRemoval();

    // Refresh the installation-aware buttons
    // It's possible an update is done that fixes the installation and adds the binary again
    refreshInstallationAwareButtons();
}

void LauncherMainWindow::onShowUpdateIcon(bool show)
{
    if(show == false){
        if (QMovie* movie = ui->versionUpdateSpinnerLabel->movie()) {
            movie->stop();
            movie->deleteLater();
        }
        ui->versionUpdateSpinnerLabel->clear();
        return;
    }

    // Load animated loading spinner GIF
    QMovie* movie = new QMovie(":/res/img/spinner.gif");
    movie->setScaledSize(QSize(16, 16));
    if (movie->isValid()) {
        // Load GIF into the placeholder label
        ui->versionUpdateSpinnerLabel->setMovie(movie);
        movie->start();
    } else {
        // Fallback to text
        ui->versionUpdateSpinnerLabel->setText("...");
    }
}

// Wrapper function because we can't use the 'ignoreInterval' parameter in slots
void LauncherMainWindow::forceKfxUpdateCheck() {
    // A click on the version label: the player asked, so an update they put off
    // earlier is offered again (it still says nothing when there is none).
    this->checkForKfxUpdate(true, false, true);
}

void LauncherMainWindow::checkForKfxUpdate(bool ignoreInterval, bool showMessageBox, bool playerAsked)
{
    qDebug() << "Checking for KeeperFX update";

    // An install assembled by a package manager cannot be updated by the launcher's
    // own updater: its engine and data are root-owned files outside the game
    // directory, and the updater would download the whole payload only to fail
    // extracting over them. It is checked against what the package manager offers
    // instead, and updated by it (checkForPackagedUpdate). The interval below
    // applies to it as to any other install.
    const bool packageManaged = Helper::isPackageManagedInstall();

    // Only update from stable and alpha
    if (packageManaged == false &&
        KfxVersion::currentVersion.type != KfxVersion::ReleaseType::STABLE &&
        KfxVersion::currentVersion.type != KfxVersion::ReleaseType::ALPHA) {
        qDebug() << "Not updating because we are not on stable or alpha version";
        checkForFileRemoval(); // Check if there are any files that should be removed
        return;
    }

    // Get the current timestamp
    QDateTime currentTimestamp = QDateTime::currentDateTimeUtc();

    // Check if we need to handle the interval
    // This depends on whether it's an automatic or manual check
    if(ignoreInterval == false){

        // Get interval and check if we need to use intervals
        // Anything below 1 means we'll not use an interval for checking
        int intervalDays = Settings::getLauncherSetting("CHECK_FOR_UPDATES_INTERVAL_DAYS").toInt();
        if(intervalDays > 0){

            // Get last timestamp of update
            QString lastTimestampString = Settings::getLauncherSetting("CHECK_FOR_UPDATES_LAST_TIMESTAMP").toString();
            QDateTime lastTimestamp = QDateTime::fromString(lastTimestampString, Qt::ISODate);

            // Make sure timestamp is valid
            if(lastTimestamp.isValid() == false){
                qWarning() << "Invalid timestamp for 'CHECK_FOR_UPDATES_LAST_TIMESTAMP' launcher setting:" << lastTimestampString;
                return;
            }

            // Check if we need to update
            if(lastTimestamp.addDays(intervalDays) > currentTimestamp) {
                qDebug() << "Not updating because we have not passed the interval for updates yet:" << QString(QString::number(intervalDays) + " day");
                checkForFileRemoval(); // Check if there are any files that should be removed
                return;
            } else {
                qDebug() << "Update interval is passed, checking for update";
            }
        } else {
            qDebug() << "Interval is disabled for this update check";
        }
    } else {
        qDebug() << "Bypassing possible interval for this update check";
    }

    // Remember current timestamp for interval checks
    Settings::setLauncherSetting("CHECK_FOR_UPDATES_LAST_TIMESTAMP", currentTimestamp.toString(Qt::ISODate));

    // Spawn a thread
    // We don't want any slow internet connections block our main thread
    // Read here, not on the thread: the offer writes it from the GUI thread.
    const QString declinedVersion = packageManaged
        ? Settings::getLauncherSetting("PACKAGED_UPDATE_DECLINED").toString() : QString();

    QThread::create([this, showMessageBox, playerAsked, packageManaged, declinedVersion]() {

        if (packageManaged) {
            // When an update is offered, the leftover-file check runs after the offer
            // (onPackagedUpdateFound), as the AppImage path runs it after its dialog.
            if (checkForPackagedUpdate(showMessageBox, showMessageBox || playerAsked, declinedVersion) == false) {
                checkForFileRemoval(); // Check if there are any files that should be removed
            }
            return;
        }

        // Get release type
        QString typeString = Settings::getLauncherSetting("CHECK_FOR_UPDATES_RELEASE").toString();
        KfxVersion::ReleaseType type = KfxVersion::getReleaseTypefromString(typeString);

        // Only update to stable and alpha
        if (type != KfxVersion::ReleaseType::STABLE && type != KfxVersion::ReleaseType::ALPHA) {
            qDebug() << "Invalid auto update release type:" << typeString;
            checkForFileRemoval(); // Check if there are any files that should be removed
            return;
        }

        // Get latest version for this release type
        // Show update icon next to version while we are checking
        emit this->showUpdateIcon(true);
        auto latestVersionInfo = KfxVersion::getLatestVersion(type);
        emit this->showUpdateIcon(false);

        // Check if the latest version was found
        if (latestVersionInfo) {

            // Check if the version is newer, or the channel switches back to stable
            if (KfxVersion::isUpdateOffered(type, latestVersionInfo.value(), KfxVersion::currentVersion)) {
                qDebug() << "Update found:" << latestVersionInfo->version;

                // Emit signal for update
                emit this->updateFound(latestVersionInfo.value());
                return;

            } else {
                qDebug() << "No updates found";

                if(showMessageBox){
                    // Invoke so we can show the messagebox on the main GUI thread
                    QMetaObject::invokeMethod(this, [this]() {
                        QMessageBox::information(
                            this, // or a valid parent widget if available
                            tr("KeeperFX Update", "MessageBox Title"),
                            tr("No updates at this time — you're on the latest version!", "MessageBox Text")
                        );
                    }, Qt::QueuedConnection);
                }
            }
        } else {
            if(showMessageBox) {
                // On the GUI thread: this lambda runs on the update-check thread, where
                // a widget must not be created.
                QMetaObject::invokeMethod(this, [this]() {
                    QMessageBox::warning(this,
                        tr("KeeperFX Update", "MessageBox Title"),
                        tr("Unable to grab latest KeeperFX version from the website. Try again later.\n\n"
                            "If the issue persists, check your internet connection and firewall settings.", "MessageBox Text"));
                }, Qt::QueuedConnection);
            }
        }

        // Check if there are any files that should be removed
        checkForFileRemoval();

    })->start();
}

// The text players were shown before the packaged update check existed, still right
// whenever the launcher cannot do the update itself. One copy, so the translations
// that exist for it keep matching.
QString LauncherMainWindow::packagedHowToUpdateText()
{
    return tr("This copy of KeeperFX was installed by your package manager, "
              "which owns the game files.\n\n"
              "Update it the same way you installed it — for example "
              "'yay -Syu' on Arch — and this launcher will follow along.",
              "MessageBox Text");
}

// The update check of a package-managed install (see packagedupdate.h). Runs on the
// update-check thread: everything it shows goes through the GUI thread. True when an
// update was offered.
bool LauncherMainWindow::checkForPackagedUpdate(bool showMessageBox, bool playerAsked, const QString &declinedVersion)
{
    qInfo() << "This install is managed by a package manager: comparing pacman's version with the AUR's";

    emit this->showUpdateIcon(true);
    const std::optional<QString> installed = PackagedUpdate::installedVersion();
    const std::optional<QString> latest = installed ? PackagedUpdate::latestAurVersion() : std::nullopt;
    emit this->showUpdateIcon(false);

    // Not a package pacman knows (another distribution's, or a layout made by hand).
    if (!installed) {
        qInfo() << "pacman knows no" << PackagedUpdate::enginePackage() << "package; nothing to compare";
        if (showMessageBox) {
            QMetaObject::invokeMethod(this, [this]() {
                QMessageBox::information(this, tr("KeeperFX Update", "MessageBox Title"), packagedHowToUpdateText());
            }, Qt::QueuedConnection);
        }
        return false;
    }

    if (!latest) {
        if (showMessageBox) {
            QMetaObject::invokeMethod(this, [this]() {
                QMessageBox::warning(this, tr("KeeperFX Update", "MessageBox Title"),
                    tr("Unable to grab the latest KeeperFX version from the AUR. Try again later.\n\n"
                       "If the issue persists, check your internet connection and firewall settings.",
                       "MessageBox Text"));
            }, Qt::QueuedConnection);
        }
        return false;
    }

    const std::optional<int> order = PackagedUpdate::compareVersions(*latest, *installed);
    if (!order) {
        qWarning() << "Could not compare" << *latest << "with" << *installed << "(vercmp)";
        if (showMessageBox) {
            QMetaObject::invokeMethod(this, [this]() {
                QMessageBox::information(this, tr("KeeperFX Update", "MessageBox Title"), packagedHowToUpdateText());
            }, Qt::QueuedConnection);
        }
        return false;
    }

    if (*order <= 0) {
        qDebug() << "No updates found: installed" << *installed << "and the AUR offers" << *latest;
        if (showMessageBox) {
            QMetaObject::invokeMethod(this, [this]() {
                QMessageBox::information(this, tr("KeeperFX Update", "MessageBox Title"),
                    tr("No updates at this time — you're on the latest version!", "MessageBox Text"));
            }, Qt::QueuedConnection);
        }
        return false;
    }

    // "Not now" for this exact version keeps the automatic check quiet about it (the
    // interval is 0 days by default, so it would ask at every start); a newer version
    // or a rebuild asks again, and a check the player asks for always does.
    if (playerAsked == false && declinedVersion == *latest) {
        qInfo() << "Update" << *latest << "was declined before; the automatic check does not ask again";
        return false;
    }

    qDebug() << "Update found:" << *latest << "(installed" << *installed << ", from the AUR)";
    emit this->packagedUpdateFound(*installed, *latest, playerAsked);
    return true;
}

void LauncherMainWindow::onPackagedUpdateFound(QString installedVersion, QString latestVersion, bool askedFor)
{
    this->onShowUpdateIcon(false);

    // One offer at a time: the startup check, the version label and a settings save can
    // each find the update while a dialog of this is still open.
    if (packagedOfferOpen) {
        qInfo() << "An update offer is already open";
        return;
    }
    packagedOfferOpen = true;
    offerPackagedUpdate(installedVersion, latestVersion, askedFor);
    packagedOfferOpen = false;

    // Deferred until the offer is answered, so its dialog does not open on top.
    checkForFileRemoval();
}

void LauncherMainWindow::offerPackagedUpdate(const QString &installedVersion, const QString &latestVersion, bool askedFor)
{
    // While a terminal from an earlier offer is being waited for, only a check the
    // player asked for says so -- and lets them open another, if they closed it. The
    // earlier one keeps being watched until a new terminal has started: it may still
    // be running.
    bool reopen = false;
    if (packagedUpgradeTimer != nullptr && packagedUpgradeTimer->isActive()) {
        if (askedFor == false) {
            qInfo() << "An update through the package manager is already under way";
            return;
        }
        QMessageBox again(QMessageBox::Information, tr("KeeperFX Update", "MessageBox Title"),
            tr("KeeperFX %1 is being installed in a terminal window. The launcher restarts on it "
               "once it is installed.\n\nIf you closed that window, open a new one.", "MessageBox Text")
                .arg(packagedUpgradeTarget),
            QMessageBox::NoButton, this);
        QPushButton *openAgain = again.addButton(tr("Open a new window", "MessageBox Button"), QMessageBox::AcceptRole);
        QPushButton *wait = again.addButton(tr("Keep waiting", "MessageBox Button"), QMessageBox::RejectRole);
        again.setDefaultButton(wait);
        again.exec();
        // The update may have finished while the box was open: its restart offer
        // has been made, and there is nothing left to open a window for.
        if (packagedUpgradeTimer->isActive() == false || again.clickedButton() != openAgain) {
            return;
        }
        reopen = true;
    }

    const QString available = tr("KeeperFX %1 is available; you have %2.", "MessageBox Text")
                                  .arg(latestVersion, installedVersion);

    const QString helper = PackagedUpdate::findAurHelper();
    const QString helperName = QFileInfo(helper).fileName();
    std::optional<PackagedUpdate::TerminalLaunch> terminal;
    if (helper.isEmpty() == false) {
        terminal = PackagedUpdate::findTerminal(PackagedUpdate::upgradeCommand(
            helper,
            tr("Finished.", "Terminal Text"),
            tr("The update stopped. Exit code:", "Terminal Text"),
            tr("Press Enter to close this window and go back to the KeeperFX launcher.", "Terminal Text")));
    }

    // Without an AUR helper or a terminal to run it in, say what to run instead.
    if (terminal.has_value() == false) {
        qInfo() << "No AUR helper (yay, paru) or no terminal to run it in; telling the player";
        const QMessageBox::StandardButton seen = QMessageBox::information(
            this, tr("KeeperFX Update", "MessageBox Title"), available + "\n\n" + packagedHowToUpdateText());
        // Said once: the automatic check, at every start by default, is then quiet about
        // this version as after "Not now". A newer version, or a check the player asks
        // for, says it again. A box that closed with the launcher has not been read.
        if (seen == QMessageBox::Ok) {
            Settings::setLauncherSetting("PACKAGED_UPDATE_DECLINED", latestVersion);
        }
        return;
    }

    // The player has already said yes, in the box above, when a window is opened again.
    if (reopen == false) {
        QMessageBox box(QMessageBox::Information, tr("KeeperFX Update", "MessageBox Title"),
            available + "\n\n" +
            tr("This copy was installed by your package manager, so %1 updates it: a terminal "
               "window opens and runs '%1 -Syu', which asks for your password and brings the "
               "rest of your system up to date too. When it is done, the launcher restarts on "
               "the new version.", "MessageBox Text").arg(helperName),
            QMessageBox::NoButton, this);
        QPushButton *updateButton = box.addButton(tr("Update with %1", "MessageBox Button").arg(helperName),
                                                  QMessageBox::AcceptRole);
        QPushButton *notNow = box.addButton(tr("Not now", "MessageBox Button"), QMessageBox::RejectRole);
        box.setDefaultButton(updateButton);
        box.exec();
        if (box.clickedButton() != updateButton) {
            // Only the player's own "Not now" (Escape and closing the box count as it)
            // silences this version, not a box that closed with the launcher.
            if (box.clickedButton() == notNow) {
                qInfo() << "Update through" << helperName << "declined";
                Settings::setLauncherSetting("PACKAGED_UPDATE_DECLINED", latestVersion);
            }
            return;
        }
    }

    QProcess terminalProcess;
    terminalProcess.setProgram(terminal->program);
    terminalProcess.setArguments(terminal->arguments);
    terminalProcess.setProcessEnvironment(Helper::cleanedEnvironment());
    if (terminalProcess.startDetached() == false) {
        qWarning() << "Could not start" << terminal->program;
        QMessageBox::warning(this, tr("KeeperFX Update", "MessageBox Title"),
            tr("The terminal window could not be opened. Run '%1 -Syu' in a terminal "
               "yourself; the launcher follows along.", "MessageBox Text").arg(helperName));
        return;
    }
    qInfo() << "Started" << terminal->program << "to run" << helperName << "-Syu for" << latestVersion;
    watchPackagedUpgrade(latestVersion);
}

// The terminal cannot be waited for -- several (GNOME's, Xfce's) hand the window to a
// server and return at once -- so the package itself is watched: once pacman has the
// new engine package and its transaction is over, the update is done.
void LauncherMainWindow::watchPackagedUpgrade(const QString &targetVersion)
{
    if (packagedUpgradeTimer == nullptr) {
        packagedUpgradeTimer = new QTimer(this);
        packagedUpgradeTimer->setInterval(4000);
        connect(packagedUpgradeTimer, &QTimer::timeout, this, &LauncherMainWindow::onPackagedUpgradeTick);
    }
    packagedUpgradeTarget = targetVersion;
    packagedUpgradeClock.start();
    packagedUpgradeTimer->start();
}

// Each look at pacman runs off the GUI thread: pacman and vercmp take milliseconds,
// but under the disk load of a large upgrade they can take seconds, and the window
// must not freeze for them. The pool task does not know the window: its result comes
// back through a watcher the window owns, so a launcher closed meanwhile drops it.
void LauncherMainWindow::onPackagedUpgradeTick()
{
    // Given up on after an hour: the player closed the terminal, or said no to it.
    if (packagedUpgradeClock.elapsed() > 60LL * 60 * 1000) {
        qInfo() << "Stopped waiting for" << packagedUpgradeTarget << "to be installed";
        packagedUpgradeTimer->stop();
        return;
    }
    if (packagedTickInFlight) {
        return;
    }
    packagedTickInFlight = true;
    const QString target = packagedUpgradeTarget;
    auto *watcher = new QFutureWatcher<std::optional<QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, target]() {
        const std::optional<QString> done = watcher->result();
        watcher->deleteLater();
        packagedTickInFlight = false;
        if (!done || packagedUpgradeTimer == nullptr || packagedUpgradeTimer->isActive() == false
            || packagedUpgradeTarget != target) {
            return;
        }
        packagedUpgradeTimer->stop();
        qInfo() << "pacman now has" << *done;
        offerPackagedRestart(*done);
    });
    watcher->setFuture(QtConcurrent::run([target]() -> std::optional<QString> {
        if (PackagedUpdate::transactionRunning()) {
            return std::nullopt;
        }
        const std::optional<QString> installed = PackagedUpdate::installedVersion();
        if (!installed) {
            return std::nullopt;
        }
        const std::optional<int> order = PackagedUpdate::compareVersions(*installed, target);
        // Looked at again after the query: a transaction that began meanwhile is not
        // over yet.
        if (!order || *order < 0 || PackagedUpdate::transactionRunning()) {
            return std::nullopt;
        }
        return installed;
    }));
}

void LauncherMainWindow::offerPackagedRestart(const QString &installedVersion)
{
    // Quitting the launcher would end a game it started, so the offer waits for the game.
    if (game->isRunning()) {
        qInfo() << "Restart offer waits for the game to end";
        packagedRestartPending = installedVersion;
        return;
    }
    packagedRestartPending.clear();

    const QString wrapper = PackagedUpdate::launcherWrapper();
    if (wrapper.isEmpty()) {
        QMessageBox::information(this, tr("KeeperFX Update", "MessageBox Title"),
            tr("KeeperFX %1 is installed. Start the launcher again to use it.", "MessageBox Text")
                .arg(installedVersion));
        return;
    }
    // Yes is the default: the player has just asked for this update, and Enter must
    // not quietly decline it (Qt would otherwise leave the choice to the style).
    if (QMessageBox::question(this, tr("KeeperFX Update", "MessageBox Title"),
            tr("KeeperFX %1 is installed. Restart the launcher now to use it?", "MessageBox Text")
                .arg(installedVersion),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes) {
        return;
    }

    // The wrapper assembles the game directory it is told to (KEEPERFX_HOME, else the
    // default one): this launcher's own, which need not be the default.
    const QStringList command = PackagedUpdate::restartCommand(QCoreApplication::applicationPid(), wrapper,
                                                               LauncherOptions::getArguments());
    QProcessEnvironment env = Helper::cleanedEnvironment();
    env.insert(QStringLiteral("KEEPERFX_HOME"), QDir(QCoreApplication::applicationDirPath()).absolutePath());
    QProcess restart;
    restart.setProgram(command.first());
    restart.setArguments(command.mid(1));
    restart.setProcessEnvironment(env);
    if (restart.startDetached() == false) {
        qWarning() << "Could not start" << wrapper;
        QMessageBox::information(this, tr("KeeperFX Update", "MessageBox Title"),
            tr("KeeperFX %1 is installed. Start the launcher again to use it.", "MessageBox Text")
                .arg(installedVersion));
        return;
    }
    qInfo() << "Restarting through" << wrapper;
    QApplication::quit();
}

void LauncherMainWindow::verifyBinaryCertificates()
{
    // Check if we need to skip verification
    if (LauncherOptions::isSet("skip-verify") == true) {
        qDebug() << "Skipping certificate file verification (skip-verify)";
        return;
    }

    // List of files to check
    QStringList filesToCheck = {
        // "keeperfx.exe", "keeperfx_hvlog.exe",
        // "keeperfx-launcher-qt.exe",
    };

    QStringList failedFiles;

    // Loop through the files we need to verify
    for (const QString &filePath : filesToCheck) {

        // Load file
        QFile file(QApplication::applicationDirPath() + "/" + filePath);
        if (file.exists() == false) {
            continue;
        }

        // Verify
        if (Certificate::verify(file) == false) {
            failedFiles.append(filePath);
        }
    }

    // If any files have been failed to verify
    if (failedFiles.empty() == false) {

        // Create file list
        QString fileListString;
        for (const QString &filePath : failedFiles) {
            fileListString.append(filePath + "\n");
        }

        // Show messagebox alerting the user
        QMessageBox::warning(this,
                             tr("KeeperFX Verification Error", "MessageBox Title"),
                             tr("The launcher failed to verify the signature of:\n\n"
                                "%1"
                                "\n"
                                "It is highly suggested to only use official KeeperFX files.",
                                "MessageBox Text")
                                 .arg(fileListString));
    }
}

void LauncherMainWindow::startGame(Game::StartType startType, QVariant data1, QVariant data2, QVariant data3)
{
    // pacman replaces the engine and the data under a game started while it installs:
    // that waits. Before that, while the update is still downloading or building, the
    // player is told and may start anyway.
    if (packagedUpgradeTimer != nullptr && packagedUpgradeTimer->isActive()) {
        if (PackagedUpdate::transactionRunning()) {
            QMessageBox::information(this, tr("KeeperFX Update", "MessageBox Title"),
                tr("KeeperFX is being updated in the terminal window. Start the game once the update "
                   "has finished.", "MessageBox Text"));
            return;
        }
        QMessageBox ask(QMessageBox::Question, tr("KeeperFX Update", "MessageBox Title"),
            tr("KeeperFX %1 is being installed in a terminal window. A game started now may have "
               "its files replaced while it runs.", "MessageBox Text").arg(packagedUpgradeTarget),
            QMessageBox::NoButton, this);
        QPushButton *startAnyway = ask.addButton(tr("Start anyway", "MessageBox Button"), QMessageBox::AcceptRole);
        QPushButton *wait = ask.addButton(tr("Wait", "MessageBox Button"), QMessageBox::RejectRole);
        ask.setDefaultButton(wait);
        ask.exec();
        if (ask.clickedButton() != startAnyway) {
            return;
        }
    }

    // Disable buttons that should not be avilable when the game is running
    ui->playButton->setDisabled(true);
    ui->playExtraButton->setDisabled(true);
    ui->settingsButton->setDisabled(true);
    ui->checkForUpdatesButton->setDisabled(true);
    ui->versionLabel->setDisabled(true);

    // Start the game
    bool startStatus = game->start(startType, data1, data2, data3);

    // Make sure game is started
    if (startStatus == false) {
        qDebug() << "Game failed to start";

        // Refresh the installation-aware and logfile buttons
        refreshInstallationAwareButtons();
        refreshLogfileButton();
        ui->checkForUpdatesButton->setDisabled(false);
        ui->versionLabel->setDisabled(false);

        // Get the error
        QString errorString = game->getErrorString();

        // Show messagebox alerting the user
        if (errorString.isEmpty() == false) {
            qDebug() << "Game start error:" << errorString;
            QMessageBox::warning(this,
                                 tr("KeeperFX Error", "MessageBox Title"),
                                 tr("Failed to start KeeperFX.\n\n"
                                    "Error:\n%1",
                                    "MessageBox Text")
                                     .arg(errorString));
        } else {
            QMessageBox::warning(this, tr("KeeperFX Error", "MessageBox Title"), tr("Failed to start KeeperFX. Unknown error.", "MessageBox Text"));
        }
    }
}

void LauncherMainWindow::on_playButton_clicked()
{
    startGame(Game::StartType::NORMAL);
}

void LauncherMainWindow::onGameEnded(int exitCode, QProcess::ExitStatus exitStatus)
{
    refreshInstallationAwareButtons();
    refreshLogfileButton();
    refreshSaveFilesMenu();

    ui->checkForUpdatesButton->setDisabled(false);
    ui->versionLabel->setDisabled(false);

    // Not really required but good to occasionally refresh
    refreshCampaignMenu();

    // An update through the package manager finished while the game was running.
    if (packagedRestartPending.isEmpty() == false) {
        offerPackagedRestart(packagedRestartPending);
    }
}

void LauncherMainWindow::refreshKfxVersionInGui()
{
    qInfo() << "KeeperFX version:" << KfxVersion::currentVersion.fullString;
    ui->versionLabel->setText("v" + KfxVersion::currentVersion.fullString);

    QString windowTitle = tr("KeeperFX Tux Edition", "Window Title") + " - v" + KfxVersion::currentVersion.fullString;

    if(Settings::getLauncherSetting("SHOW_DIR_NAME_IN_WINDOW_TITLE") == true){
        windowTitle.prepend("[ " + QDir(QCoreApplication::applicationDirPath()).dirName() + " ] - ");
    }

    this->setWindowTitle(windowTitle);
}

void LauncherMainWindow::on_openFolderButton_clicked()
{
    // Use default file browser to open Application Folder
    QUrl url = QUrl::fromLocalFile(QCoreApplication::applicationDirPath() + QDir::separator());
    Helper::openUrl(url);
}

void LauncherMainWindow::on_unearthButton_clicked()
{
    // Get file (QFile is non-copyable, so work with the resolved path string)
    QString unearthPath = Helper::getUnearthBinary().fileName();

    // If the editor is not installed, offer to download and install it.
    if (unearthPath.isEmpty()) {
#ifdef Q_OS_WINDOWS
        qWarning() << "Unearth Binary can not be started because it does not exist or is not accessible";
        return;
#else
        qDebug() << "Unearth not found. Offering to download the map editor.";

        DownloadMapEditorDialog downloadMapEditorDialog(this);
        downloadMapEditorDialog.exec();

        // Re-check for the binary after the dialog returns.
        unearthPath = Helper::getUnearthBinary().fileName();
        if (unearthPath.isEmpty()) {
            qDebug() << "Unearth still not found after download dialog. Not launching.";
            return;
        }
#endif
    }

    // Offer an update if Unearth has moved on.
    //
    // Until now the launcher only ever asked "does the binary exist?", so whatever
    // version was installed first stayed forever. That is not academic: a 0.69.931
    // install predates the release that taught Unearth to find a native Linux
    // keeperfx binary, so its file picker filtered for *.exe and could not see the
    // game at all -- and nothing would ever have offered the fix.
    //
    // Checked here rather than at startup: it costs a network round trip, and the
    // only moment it matters is when the editor is about to be used. Unknown or
    // unreachable means stay quiet.
    const QString installedEditorVersion =
        Settings::getLauncherSetting("MAP_EDITOR_VERSION").toString();
    const QString latestEditorVersion = ApiClient::getLatestMapEditorVersion();
    if (latestEditorVersion.isEmpty() == false && installedEditorVersion != latestEditorVersion) {
        // An install made before this setting existed reports no version. Say so
        // plainly rather than claiming to know which one they have.
        const QString have = installedEditorVersion.isEmpty()
                                 ? tr("an older version")
                                 : installedEditorVersion;
        const QMessageBox::StandardButton answer = QMessageBox::question(
            this, tr("Map editor update"),
            tr("You have %1 of the Unearth map editor; %2 is available.\n\n"
               "Update now?")
                .arg(have, latestEditorVersion),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

        if (answer == QMessageBox::Yes) {
            DownloadMapEditorDialog updateDialog(this);
            updateDialog.exec();
            // The download replaces the binary in place; re-resolve in case the
            // new archive unpacks under a differently-named directory.
            const QString updatedPath = Helper::getUnearthBinary().fileName();
            if (updatedPath.isEmpty() == false) {
                unearthPath = updatedPath;
            }
        }
    }

    qDebug() << "Starting Unearth:" << unearthPath;

    // On Linux/Wayland, Unearth's engine (Godot 3.5) renders a black window through
    // XWayland with the GLES3 driver on NVIDIA. GLES2 is more than enough for a 2D
    // map editor and avoids that broken path. (No extra args on Windows.)
    QStringList unearthArgs;
#ifndef Q_OS_WINDOWS
    unearthArgs << "--video-driver" << "GLES2";
#endif

    // Start the process with a cleaned environment, so our bundled AppImage libraries
    // (LD_LIBRARY_PATH/Qt/GIO) don't leak into Unearth and stop it launching.
    if(Helper::startDetachedClean(unearthPath, unearthArgs) == true){
        qDebug() << "Unearth process started";
        return;
    }

    // At this point the binary would have failed to start
    qWarning() << "Failed to start Unearth";

#ifdef Q_OS_UNIX
        qDebug() << "Unearth binary might not be executable. Trying to set permission (UNIX)";

        if(Helper::makeBinaryExecutable(unearthPath) == false){
            qWarning() << "Failed to update Unearth binary file permissions";
            return;
        }

        qDebug() << "Unearth binary file permissions updated";

        if(QProcess::startDetached(unearthPath, unearthArgs) == false){
            qWarning() << "Failed to start Unearth binary even after updating file permissions";
            return;
        }

        qDebug() << "Unearth process started";
#endif
}

void LauncherMainWindow::on_modsButton_clicked()
{
    qDebug() << "Mods button clicked. Opening mods dialog";

    ModManagerDialog modManagerDialog(this);
    modManagerDialog.exec();
}

void LauncherMainWindow::on_browseWorkshopButton_clicked()
{
    qDebug() << "Browse Workshop button clicked. Opening in-launcher workshop browser";

    WorkshopBrowserDialog workshopBrowserDialog(this);
    workshopBrowserDialog.exec();
}

void LauncherMainWindow::on_discordButton_clicked()
{
    // Keeper Klan is the official KeeperFX's Discord, and that game is made for
    // Windows. A good place to talk about the game, but not for problems with
    // this edition, which its makers do not build: say so before opening it.
    if (Settings::getLauncherSetting("SUPPRESS_DISCORD_COMMUNITY_MESSAGEBOX").toBool() == false) {

        QMessageBox msgBox(this);
        msgBox.setWindowTitle(tr("Keeper Klan Discord", "MessageBox Title"));
        msgBox.setIcon(QMessageBox::Information);
        msgBox.setTextFormat(Qt::RichText);
        msgBox.setText(tr("Keeper Klan is the Discord server of the official KeeperFX, which is made for Windows. "
                          "It's a good place to talk about the game and chat with the rest of the community."
                          "<br/><br/>"
                          "It is not the place for problems with KeeperFX: Tux Edition. The KeeperFX team does not "
                          "make this Linux edition, so please report those on our GitHub page instead:<br/>%1",
                          "MessageBox Text")
                           .arg(QString("<a href=\"%1\">%1</a>").arg(CrashContext::ISSUE_TRACKER_URL)));
        msgBox.setTextInteractionFlags(Qt::TextBrowserInteraction);

        QPushButton *openButton = msgBox.addButton(tr("Open Discord", "MessageBox Button"), QMessageBox::AcceptRole);
        msgBox.addButton(QMessageBox::Cancel);
        msgBox.setDefaultButton(openButton);

        // Add "Don't show this again" checkbox
        QCheckBox dontShowAgain(tr("Don't show this again", "Messagebox Checkbox label"));
        dontShowAgain.setStyleSheet("margin-top: 12px;");
        msgBox.setCheckBox(&dontShowAgain);

        msgBox.exec();
        if (msgBox.clickedButton() != openButton) {
            return;
        }
        if (dontShowAgain.isChecked()) {
            Settings::setLauncherSetting("SUPPRESS_DISCORD_COMMUNITY_MESSAGEBOX", true);
        }
    }

    // Use default browser to open Discord invite
    QUrl url("https://discord.gg/WxgE8WZBku");
    Helper::openUrl(url);
}

void LauncherMainWindow::on_websiteButton_clicked()
{
    // Use default browser to open KeeperFX.net
    QUrl url("https://keeperfx.net");
    Helper::openUrl(url);

}


void LauncherMainWindow::on_checkForUpdatesButton_clicked()
{
    // Disable the update button for 5 seconds
    this->ui->checkForUpdatesButton->setEnabled(false);
    QTimer::singleShot(5000, this, [this]() {
        // Invoke so it runs on the main GUI thread
        QMetaObject::invokeMethod(this, [this]() {
            this->ui->checkForUpdatesButton->setEnabled(true);
        }, Qt::QueuedConnection);
    });

    // Check for updates
    checkForKfxUpdate(true, true);
}

