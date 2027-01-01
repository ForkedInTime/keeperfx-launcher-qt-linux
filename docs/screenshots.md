# Screenshots

<sub>[← Back to the README](../README.md)</sub>

Every screen of the launcher as of **1.4.0.6332** (December 2026). These pictures are replaced whenever the
launcher changes. Only the buttons that leave the launcher are not shown: **Workshop** (opens the
keeperfx.net workshop in your browser), the log file, folder, website and Discord icons, and **Open config
file**.

- [Main window](#main-window)
- [Workshop browser](#workshop-browser) — browse & install, installed add-ons
- [Mod Manager](#mod-manager)
- [Settings](#settings) — Game, Graphics, Sound, Input, Multiplayer, Launcher, API, About
- [Play menu](#play-menu) — direct connect, logs, music
- [Update check](#update-check)
- [Map editor](#map-editor)

## Main window

The latest workshop items, the Tux Edition release news beside the KeeperFX team's, and everything else one
click away: Settings, Mods, the Workshop browser and the map editor.

![The main window: latest workshop items, latest news, and the buttons on the right](img/launcher-1.4.0.6332.png)

## Workshop browser

The whole [keeperfx.net](https://keeperfx.net) workshop inside the launcher: filter by category, sort by
rating, downloads or newest, search by name, and install with one click. What you already have is marked.

![Workshop — browse & install: maps sorted by rating, with Details and Install buttons](img/launcher-1.4.0.6332-workshop.png)

The **Installed** tab lists what you actually have, KeeperFX's own content and your Workshop or other
add-ons alike, and uninstalls reversibly.

![Workshop — Installed: installed campaigns, each marked KeeperFX stock or Workshop/user, with Uninstall](img/screens/workshop-installed-6332.png)

## Mod Manager

Mods load from top to bottom; switch each one on or off, and **Install…** takes a `.7z`, `.zip` or `.rar`
from anywhere.

![Mod Manager: three mods with thumbnails and Enabled switches, and an Install button](img/screens/mods-6332.png)

## Settings

Every setting of the game and the launcher, on eight tabs. A control is greyed out when the installed
engine is too old for it. **Restore Defaults** returns the settings to their defaults, and **Save** writes
the changes.

### Game

Language, the intro and splash screens, cheats, censorship, screenshot format, delta time, freezing the game
when its window is not focused, packet saves, switching flee and imprison on by themselves, the maximum zoom
distance, replays (size limit and how many to keep per campaign, free play and multiplayer), exiting on a Lua
error, turns per second, and launch options.

![Settings, Game tab](img/screens/settings-game-6332.png)

### Graphics

Resolution and window mode for each of the three in-game views, the menu, movies and failsafe; display
monitor, the frame-rate cap or working it out by itself, movie scaling, the renderer (OpenGL, or software),
VSync and **Variable refresh** (Auto, On or Off) under it, creature flower, hand and selection sizes, blink and flash rates, the map fade and the viewport mode.

![Settings, Graphics tab](img/screens/settings-graphics-6332.png)

### Sound

Sound on or off, CD music instead of your own files, pausing music with the game, muting when the window
is not focused, and how often and how loud the atmospheric sounds are.

![Settings, Sound tab](img/screens/settings-sound-6332.png)

### Input

Raw mouse input and sensitivity, relative mouse mode, when the cursor is released from the window or held
while possessing a creature, edge panning, zooming and rotating around the cursor, and how the tag mode works.

![Settings, Input tab](img/screens/settings-input-6332.png)

### Multiplayer

Matchmaking on or off, the matchmaking server (this edition's own lobby, `lobby.keeperfx-tux.workers.dev`,
unless you set another), and the port for multiplayer games.

![Settings, Multiplayer tab](img/screens/settings-multiplayer-6332.png)

### Launcher

The launcher's language, website integration, crash reports (a report opens an issue on this edition's
tracker for you to send; the launcher itself sends nothing), opening on the same screen as the game,
the folder name in the window title, the **release channel** (stable or alpha), update checks, how often they run, and
automatic updates, backing up saves before an update, the Play button's
colour, the launcher's size, and removing files a new version no longer needs.

![Settings, Launcher tab](img/screens/settings-launcher-6332.png)

**Show launcher command line options** lists every option the launcher accepts when started from a
terminal:

![The launcher's command line options](img/screens/command-line-options-6332.png)

### API

The game's local API, for tools that talk to a running game, and its port.

![Settings, API tab](img/screens/settings-api-6332.png)

### About

The versions of the game, the launcher and its libraries, where to report a problem with this edition, the
KeeperFX contributors and translators, and this edition's contributors.

![Settings, About tab: versions, libraries and the KeeperFX contributors](img/screens/settings-about-6332.png)

## Play menu

The arrow beside **Play**: connect to a multiplayer game directly, watch one of your replays, start without
mods, read the logs, or fetch the soundtrack.

![The Play menu: Direct connect (MP), Replays…, Start without mods, View logs, Download music](img/screens/play-menu-6332.png)

**Direct connect (MP)** joins an open multiplayer lobby by the host's IP address and port:

![Direct Connect: IP address and port, Cancel and Connect](img/screens/direct-connect-6332.png)

**View logs** shows the launcher's log and the game's on two tabs, following live, with Copy, Open folder
and Refresh:

![The log viewer: Launcher and Game tabs, the launcher log, Copy, Open folder, Refresh and Close](img/screens/log-viewer-6332.png)

**Download music** fetches the soundtrack when your copy of the game came without it:

![Download Music Files: why the music is missing, Cancel and Download](img/screens/download-music-6332.png)

**Replays…** lists your replays, newest first: **Start** plays one, and **Copy to Clipboard** copies the
file to share it. **Start without mods** starts the game with every mod switched off.

## Update check

The clock button checks for a new release on your channel straight away (the launcher also checks on its
own, as set on the Launcher tab). On an AUR install it asks the AUR instead, and when there is a newer
version its update button opens a terminal running `yay -Syu` (or `paru -Syu`), where you type your own
password:

![No updates at this time — you're on the latest version](img/screens/update-check-6332.png)

## Map editor

**Map Editor** installs [Unearth](https://github.com/rainlizard/Unearth), the community's map editor, the first
time, and starts it after that.

![Download Map Editor: the launcher offers to download and install Unearth](img/screens/map-editor-6332.png)
