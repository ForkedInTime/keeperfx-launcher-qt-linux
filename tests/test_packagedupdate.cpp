// Tests for the package-managed update (src/packagedupdate.h).
//
// What they exist for: an AUR install of KeeperFX was never told an update was out,
// because the launcher's own updater cannot replace files pacman owns. The launcher
// now asks pacman and the AUR for the two versions and runs the player's AUR helper
// in a terminal. These check the decisions -- reading the versions, which terminal,
// how it is told to run the command -- and run the two shell scripts for real.
//
// Build and run:
//   tests/run.sh
#include "../src/packagedupdate.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>

using namespace PackagedUpdate;

static int g_failures = 0;

static void expect(bool ok, const char *what)
{
	std::printf(ok ? "  ok   %s\n" : "  FAIL %s\n", what);
	if (!ok) ++g_failures;
}

// Runs a command (program first) with stdin closed and returns what it printed.
static QString run(const QStringList &command, int *exitCode = nullptr)
{
	QProcess p;
	p.setProcessChannelMode(QProcess::MergedChannels);
	p.setStandardInputFile(QProcess::nullDevice());
	p.start(command.first(), command.mid(1));
	p.waitForFinished(20000);
	if (exitCode) *exitCode = p.exitCode();
	return QString::fromUtf8(p.readAll());
}

static void writeScript(const QString &path, const QByteArray &body)
{
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly)) return;
	f.write("#!/bin/sh\n" + body);
	f.close();
	f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);

	std::printf("versions\n");
	expect(isPackageVersion("1.4.0.6331-1"), "1.4.0.6331-1 is a version");
	expect(isPackageVersion("1.4.0.6331-2"), "a rebuild's pkgrel is a version");
	expect(isPackageVersion("1:1.4.0.6331-1"), "an epoch is allowed");
	expect(!isPackageVersion("1.4.0.6331"), "no pkgrel: not a pacman version");
	expect(!isPackageVersion(""), "empty is not a version");
	expect(!isPackageVersion("<html>-1"), "markup is not a version");
	expect(!isPackageVersion("1.4 -1"), "whitespace is not a version");

	expect(parsePacmanQuery("keeperfx-tux 1.4.0.6109-1\n", "keeperfx-tux") == QString("1.4.0.6109-1"),
	       "pacman -Q: the installed version");
	expect(parsePacmanQuery("keeperfx-tux  1.4.0.6109-1  \n", "keeperfx-tux") == QString("1.4.0.6109-1"),
	       "pacman -Q: extra spaces");
	expect(!parsePacmanQuery("keeperfx-tux-data 1.4.0.6109-1\n", "keeperfx-tux"), "pacman -Q: another package is not it");
	expect(!parsePacmanQuery("error: package 'keeperfx-tux' was not found\n", "keeperfx-tux"), "pacman -Q: not installed");
	expect(!parsePacmanQuery("", "keeperfx-tux"), "pacman -Q: no output");

	const QByteArray aur = R"({"resultcount":1,"results":[{"Description":"x","ID":1,"Name":"keeperfx-tux","PackageBase":"keeperfx-tux","Version":"1.4.0.6331-1"}],"type":"multiinfo","version":5})";
	expect(parseAurInfo(aur, "keeperfx-tux") == QString("1.4.0.6331-1"), "AUR: the offered version");
	expect(!parseAurInfo(R"({"error":"Incorrect request type specified.","resultcount":0,"results":[],"type":"error","version":5})", "keeperfx-tux"),
	       "AUR: an error reply has no version");
	expect(!parseAurInfo(R"({"resultcount":0,"results":[],"type":"multiinfo","version":5})", "keeperfx-tux"),
	       "AUR: no such package");
	expect(!parseAurInfo(R"({"resultcount":1,"results":[{"Name":"keeperfx-tux-data","Version":"1.4.0.6331-1"}],"type":"multiinfo","version":5})", "keeperfx-tux"),
	       "AUR: another package's version is not it");
	expect(!parseAurInfo(R"json({"resultcount":1,"results":[{"Name":"keeperfx-tux","Version":"$(reboot)"}],"type":"multiinfo","version":5})json", "keeperfx-tux"),
	       "AUR: a version that is no version is refused");
	expect(!parseAurInfo("<html>502 Bad Gateway</html>", "keeperfx-tux"), "AUR: an error page has no version");

	expect(parseVercmp("-1\n") == -1, "vercmp: older");
	expect(parseVercmp("0\n") == 0, "vercmp: the same");
	expect(parseVercmp("1\n") == 1, "vercmp: newer");
	expect(!parseVercmp(""), "vercmp: no output is no answer");

	std::printf("terminals\n");
	const QStringList cmd{"/bin/sh", "-c", "x"};
	expect(terminalArguments("kitty", cmd) == cmd, "kitty runs the command as given");
	expect(terminalArguments("foot", cmd) == cmd, "foot runs the command as given");
	expect(terminalArguments("xdg-terminal-exec", cmd) == cmd, "xdg-terminal-exec runs the command as given");
	expect(terminalArguments("konsole", cmd) == QStringList({"-e"}) + cmd, "konsole -e");
	expect(terminalArguments("alacritty", cmd) == QStringList({"-e"}) + cmd, "alacritty -e");
	expect(terminalArguments("xterm", cmd) == QStringList({"-e"}) + cmd, "xterm -e");
	expect(terminalArguments("gnome-terminal", cmd) == QStringList({"--"}) + cmd, "gnome-terminal --");
	expect(terminalArguments("kgx", cmd) == QStringList({"--"}) + cmd, "kgx --");
	expect(terminalArguments("xfce4-terminal", cmd) == QStringList({"-x"}) + cmd, "xfce4-terminal -x");
	expect(terminalArguments("wezterm", cmd) == QStringList({"start", "--"}) + cmd, "wezterm start --");
	expect(terminalArguments("ptyxis", cmd) == QStringList({"--"}) + cmd, "ptyxis --");
	expect(!terminalArguments("tilix", cmd), "an unchecked terminal is not guessed at");
	expect(!terminalArguments("", cmd), "no name, no terminal");

	QStringList order = terminalPreference("kitty", "GNOME");
	expect(order.value(0) == "kitty" && order.value(1) == "xdg-terminal-exec" && order.value(2) == "kgx"
	       && order.value(3) == "ptyxis" && order.value(4) == "gnome-terminal",
	       "$TERMINAL first, then the desktop's way, then GNOME's own");
	expect(order.count("kitty") == 1 && order.count("kgx") == 1, "each terminal tried once");
	expect(terminalPreference("/usr/bin/foot", "").value(0) == "foot", "$TERMINAL may be a path");
	expect(terminalPreference("kitty -1", "").value(0) == "xdg-terminal-exec", "$TERMINAL with options is not guessed at");
	expect(terminalPreference("tilix", "").value(0) == "xdg-terminal-exec", "an unknown $TERMINAL is skipped");
	expect(terminalPreference("", "KDE").value(1) == "konsole", "KDE: konsole after xdg-terminal-exec");
	expect(terminalPreference("", "ubuntu:GNOME").value(1) == "kgx", "a desktop list such as ubuntu:GNOME");
	expect(terminalPreference("", "XFCE").value(1) == "xfce4-terminal", "Xfce: its terminal");
	expect(terminalPreference("", "").last() == "xterm", "xterm last");

	std::printf("the terminal's script\n");
	QTemporaryDir tmp;
	const QString helperOk = tmp.path() + "/yay";
	writeScript(helperOk, "printf 'helper:%s\\n' \"$*\"\nexit 0\n");
	const QString helperFail = tmp.path() + "/paru";
	writeScript(helperFail, "printf 'helper:%s\\n' \"$*\"\nexit 3\n");
	const QString marker = tmp.path() + "/ran";
	const QString hostile = QString("Fin $(touch %1) `touch %1` \"'%2").arg(marker, "%s");

	QString out = run(upgradeCommand(helperOk, hostile, "Stopped:", "Press Enter."));
	expect(out.contains("helper:-Syu"), "the helper runs a full upgrade, -Syu");
	expect(out.contains(hostile), "the finished text is printed as given");
	expect(!QFile::exists(marker), "a text with $( ) and backquotes runs nothing");
	expect(out.trimmed().endsWith("Press Enter."), "it ends waiting for Enter");
	expect(!out.contains("Stopped:"), "a successful run does not say it stopped");

	out = run(upgradeCommand(helperFail, "Finished.", "Stopped:", "Press Enter."));
	expect(out.contains("Stopped: 3"), "a failed run gives the helper's exit code");
	expect(!out.contains("Finished."), "a failed run does not say it finished");

	std::printf("the restart\n");
	// The stand-in for the old launcher is started detached, so that something other
	// than this test reaps it when it exits, as the desktop reaps a real launcher: a
	// child of ours would stay a zombie, which kill -0 still finds.
	qint64 sleeperPid = 0;
	QProcess::startDetached("/bin/sleep", {"1"}, QString(), &sleeperPid);
	QElapsedTimer clock;
	clock.start();
	out = run(restartCommand(sleeperPid, "/bin/echo", {"--one", "two words"}));
	const qint64 waited = clock.elapsed();
	expect(out.trimmed() == "--one two words", "the wrapper gets the launcher's arguments");
	expect(waited >= 700, "it waits for the old launcher to exit");

	clock.restart();
	out = run(restartCommand(999999999, "/bin/echo", {"go"}));
	expect(out.trimmed() == "go" && clock.elapsed() < 2000, "a launcher already gone: starts at once");

	std::printf(g_failures ? "\n%d FAILED\n" : "\nall passed\n", g_failures);
	return g_failures ? 1 : 0;
}
