#pragma once

// Updating a copy of KeeperFX that a package manager installed: the AUR package.
//
// The launcher's own updater cannot touch such a copy -- pacman owns the engine and
// the data trees (see Helper::isPackageManagedInstall) -- so for years the launcher
// only told AUR players to run 'yay -Syu' themselves, and never said whether there
// was anything to update. Other players are told "1.4.0.N is available" and can
// update with one click. This brings the AUR copy level with them: the version
// pacman has installed is compared with the version the AUR offers, and the update
// runs the player's AUR helper in a terminal window, where they type their own
// password. The launcher never runs anything as root itself.
//
// This file is the part that decides; packagedupdate.cpp is the part that asks
// pacman, the AUR and the terminal. Kept apart so the decisions can be tested
// without any of them (tests/test_packagedupdate.cpp).

#include <QByteArray>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <optional>

namespace PackagedUpdate {

// The engine package. The data and launcher packages always move with it (the
// engine depends on both at >= its own version), and it is the one installed last,
// so its version is the one that says an update has finished.
inline QString enginePackage()
{
    return QStringLiteral("keeperfx-tux");
}

// A pacman version, "[epoch:]pkgver-pkgrel". It is shown to the player and handed to
// vercmp, so anything else -- an error page, a half-read reply -- is not a version.
inline bool isPackageVersion(const QString &version)
{
    static const QRegularExpression shape(QStringLiteral("^([0-9]+:)?[0-9A-Za-z._+~]+-[0-9]+(\\.[0-9]+)?$"));
    return shape.match(version).hasMatch();
}

// `pacman -Q keeperfx-tux` prints "keeperfx-tux 1.4.0.6109-1".
inline std::optional<QString> parsePacmanQuery(const QString &output, const QString &package)
{
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QStringList fields = line.simplified().split(QLatin1Char(' '));
        if (fields.size() == 2 && fields[0] == package && isPackageVersion(fields[1])) {
            return fields[1];
        }
    }
    return std::nullopt;
}

// The AUR's RPC, https://aur.archlinux.org/rpc/v5/info?arg[]=keeperfx-tux, answers
// {"resultcount":1,"results":[{"Name":"keeperfx-tux","Version":"1.4.0.6331-1",...}],
//  "type":"multiinfo","version":5}
// and {"type":"error","error":"..."} when it cannot.
inline std::optional<QString> parseAurInfo(const QByteArray &json, const QString &package)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject()) {
        return std::nullopt;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("type")).toString() != QStringLiteral("multiinfo")) {
        return std::nullopt;
    }
    const QJsonArray results = root.value(QStringLiteral("results")).toArray();
    for (const QJsonValue &value : results) {
        const QJsonObject result = value.toObject();
        if (result.value(QStringLiteral("Name")).toString() != package) {
            continue;
        }
        const QString version = result.value(QStringLiteral("Version")).toString();
        if (isPackageVersion(version)) {
            return version;
        }
    }
    return std::nullopt;
}

// `vercmp A B` prints a negative number, 0 or a positive number as A is older than,
// the same as or newer than B -- pacman's own ordering, so "1.4.0.6331-2" (a rebuild
// for a new Arch library) counts as newer than "1.4.0.6331-1", as it must.
inline std::optional<int> parseVercmp(const QString &output)
{
    bool ok = false;
    const int result = output.trimmed().toInt(&ok);
    if (!ok) {
        return std::nullopt;
    }
    return result;
}

// What the terminal window runs: the AUR helper's full upgrade, then its outcome and
// a prompt, because most terminals close the moment their command ends and the
// player would never see an error. A full upgrade rather than just these three
// packages: building against a system that is not up to date is the partial
// upgrade Arch warns about, and 'yay -Syu' is what the pages have always told AUR
// players to run. The texts are passed as arguments, never spliced into the
// script, so a translation can contain any character.
inline QStringList upgradeCommand(const QString &helper, const QString &finished,
                                  const QString &stopped, const QString &pressEnter)
{
    static const QString script = QStringLiteral(
        "\"$1\" -Syu\n"
        "rc=$?\n"
        "echo\n"
        "if [ \"$rc\" -eq 0 ]; then printf '%s\\n' \"$2\"; else printf '%s %s\\n' \"$3\" \"$rc\"; fi\n"
        "printf '%s' \"$4\"\n"
        "read -r _ || true\n");
    return {QStringLiteral("/bin/sh"), QStringLiteral("-c"), script, QStringLiteral("keeperfx-update"),
            helper, finished, stopped, pressEnter};
}

// How each terminal is told to run a command: only the conventions read from each
// one's --help (2026-12-25; ptyxis 50.1's from Arch's package). An unknown terminal
// is not guessed at.
inline std::optional<QStringList> terminalArguments(const QString &terminal, const QStringList &command)
{
    if (terminal == QStringLiteral("xdg-terminal-exec") || terminal == QStringLiteral("kitty")
        || terminal == QStringLiteral("foot")) {
        return command;
    }
    if (terminal == QStringLiteral("konsole") || terminal == QStringLiteral("alacritty")
        || terminal == QStringLiteral("ghostty") || terminal == QStringLiteral("xterm")) {
        return QStringList{QStringLiteral("-e")} + command;
    }
    if (terminal == QStringLiteral("gnome-terminal") || terminal == QStringLiteral("kgx")
        || terminal == QStringLiteral("ptyxis")) {
        return QStringList{QStringLiteral("--")} + command;
    }
    if (terminal == QStringLiteral("xfce4-terminal")) {
        return QStringList{QStringLiteral("-x")} + command;
    }
    if (terminal == QStringLiteral("wezterm")) {
        return QStringList{QStringLiteral("start"), QStringLiteral("--")} + command;
    }
    return std::nullopt;
}

// Which terminals to try, best first: the one the player named in $TERMINAL, the
// desktop's own way of choosing (xdg-terminal-exec), the terminal of the desktop
// they are on (XDG_CURRENT_DESKTOP is a list such as "ubuntu:GNOME"), then any.
inline QStringList terminalPreference(const QString &terminalVariable, const QString &desktopVariable)
{
    QStringList order;
    const QString named = QFileInfo(terminalVariable.trimmed()).fileName();
    if (terminalArguments(named, {}).has_value()) {
        order << named;
    }
    order << QStringLiteral("xdg-terminal-exec");

    const QStringList desktops = desktopVariable.toUpper().split(QLatin1Char(':'), Qt::SkipEmptyParts);
    if (desktops.contains(QStringLiteral("KDE"))) {
        order << QStringLiteral("konsole");
    }
    if (desktops.contains(QStringLiteral("GNOME"))) {
        order << QStringLiteral("kgx") << QStringLiteral("ptyxis") << QStringLiteral("gnome-terminal");
    }
    if (desktops.contains(QStringLiteral("XFCE"))) {
        order << QStringLiteral("xfce4-terminal");
    }

    order << QStringLiteral("konsole") << QStringLiteral("kgx") << QStringLiteral("ptyxis")
          << QStringLiteral("gnome-terminal")
          << QStringLiteral("xfce4-terminal") << QStringLiteral("kitty") << QStringLiteral("alacritty")
          << QStringLiteral("foot") << QStringLiteral("wezterm") << QStringLiteral("ghostty")
          << QStringLiteral("xterm");
    order.removeDuplicates();
    return order;
}

// Starting the upgraded launcher: wait for this one to exit, because its
// single-instance lock goes with it and the new one would otherwise find it still
// held, then run the package's launcher wrapper, which refreshes the game directory
// from the upgraded package (version.txt, the launcher copy) before it starts the
// launcher. The wait gives up after 30 seconds rather than hanging on.
inline QStringList restartCommand(qint64 pid, const QString &wrapper, const QStringList &arguments)
{
    static const QString script = QStringLiteral(
        "pid=$1; shift\n"
        "i=0\n"
        "while kill -0 \"$pid\" 2>/dev/null && [ \"$i\" -lt 150 ]; do sleep 0.2; i=$((i + 1)); done\n"
        "exec \"$@\"\n");
    QStringList command{QStringLiteral("/bin/sh"), QStringLiteral("-c"), script,
                        QStringLiteral("keeperfx-restart"), QString::number(pid), wrapper};
    command += arguments;
    return command;
}

// --- Defined in packagedupdate.cpp: the parts that ask the system. ---------------

struct TerminalLaunch
{
    QString program;
    QStringList arguments;
};

// What pacman has installed of the engine package, or nothing when this is not an
// install pacman knows about (another distribution's package, a hand-made layout).
std::optional<QString> installedVersion();

// What the AUR offers. Asked of the AUR itself, not of the GitHub release: the AUR
// recipe is published an hour or so after the release, and until then 'yay -Syu'
// would find nothing to do.
std::optional<QString> latestAurVersion();

// pacman's ordering of two versions (see parseVercmp), or nothing without vercmp.
std::optional<int> compareVersions(const QString &a, const QString &b);

// yay or paru, with its full path, or empty.
QString findAurHelper();

// The first terminal of terminalPreference() that is installed, set up to run
// command, or nothing.
std::optional<TerminalLaunch> findTerminal(const QStringList &command);

// True while pacman is in the middle of a transaction (its database lock exists).
bool transactionRunning();

// The package's launcher wrapper, keeperfx-tux-launcher, with its full path, or empty.
QString launcherWrapper();

} // namespace PackagedUpdate
