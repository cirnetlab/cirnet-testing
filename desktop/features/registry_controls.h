#pragma once
#include "dashboard_registry.h"
#include "dashboard_tools.h"
#include "dashboard_columns.h"
#include "dashboard_icons.h"
#include "dashboard_revision_picker.h"
#include "dashboard_table_rows.h"
#include "dashboard_typography.h"
#include "dashboard_process.h"
#include "dashboard_status.h"
#include "dashboard_workflow.h"

#include <QAbstractTableModel>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QHash>
#include <QItemSelectionModel>
#include <QSet>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QSaveFile>
#include <QScrollBar>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <filesystem>
#include <functional>
#include <optional>
#include <utility>

namespace {

#if defined(Q_OS_WIN)
constexpr Qt::CaseSensitivity pathCase = Qt::CaseInsensitive;
constexpr auto suffix = ".exe";
#else
constexpr Qt::CaseSensitivity pathCase = Qt::CaseSensitive;
constexpr auto suffix = "";
#endif

inline QString trText(bool vietnamese, const char *en, const char *vi)
{
    return QString::fromUtf8(vietnamese ? vi : en);
}

inline bool localPath(const QString &path)
{
    const QString normalized = QDir::fromNativeSeparators(path);
    static const QRegularExpression invalid("[\\x00-\\x1f]");
    return QDir::isAbsolutePath(normalized) && !normalized.startsWith("//") && !normalized.contains(invalid);
}

inline bool samePath(const QString &left, const QString &right)
{
    return QDir::fromNativeSeparators(left).compare(QDir::fromNativeSeparators(right), pathCase) == 0;
}

inline bool within(const QString &root, const QString &path)
{
    const auto prefix = root.endsWith('/') ? root : root + '/';
    return !root.isEmpty() && (samePath(root, path) || QDir::fromNativeSeparators(path).startsWith(prefix, pathCase));
}

inline QString localDirectory(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return localPath(path) && localPath(canonical) && info.isDir() ? canonical : QString{};
}

inline bool gitMarker(const QString &path)
{
    return QFileInfo::exists(QDir(path).filePath(".git"));
}

inline bool confirmedAbsent(const QString &path)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(QFileInfo(path).filesystemFilePath(), error);
    return status.type() == std::filesystem::file_type::not_found &&
        (!error || error == std::errc::no_such_file_or_directory);
}

inline QString installed(const QString &tool)
{
    const QString filename = tool + suffix;
    for (const QString &entry : qEnvironmentVariable("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
        if (!localPath(entry))
            continue;
        const QFileInfo info(QDir(entry).filePath(filename));
        const QString canonical = info.canonicalFilePath();
        if (info.isFile() && info.isExecutable() && localPath(canonical))
            return canonical;
    }
    return {};
}

inline QString localExecutable(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return localPath(path) && localPath(canonical) && info.isFile() && info.isExecutable() ? canonical : QString{};
}

inline bool exactRevision(const QString &value)
{
    static const QRegularExpression exact("\\A[a-f0-9]{40}\\z");
    return exact.match(value).hasMatch();
}

inline QJsonObject readObject(const QString &path, qint64 limit = 65536)
{
    QFile input(path);
    if (!localPath(path) || !input.open(QIODevice::ReadOnly) || input.size() > limit)
        return {};
    return QJsonDocument::fromJson(input.read(limit + 1)).object();
}

inline QString toolchainsClient()
{
    auto executable = qEnvironmentVariable("CIRNET_TOOLCHAINS_EXE");
    auto expected = qEnvironmentVariable("CIRNET_TOOLCHAINS_SHA256");
    if (executable.isEmpty()) {
        auto root = qEnvironmentVariable("CIRNET_TOOLCHAINS_ROOT");
        if (root.isEmpty()) {
            const auto appData = qEnvironmentVariable("LOCALAPPDATA");
            if (appData.isEmpty()) return {};
            root = QDir(appData).filePath("CIRNETLAB/Toolchains");
        }
        const auto selection = readObject(QDir(root).filePath("client.json"));
        expected = selection.value("sha256").toString();
        static const QRegularExpression digest(QStringLiteral("\\A[a-f0-9]{64}\\z"));
        if (selection.value("schema").toInt() != 1 || !digest.match(expected).hasMatch()) return {};
        executable = QDir(root).filePath("clients/" + expected + "/cirnet-toolchains" + suffix);
    }
    executable = localExecutable(executable);
    if (executable.isEmpty() || expected.isEmpty()) return executable;
    QFile file(executable);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return file.open(QIODevice::ReadOnly) && hash.addData(&file) && hash.result().toHex() == expected.toLatin1()
        ? executable : QString{};
}

inline QLabel *note(const char *name)
{
    auto *result = new QLabel;
    result->setObjectName(name);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    return result;
}

inline QPushButton *action(QLayout *layout, const char *name)
{
    auto *result = new QPushButton;
    result->setObjectName(name);
    layout->addWidget(result);
    return result;
}

inline QLineEdit *input(QFormLayout *layout, QLabel **label, const char *name, QPushButton **browse,
                 const char *browseName)
{
    auto *editor = new QLineEdit;
    editor->setObjectName(name);
    *label = new QLabel;
    (*label)->setBuddy(editor);
    auto *row = new QWidget;
    auto *box = new QHBoxLayout(row);
    box->setContentsMargins(0, 0, 0, 0);
    box->addWidget(editor, 1);
    if (browse)
        *browse = action(box, browseName);
    layout->addRow(*label, row);
    return editor;
}

class RegistryModel final : public DashboardTableRows {
public:
    explicit RegistryModel(QObject *parent = nullptr, int identityColumn = 1)
        : DashboardTableRows(identityColumn, parent) {}
};

inline QTableView *catalog(QSortFilterProxyModel *proxy, const char *name)
{
    auto *view = new QTableView;
    view->setObjectName(name);
    view->setModel(proxy);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    enableDashboardTableRowHover(view);
    view->setSelectionMode(QAbstractItemView::SingleSelection);
    view->setSortingEnabled(true);
    view->setShowGrid(false);
    view->setWordWrap(false);
    view->verticalHeader()->hide();
    return view;
}

struct CommandReply {
    QByteArray output;
    QByteArray diagnostics;
    int exitCode = -1;
    QString error;
};

inline DashboardProcess *observeCommand(QObject *context, const QString &executable, const QStringList &arguments,
                    const QString &workingDirectory, QProcessEnvironment environment, const QByteArray &inputBytes,
                    int timeout, qsizetype limit, std::function<void(CommandReply)> callback)
{
    if (executable.isEmpty()) {
        CommandReply unavailable;
        unavailable.error = QStringLiteral("The selected executable is unavailable.");
        callback(std::move(unavailable));
        return nullptr;
    }

    DashboardCommand command;
    command.program = executable;
    command.arguments = arguments;
    command.directory = workingDirectory;
    command.input = inputBytes;
    command.environment = std::move(environment);
    command.timeoutMs = timeout;
    command.outputLimit = limit;
    command.diagnosticLimit = limit;
    auto *process = new DashboardProcess(std::move(command), context);
    QObject::connect(process, &DashboardProcess::completed, context,
                     [process, callback = std::move(callback)](const DashboardCommandResult &result) {
        process->deleteLater();
        using Failure = DashboardCommandResult::Failure;
        QString error;
        switch (result.failure) {
        case Failure::None: break;
        case Failure::Preflight: error = result.detail; break;
        case Failure::Busy: error = QStringLiteral("The workspace request queue is full."); break;
        case Failure::FailedToStart: error = result.detail; break;
        case Failure::TimedOut: error = QStringLiteral("The inspection timed out."); break;
        case Failure::OutputLimit: error = QStringLiteral("The inspection exceeded its output limit."); break;
        case Failure::Crashed: error = QStringLiteral("The inspection process stopped unexpectedly."); break;
        }
        callback({result.output, result.diagnostics, result.exitCode, error});
    });
    return process;
}

inline QProcessEnvironment readEnvironment()
{
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const QString &key : environment.keys()) {
        if (key.startsWith("GIT_", Qt::CaseInsensitive))
            environment.remove(key);
    }
    environment.insert("GIT_TERMINAL_PROMPT", "0");
    environment.insert("GIT_NO_LAZY_FETCH", "1");
    environment.insert("GIT_ALLOW_PROTOCOL", "");
    environment.insert("GIT_OPTIONAL_LOCKS", "0");
    environment.insert("LC_ALL", "C");
    environment.insert("RUSTUP_AUTO_INSTALL", "0");
    environment.insert("CARGO_NET_OFFLINE", "true");
    return environment;
}

inline QString outputError(const CommandReply &reply)
{
    if (!reply.error.isEmpty())
        return reply.error;
    const QString diagnostics = QString::fromUtf8(reply.diagnostics).trimmed().left(1200);
    return diagnostics.isEmpty() ? QStringLiteral("Exit %1").arg(reply.exitCode) : diagnostics;
}


void inspectVerification(QObject *context, const DashboardConnection &connection, const WorkspaceRepository &selected,
                         const QString &operation, const QString &profilePath, const QJsonObject &request,
                         std::function<void(QJsonObject, QString)> callback)
{
    const QString root = connection.installed ? QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("..")
                                               : connection.repository;
    const QString script = QDir(root).filePath("scripts/run-verification.ps1");
    const QString shell = localExecutable(connection.shell);
    if (connection.fixture || !localPath(root) || shell.isEmpty() || !QFileInfo(script).isFile() ||
        (connection.installed && !QFileInfo(QDir(root).filePath("operational.json")).isFile())) {
        callback({}, QStringLiteral("A trusted toolkit checkout and PowerShell are required."));
        return;
    }
    QStringList arguments{"-NoLogo", "-NoProfile", "-NonInteractive", "-File", QDir::toNativeSeparators(script),
                           "-Action", operation, "-Repository", QDir::toNativeSeparators(selected.path),
                           "-Revision", selected.revision};
    if (!connection.verificationStorage.isEmpty() && samePath(connection.repository, selected.path))
        arguments << "-StorageRoot" << QDir::toNativeSeparators(connection.verificationStorage);
    if (!profilePath.isEmpty())
        arguments << "-ProductProfile" << QDir::toNativeSeparators(profilePath);
    const int timeout = profilePath.isEmpty() ? 60000 : ProductInspectionTimeoutMs;
    observeCommand(context, shell, arguments, root, readEnvironment(), QJsonDocument(request).toJson(QJsonDocument::Compact),
        timeout, 2 * 1024 * 1024, [callback = std::move(callback)](CommandReply reply) {
            const auto response = QJsonDocument::fromJson(reply.output).object();
            if (response.value("schemaVersion").toInt() != 1 || !reply.error.isEmpty())
                return callback({}, outputError(reply));
            callback(response, {});
        });
}

}
