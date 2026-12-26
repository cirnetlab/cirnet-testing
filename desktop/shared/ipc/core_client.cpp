#include "core_client.h"
#include "dashboard_process.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <utility>

namespace {
constexpr qsizetype responseLimit = 2 * 1024 * 1024;
constexpr qsizetype diagnosticLimit = 16 * 1024;

bool localAbsolute(const QString &path)
{
    const auto normalized = QDir::fromNativeSeparators(path);
    return QDir::isAbsolutePath(normalized) && !normalized.startsWith("//")
        && !normalized.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f]")));
}
}

CoreClient::CoreClient(QObject *parent, int timeoutMs) : QObject(parent), timeoutMs_(timeoutMs)
{
}

void CoreClient::cancel()
{
    if (auto *process = std::exchange(process_, nullptr)) {
        process->disconnect(this);
        process->cancel();
        process->deleteLater();
    }
}

void CoreClient::setLoading(DashboardLoad loading)
{
    if (process_) process_->setLoading(loading);
}

void CoreClient::fail(QString message)
{
    cancel();
    emit completed({}, message);
}

void CoreClient::request(const DashboardConnection &connection, const QString &query, const QString &record,
                         DashboardLoad loading, bool reuseWorkingPlans)
{
    cancel();
    const auto repository = QDir::toNativeSeparators(QDir::cleanPath(connection.repository));
    const auto applicationRoot = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("..");
    const auto bridgeRoot = connection.installed ? applicationRoot : repository;
    const auto script = QDir(bridgeRoot).absoluteFilePath(QStringLiteral("desktop/read-core.ps1"));
    static const QRegularExpression revisionPattern(QStringLiteral("\\A[a-f0-9]{40}\\z"));
    if (!localAbsolute(connection.repository) || !localAbsolute(connection.shell)
        || !localAbsolute(connection.engine)
        || (!connection.profile.isEmpty() && !localAbsolute(connection.profile))
        || !revisionPattern.match(connection.revision).hasMatch()) {
        fail(tr("Set trusted local tool paths, the CIRNET Testing checkout and an exact source revision in Settings."));
        return;
    }

    QStringList arguments{"-NoLogo", "-NoProfile", "-NonInteractive", "-File", script,
                          "-Query", query, "-Repository", repository, "-Revision", connection.revision,
                          "-Engine", connection.engine};
    if (!connection.profile.isEmpty())
        arguments << "-Profile" << connection.profile;
    if (!record.isEmpty())
        arguments << "-Record" << record;
    if (connection.fixture)
        arguments << "-FixtureMode";
    if (reuseWorkingPlans)
        arguments << "-SkipWorkingPlans";

    DashboardCommand command;
    command.program = connection.shell;
    command.arguments = arguments;
    command.directory = repository;
    command.preflight = [connection, script, applicationRoot,
                         manifestMissing = tr("The installed Dashboard manifest is unavailable."),
                         toolMissing = tr("Set trusted local tool paths, the CIRNET Testing checkout and an exact source revision in Settings.")] {
        if (connection.installed && !QFileInfo(QDir(applicationRoot).filePath("operational.json")).isFile())
            return manifestMissing;
        return QFileInfo(script).isFile() && QFileInfo(connection.shell).isExecutable() ? QString{} : toolMissing;
    };
    command.timeoutMs = timeoutMs_;
    command.outputLimit = responseLimit;
    command.diagnosticLimit = diagnosticLimit;
    command.parseJson = true;
    command.loading = loading;
    command.readKey = QJsonDocument(QJsonArray::fromStringList(QStringList{command.program} + arguments))
        .toJson(QJsonDocument::Compact);
    auto *process = new DashboardProcess(std::move(command), this);
    process_ = process;
    connect(process, &DashboardProcess::completed, this,
            [this, process, connection, repository, query, record](const DashboardCommandResult &result) {
        if (process_ != process) return;
        using Failure = DashboardCommandResult::Failure;
        if (result.failure == Failure::Preflight || result.failure == Failure::Busy) {
            fail(result.detail.isEmpty() ? tr("The workspace request queue is full.") : result.detail);
            return;
        }
        if (result.failure == Failure::FailedToStart) {
            fail(tr("The configured PowerShell could not start."));
            return;
        }
        if (result.failure == Failure::TimedOut) {
            fail(tr("The requested data timed out."));
            return;
        }
        if (result.failure == Failure::OutputLimit) {
            fail(tr("The backend response exceeds the display limit."));
            return;
        }
        if (result.failure != Failure::None || result.exitCode != 0) {
            fail(tr("The backend process failed (exit %1).").arg(result.exitCode));
            return;
        }
        const auto &response = result.json;
        if (response.value("schemaVersion").toInt(-1) != 1 || !response.value("sections").isArray()
            || response.value("repository").toString() != repository
            || response.value("revision").toString() != connection.revision
            || response.value("query").toString() != query || response.value("record").toString() != record
            || response.value("mode").toString() != (connection.fixture ? "fixture" : "actual")
            || response.value("observedUtc").toString().isEmpty()) {
            fail(tr("The backend returned malformed, unsupported or mismatched data."));
            return;
        }
        for (const auto &entry : response.value("sections").toArray()) {
            const auto section = entry.toObject();
            const auto statusText = section.value("status").toString();
            if (section.value("id").toString().isEmpty()
                || !QStringList{"PASS", "FAIL", "BLOCKED", "NOT_RUN"}.contains(statusText)) {
                fail(tr("The backend returned an invalid data section."));
                return;
            }
        }
        cancel();
        emit completed(response, {});
    });
}
