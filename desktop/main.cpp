#include "dashboard.h"
#include "dashboard_preferences.h"
#include "dashboard_typography.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSettings>
#include <QStandardPaths>

namespace {
QString applyStorageConfiguration(const QString &shell, const QString &script, const QStringList &arguments)
{
    DashboardCommand command;
    command.program = shell;
    command.arguments = QStringList{"-NoProfile", "-NonInteractive", "-File", script} + arguments;
    command.timeoutMs = 180000;
    command.parseJson = true;
    command.mutationKey = "storage";
    QEventLoop waiting;
    DashboardProcess process(std::move(command), &waiting);
    DashboardCommandResult reply;
    QObject::connect(&process, &DashboardProcess::completed, &waiting, [&](const auto &result) {
        reply = result;
        waiting.quit();
    });
    waiting.exec();
    if (reply.failure == DashboardCommandResult::Failure::TimedOut)
        return "Storage configuration did not finish. Review the effective root before retrying.";
    if (reply.exitCode == 0 && reply.json.value("status") == "PASS") return {};
    return reply.json.value("reason").toString("Storage configuration could not be saved.");
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    installDashboardStyle();
    QCoreApplication::setOrganizationName("CIRNETLAB");
    QCoreApplication::setApplicationName("CIRNET Dashboard");

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption repository("repository", "Trusted CIRNET Testing checkout", "path");
    const QCommandLineOption revision("revision", "Exact CIRNET Testing source commit", "sha");
    const QCommandLineOption engine("engine", "Trusted cirnet-task executable", "path");
    const QCommandLineOption shell("pwsh", "Trusted PowerShell 7.2+ executable", "path");
    const QCommandLineOption profile("profile", "Local read-only evidence and binding profile", "path");
    const QCommandLineOption settings("settings", "Use an isolated INI instead of shared Dashboard preferences", "path");
    const QCommandLineOption legacySettings("legacy-settings", "Look for preferences in a previous Dashboard INI", "path");
    const QCommandLineOption fixture("fixture", "Use the explicitly selected isolated fixture");
    const QCommandLineOption installed("installed", "Use the managed application bridge");
    const QCommandLineOption isolatedAuthoring("isolated-authoring", "Allow staged authoring in an explicitly selected originless Git workspace");
    const QCommandLineOption verificationStorage("verification-storage", "Local independent verification evidence directory", "path");
    parser.addOptions({repository, revision, engine, shell, profile, settings, legacySettings, fixture, installed, isolatedAuthoring,
                       verificationStorage});
    parser.process(app);

    const auto installedRoot = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/..");
    const auto sourceRoot = QDir::cleanPath(QStringLiteral(CIRNET_DASHBOARD_SOURCE));
    const bool managed = parser.isSet(installed) || QFileInfo(QDir(installedRoot).filePath("operational.json")).isFile();
    const auto script = QDir(managed ? installedRoot : sourceRoot).filePath("scripts/continuity/storage.ps1");
    const auto scope = parser.isSet(repository) ? parser.value(repository) : sourceRoot;
    const auto pwsh = parser.isSet(shell) ? parser.value(shell) : QStandardPaths::findExecutable("pwsh");
    const bool isolated = parser.isSet(settings) || parser.isSet(fixture);
    auto legacy = parser.value(legacySettings);
    if (legacy.isEmpty() && managed)
        legacy = QDir::cleanPath(installedRoot + "/../data/dashboard.ini");

    QString previousResult;
    for (;;) {
        QStringList pendingConfiguration;
        {
            DashboardPreferences preferences;
            if (isolated) {
                preferences.useIsolated(parser.value(settings));
            } else {
                QProgressDialog opening(Dashboard::tr("Opening Dashboard settings…"), {}, 0, 0);
                opening.setCancelButton(nullptr);
                opening.setWindowFlag(Qt::WindowCloseButtonHint, false);
                opening.setMinimumDuration(350);
                opening.setAutoReset(false);
                opening.setValue(0);
                app.setQuitOnLastWindowClosed(false);
                const bool opened = preferences.open(pwsh, script, scope, legacy,
                [](const QStringList &sources) {
                    bool accepted = false;
                    const auto choice = QInputDialog::getItem(nullptr, "Import Dashboard settings",
                        "Legacy settings differ. Choose the source to use for conflicting values.",
                        sources, 0, false, &accepted);
                    return accepted ? choice : QString{};
                },
                [](const QString &path) {
                    return QMessageBox::question(nullptr, "Repair Dashboard settings",
                        "The Dashboard INI is invalid. Preserve a backup and initialize settings again?\n"
                            + QDir::toNativeSeparators(path), QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                        == QMessageBox::Yes;
                });
                opening.reset();
                app.setQuitOnLastWindowClosed(true);
                if (!opened) preferences.useIsolated();
            }
            const auto value = [&](const QCommandLineOption &option) {
                return parser.isSet(option) ? parser.value(option) : preferences.workspace().value(option.names().first()).toString();
            };
            DashboardConnection configuration{value(repository), value(revision), value(engine), value(shell),
                                               value(profile), parser.isSet(fixture), managed, parser.isSet(isolatedAuthoring),
                                               parser.isSet(verificationStorage) ? parser.value(verificationStorage)
                                                                                : preferences.verificationStorage(), preferences.storageRoot()};
            Dashboard window(configuration, preferences.global(), nullptr, &preferences.workspace());
            if (!isolated) {
                window.setStorageConfigurationHandler(script, [&](const QStringList &arguments) {
                    if (!preferences.sync() || !window.close()) return false;
                    pendingConfiguration = arguments;
                    return true;
                });
            }
            window.show();
            const auto issues = QStringList{previousResult, preferences.notice()};
            auto notice = QStringList{};
            for (const auto &issue : issues) if (!issue.isEmpty()) notice << issue;
            if (!isolated && &preferences.global() == &preferences.workspace())
                notice << "Changes in this session are temporary. Reopen Dashboard to retry persistent settings.";
            window.showSettingsWarning(notice.join('\n'));
            const int result = app.exec();
            if (pendingConfiguration.isEmpty()) return result;
            if (!preferences.sync()) {
                previousResult = "Dashboard settings could not be saved. The Storage root was kept.";
                continue;
            }
        }
        previousResult = applyStorageConfiguration(pwsh, script, pendingConfiguration);
    }
}
