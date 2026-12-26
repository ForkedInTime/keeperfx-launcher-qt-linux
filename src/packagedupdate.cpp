#include "packagedupdate.h"

#include "helper.h"

#include <QDebug>
#include <QEventLoop>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>

namespace {

// Runs a short system tool and returns what it printed, or nothing if it could not
// start, did not finish within five seconds or failed. The environment is the
// cleaned one, as for every system tool the launcher starts.
std::optional<QString> runTool(const QString &program, const QStringList &arguments)
{
    const QString path = QStandardPaths::findExecutable(program);
    if (path.isEmpty()) {
        return std::nullopt;
    }
    QProcess process;
    process.setProcessEnvironment(Helper::cleanedEnvironment());
    process.start(path, arguments);
    if (!process.waitForFinished(5000)) {
        process.kill();
        process.waitForFinished(1000);
        return std::nullopt;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        return std::nullopt;
    }
    return QString::fromUtf8(process.readAllStandardOutput());
}

} // namespace

namespace PackagedUpdate {

std::optional<QString> installedVersion()
{
    const std::optional<QString> output = runTool(QStringLiteral("pacman"), {QStringLiteral("-Q"), enginePackage()});
    if (!output) {
        return std::nullopt;
    }
    return parsePacmanQuery(*output, enginePackage());
}

std::optional<QString> latestAurVersion()
{
    QUrl url(QStringLiteral("https://aur.archlinux.org/rpc/v5/info"));
    url.setQuery(QStringLiteral("arg[]=") + enginePackage());

    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "keeperfx-launcher-qt-linux");
    request.setTransferTimeout(15000);

    // Three tries with a short pause, as for the GitHub release check: one failed
    // reply must not read as "you are up to date".
    for (int attempt = 1; attempt <= 3; ++attempt) {
        QNetworkReply *reply = manager.get(request);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();

        const bool failed = (reply->error() != QNetworkReply::NoError);
        const QString why = reply->errorString();
        const QByteArray body = failed ? QByteArray() : reply->readAll();
        reply->deleteLater();

        if (!failed) {
            const std::optional<QString> version = parseAurInfo(body, enginePackage());
            if (version) {
                return version;
            }
        }
        qWarning() << "AUR version check attempt" << attempt << "of 3 failed:"
                   << (failed ? why : QStringLiteral("the reply named no version of ") + enginePackage());
        if (attempt < 3) {
            QThread::msleep(1000 * attempt);
        }
    }
    return std::nullopt;
}

std::optional<int> compareVersions(const QString &a, const QString &b)
{
    if (!isPackageVersion(a) || !isPackageVersion(b)) {
        return std::nullopt;
    }
    const std::optional<QString> output = runTool(QStringLiteral("vercmp"), {a, b});
    if (!output) {
        return std::nullopt;
    }
    return parseVercmp(*output);
}

QString findAurHelper()
{
    for (const QString &name : {QStringLiteral("yay"), QStringLiteral("paru")}) {
        const QString path = QStandardPaths::findExecutable(name);
        if (!path.isEmpty()) {
            return path;
        }
    }
    return QString();
}

std::optional<TerminalLaunch> findTerminal(const QStringList &command)
{
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QStringList order = terminalPreference(env.value(QStringLiteral("TERMINAL")),
                                                 env.value(QStringLiteral("XDG_CURRENT_DESKTOP")));
    for (const QString &name : order) {
        const QString path = QStandardPaths::findExecutable(name);
        if (path.isEmpty()) {
            continue;
        }
        const std::optional<QStringList> arguments = terminalArguments(name, command);
        if (arguments) {
            return TerminalLaunch{path, *arguments};
        }
    }
    return std::nullopt;
}

bool transactionRunning()
{
    return QFile::exists(QStringLiteral("/var/lib/pacman/db.lck"));
}

QString launcherWrapper()
{
    return QStandardPaths::findExecutable(QStringLiteral("keeperfx-tux-launcher"));
}

} // namespace PackagedUpdate
