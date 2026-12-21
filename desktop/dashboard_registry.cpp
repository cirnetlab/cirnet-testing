#include "dashboard_registry.h"
#include "dashboard_columns.h"
#include "dashboard_table_rows.h"
#include "dashboard_typography.h"
#include "dashboard_process.h"
#include "dashboard_status.h"
#include "dashboard_workflow.h"

#include <QAbstractTableModel>
#include <QComboBox>
#include <QCoreApplication>
#include <QHash>
#include <QItemSelectionModel>
#include <QSet>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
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
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>
#include <utility>

namespace {

#if defined(Q_OS_WIN)
constexpr Qt::CaseSensitivity pathCase = Qt::CaseInsensitive;
constexpr auto suffix = ".exe";
#else
constexpr Qt::CaseSensitivity pathCase = Qt::CaseSensitive;
constexpr auto suffix = "";
#endif

QString trText(bool vietnamese, const char *en, const char *vi)
{
    return QString::fromUtf8(vietnamese ? vi : en);
}

bool localPath(const QString &path)
{
    const QString normalized = QDir::fromNativeSeparators(path);
    static const QRegularExpression invalid("[\\x00-\\x1f]");
    return QDir::isAbsolutePath(normalized) && !normalized.startsWith("//") && !normalized.contains(invalid);
}

bool samePath(const QString &left, const QString &right)
{
    return QDir::fromNativeSeparators(left).compare(QDir::fromNativeSeparators(right), pathCase) == 0;
}

bool within(const QString &root, const QString &path)
{
    return !root.isEmpty() && (samePath(root, path) || QDir::fromNativeSeparators(path).startsWith(root + '/', pathCase));
}

QString localDirectory(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return localPath(path) && localPath(canonical) && info.isDir() ? canonical : QString{};
}

bool gitMarker(const QString &path)
{
    return QFileInfo::exists(QDir(path).filePath(".git"));
}

QString installed(const QString &tool)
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

QString localExecutable(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return localPath(path) && localPath(canonical) && info.isFile() && info.isExecutable() ? canonical : QString{};
}

bool exactRevision(const QString &value)
{
    static const QRegularExpression exact("\\A[a-f0-9]{40}\\z");
    return exact.match(value).hasMatch();
}

QJsonObject readObject(const QString &path, qint64 limit = 65536)
{
    QFile input(path);
    if (!localPath(path) || !input.open(QIODevice::ReadOnly) || input.size() > limit)
        return {};
    return QJsonDocument::fromJson(input.read(limit + 1)).object();
}

QLabel *note(const char *name)
{
    auto *result = new QLabel;
    result->setObjectName(name);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    return result;
}

QPushButton *action(QLayout *layout, const char *name)
{
    auto *result = new QPushButton;
    result->setObjectName(name);
    layout->addWidget(result);
    return result;
}

QLineEdit *input(QFormLayout *layout, QLabel **label, const char *name, QPushButton **browse,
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

QTableView *catalog(QSortFilterProxyModel *proxy, const char *name)
{
    auto *view = new QTableView;
    view->setObjectName(name);
    view->setModel(proxy);
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setSelectionMode(QAbstractItemView::SingleSelection);
    view->setSortingEnabled(true);
    view->setAlternatingRowColors(true);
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

void observeCommand(QObject *context, const QString &executable, const QStringList &arguments,
                    const QString &workingDirectory, QProcessEnvironment environment, const QByteArray &inputBytes,
                    int timeout, qsizetype limit, std::function<void(CommandReply)> callback)
{
    if (executable.isEmpty()) {
        CommandReply unavailable;
        unavailable.error = QStringLiteral("The selected executable is unavailable.");
        callback(std::move(unavailable));
        return;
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
}

QProcessEnvironment readEnvironment()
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

QString outputError(const CommandReply &reply)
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

QString remoteIdentity(QString remote)
{
    remote = remote.trimmed();
    static const QRegularExpression github(
        "\\A(?:https://(?:[^/@]+@)?github\\.com/|git@github\\.com:|ssh://git@github\\.com/)"
        "([A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+?)(?:\\.git)?/?\\z",
        QRegularExpression::CaseInsensitiveOption);
    const auto match = github.match(remote);
    return match.hasMatch() ? match.captured(1) : QString{};
}

QStringList manifests(const QString &root)
{
    QStringList found;
    for (const auto *name : {"Cargo.toml", "Cargo.lock", "package.json", "package-lock.json", "CMakeLists.txt",
                             "pyproject.toml", "go.mod", "Makefile", "rtl"}) {
        if (QFileInfo::exists(QDir(root).filePath(name)))
            found << QString::fromLatin1(name);
    }
    return found;
}

} // namespace

struct RepositoryWorkspace::State : QObject {
    struct Entry {
        WorkspaceRepository binding;
        QString identity;
        QString branch;
        QString head;
        QString upstream;
        QString revisionOverride;
        QString error;
        QStringList manifests;
        QStringList recentRuns;
        bool historyObserved = false;
        bool observed = false;
        bool dirty = false;
    };

    State(RepositoryWorkspace *parent, const DashboardConnection &connection, QSettings &preferences, bool vi)
        : page(parent), connection(connection), settings(preferences), vietnamese(vi)
    {
        page->setObjectName("repositoryWorkspace");
        const QString base = localDirectory(connection.repository);
        approvedRoot = base.isEmpty() ? QString{} : QFileInfo(base).absolutePath();
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 3, 0, 0);
        layout->setSpacing(10);

        auto *toolbar = new DashboardControlRow;
        search = new QLineEdit;
        search->setObjectName("repositorySearch");
        toolbar->addWidget(search, 1);
        browse = action(toolbar, "repositoryBrowse");
        scan = action(toolbar, "repositoryScan");
        refresh = action(toolbar, "repositoryRefresh");
        layout->addLayout(toolbar);

        hint = note("repositoryDiscoveryRoot");
        layout->addWidget(hint);

        model = new RegistryModel(this);
        proxy = new QSortFilterProxyModel(this);
        proxy->setSourceModel(model);
        proxy->setFilterKeyColumn(-1);
        proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
        table = catalog(proxy, "repositoryTable");
        search->setText(settings.value("workspace/repositoryFilter").toString());
        proxy->setFilterFixedString(search->text().trimmed());
        empty = note("repositoryEmpty");
        empty->setObjectName("meta");
        layout->addWidget(empty);

        auto *inspector = new QWidget;
        auto *review = new QVBoxLayout(inspector);
        review->setContentsMargins(0, 0, 0, 0);
        status = new DashboardStatus("repositoryStatus");
        status->attachPlaceholder(table->viewport());
        review->addWidget(status);
        auto *form = new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        path = input(form, &pathLabel, "repositoryPath", nullptr, nullptr);
        revision = input(form, &revisionLabel, "repositoryRevisionOverride", nullptr, nullptr);
        profile = input(form, &profileLabel, "repositoryProfile", &profileBrowse, "repositoryProfileBrowse");
        review->addLayout(form);
        auto *buttons = new DashboardControlRow;
        add = action(buttons, "repositoryAdd");
        update = action(buttons, "repositoryEdit");
        validate = action(buttons, "repositoryValidate");
        remove = action(buttons, "repositoryRemove");
        buttons->addStretch();
        review->addLayout(buttons);
        info = new DashboardCodeView;
        info->setObjectName("repositoryDetails");
        info->setReadOnly(true);
        review->addWidget(info, 1);

        splitter = new QSplitter(Qt::Vertical);
        splitter->setObjectName("repositorySplitter");
        splitter->setChildrenCollapsible(false);
        splitter->addWidget(table);
        splitter->addWidget(inspector);
        splitter->setStretchFactor(0, 2);
        splitter->setStretchFactor(1, 1);
        const QByteArray split = settings.value("workspace/repositorySplitter").toByteArray();
        if (!split.isEmpty())
            splitter->restoreState(split);
        layout->addWidget(splitter, 1);

        const QByteArray layoutHeader = settings.value("workspace/repositoryColumns").toByteArray();
        load();
        if (entries.isEmpty() && !base.isEmpty())
            path->setText(QDir::toNativeSeparators(base));
        applyLanguage(vietnamese);
        if (!layoutHeader.isEmpty())
            table->horizontalHeader()->restoreState(layoutHeader);
        new DashboardColumns(table, settings, "workspace/repositoryColumnWidths", {145, 225, 145, 270, 145, 210});

        filter.setSingleShot(true);
        filter.setInterval(100);
        connect(search, &QLineEdit::textChanged, this, [this] {
            settings.setValue("workspace/repositoryFilter", search->text());
            filter.start();
        });
        connect(&filter, &QTimer::timeout, this, [this] {
            const QSignalBlocker selection(table->selectionModel());
            proxy->setFilterFixedString(search->text().trimmed());
            const int row = find(selectedPath);
            const auto current = proxy->mapFromSource(model->index(row, 0));
            if (current.isValid()) table->setCurrentIndex(current);
            updateCatalogState();
        });
        connect(splitter, &QSplitter::splitterMoved, this, [this] {
            settings.setValue("workspace/repositorySplitter", splitter->saveState());
        });
        connect(table->horizontalHeader(), &QHeaderView::sortIndicatorChanged, this, [this] {
            settings.setValue("workspace/repositoryColumns", table->horizontalHeader()->saveState());
        });
        connect(table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex &row) {
            if (!row.isValid() || updating)
                return;
            selectedPath = entries.at(proxy->mapToSource(row).row()).binding.path;
            publishSelection();
            showSelection();
            enqueue(selectedPath);
        });
        connect(browse, &QPushButton::clicked, this, [this] {
            const QString chosen = QFileDialog::getExistingDirectory(page,
                txt("Select an existing repository", "Chọn kho mã hiện có"), approvedRoot);
            if (!chosen.isEmpty()) {
                path->setText(QDir::toNativeSeparators(chosen));
                revision->clear();
                profile->clear();
            }
        });
        connect(profileBrowse, &QPushButton::clicked, this, [this] {
            const QString chosen = QFileDialog::getOpenFileName(page,
                txt("Select a reviewed product profile", "Chọn hồ sơ sản phẩm đã rà soát"),
                profile->text(), txt("JSON profiles (*.json)", "Hồ sơ JSON (*.json)"));
            if (!chosen.isEmpty())
                profile->setText(QDir::toNativeSeparators(chosen));
        });
        connect(scan, &QPushButton::clicked, this, [this] { discover(); });
        connect(refresh, &QPushButton::clicked, this, [this] {
            enqueue(selectedPath);
            for (const auto &entry : std::as_const(entries))
                enqueue(entry.binding.path);
        });
        connect(validate, &QPushButton::clicked, this, [this] {
            if (const int row = find(selectedPath); row >= 0)
                enqueue(entries.at(row).binding.path);
        });
        connect(add, &QPushButton::clicked, this, [this] { saveBinding(false); });
        connect(update, &QPushButton::clicked, this, [this] { saveBinding(true); });
        connect(remove, &QPushButton::clicked, this, [this] { removeBinding(); });
        if (!selectedPath.isEmpty())
            enqueue(selectedPath);
    }

    QString txt(const char *en, const char *vi) const { return trText(vietnamese, en, vi); }

    int find(const QString &candidate) const
    {
        for (int i = 0; i < entries.size(); ++i)
            if (samePath(entries.at(i).binding.path, candidate))
                return i;
        return -1;
    }

    WorkspaceRepository selection() const
    {
        const int row = find(selectedPath);
        return row < 0 ? WorkspaceRepository{} : entries.at(row).binding;
    }

    void load()
    {
        const QJsonArray saved = QJsonDocument::fromJson(settings.value("workspace/repositories").toByteArray()).array();
        for (const auto &value : saved) {
            if (entries.size() == 128)
                break;
            const QJsonObject item = value.toObject();
            const QString root = QDir::fromNativeSeparators(item.value("path").toString());
            if (!localPath(root) || find(root) >= 0)
                continue;
            Entry entry;
            entry.binding.path = root;
            entry.binding.profile = item.value("profile").toString();
            entry.revisionOverride = item.value("revision").toString();
            entries.append(entry);
        }
        selectedPath = settings.value("workspace/selectedRepository").toString();
        if (find(selectedPath) < 0)
            selectedPath = entries.isEmpty() ? QString{} : entries.first().binding.path;
    }

    void persist()
    {
        QJsonArray saved;
        for (const auto &entry : std::as_const(entries))
            saved.append(QJsonObject{{"path", entry.binding.path}, {"profile", entry.binding.profile},
                                     {"revision", entry.revisionOverride}});
        settings.setValue("workspace/repositories", QJsonDocument(saved).toJson(QJsonDocument::Compact));
        settings.setValue("workspace/selectedRepository", selectedPath);
        settings.sync();
    }

    void publishSelection()
    {
        persist();
        emit page->selectionChanged(selection());
        emit page->repositoriesChanged();
    }

    QString name(const Entry &entry) const
    {
        return entry.identity.isEmpty() ? QFileInfo(entry.binding.path).fileName() : entry.identity;
    }

    QStringList rowValues(const Entry &entry) const
    {
        return { name(entry), QDir::toNativeSeparators(entry.binding.path), entry.branch, entry.head,
                 entry.observed ? (entry.dirty ? txt("Modified", "Có thay đổi") : txt("Clean", "Sạch"))
                                : (!entry.error.isEmpty() ? txt("Unavailable", "Không khả dụng") : txt("Unobserved", "Chưa đọc")),
                 entry.upstream, entry.manifests.join(", "),
                 QDir::toNativeSeparators(entry.binding.profile) };
    }

    void refill()
    {
        updating = true;
        const int scroll = table->verticalScrollBar()->value();
        const QSignalBlocker selection(table->selectionModel());
        QList<QStringList> rows;
        for (const auto &entry : std::as_const(entries))
            rows.append(rowValues(entry));
        model->setRows(std::move(rows));
        const int row = find(selectedPath);
        if (row >= 0) {
            const QModelIndex selected = proxy->mapFromSource(model->index(row, 0));
            if (selected.isValid() && table->currentIndex().siblingAtColumn(0) != selected)
                table->setCurrentIndex(selected);
        }
        table->verticalScrollBar()->setValue(scroll);
        updating = false;
    }

    void updateCatalogState()
    {
        const bool hasMatches = proxy->rowCount() > 0;
        table->setVisible(hasMatches || discovery);
        empty->setVisible(!hasMatches && !discovery);
        empty->setText(entries.isEmpty()
            ? txt("No repositories registered. Add the current checkout below, browse for another, or scan the discovery root.",
                  "Chưa đăng ký kho mã. Thêm checkout hiện tại bên dưới, chọn kho khác hoặc quét thư mục tìm kiếm.")
            : txt("No repositories match this filter.", "Không có kho mã phù hợp với bộ lọc."));
    }

    void showSelection(bool loadEditor = true)
    {
        updateCatalogState();
        const int row = find(selectedPath);
        const bool found = row >= 0;
        remove->setEnabled(found);
        update->setEnabled(found);
        validate->setEnabled(found);
        info->setVisible(found);
        if (!found) return;
        const auto &entry = entries.at(row);
        if (loadEditor) {
            path->setText(QDir::toNativeSeparators(entry.binding.path));
            revision->setText(entry.revisionOverride);
            profile->setText(QDir::toNativeSeparators(entry.binding.profile));
        }
        QStringList lines{ name(entry), QDir::toNativeSeparators(entry.binding.path) };
        if (!entry.error.isEmpty())
            lines << entry.error;
        if (entry.observed) {
            lines << txt("Branch", "Nhánh") + "  •  " + entry.branch
                  << "HEAD  •  " + entry.head
                  << txt("Verification revision", "Revision kiểm chứng") + "  •  " + entry.binding.revision
                  << txt("Observed upstream", "Upstream đã quan sát") + "  •  " + entry.upstream
                  << txt("Manifests and source", "Manifest và nguồn") + "  •  " + entry.manifests.join(", ");
            for (const auto &pair : {qMakePair("Cargo.toml", "cargo"), qMakePair("package.json", "node"),
                                      qMakePair("CMakeLists.txt", "cmake"), qMakePair("rtl", "iverilog")}) {
                if (entry.manifests.contains(QString::fromLatin1(pair.first))) {
                    const QString tool = QString::fromLatin1(pair.second);
                    const bool available = !installed(tool).isEmpty();
                    lines << tool + "  •  " + (available ? txt("Executable detected", "Đã tìm thấy tệp thực thi")
                                                          : txt("Executable not found on PATH", "Không tìm thấy tệp thực thi trong PATH"));
                }
            }
            if (entry.historyObserved)
                lines << (entry.recentRuns.isEmpty()
                    ? txt("No saved run at this revision.", "Chưa có lượt chạy đã lưu tại revision này.")
                    : txt("Recent local runs", "Lượt chạy cục bộ gần đây") + QChar(10) + entry.recentRuns.join(QChar(10)));
            if (entry.binding.profile.isEmpty())
                lines << txt("Choose or prepare a reviewed profile in Tools & Environments to establish workload readiness.",
                             "Chọn hoặc chuẩn bị hồ sơ đã rà soát trong Công cụ & Môi trường để kiểm tra khả năng chạy.");
        }
        info->setPlainText(lines.join('\n'));
    }

    void setProfile(const QString &repository, const QString &newProfile)
    {
        const int row = find(repository);
        if (row < 0)
            return;
        entries[row].binding.profile = newProfile;
        model->updateRow(row, rowValues(entries.at(row)));
        if (samePath(selectedPath, repository)) {
            showSelection();
            publishSelection();
        } else {
            persist();
        }
    }

    void saveBinding(bool replace)
    {
        const QString candidate = localDirectory(path->text().trimmed());
        const QString exact = revision->text().trimmed();
        const QString profilePath = QDir::fromNativeSeparators(profile->text().trimmed());
        if (candidate.isEmpty() || !gitMarker(candidate) || (!approvedRoot.isEmpty() && !within(approvedRoot, candidate))) {
            status->setText(txt("Select a local Git worktree within the approved discovery root.",
                                "Chọn worktree Git cục bộ trong thư mục khám phá đã duyệt."));
            return;
        }
        if ((!exact.isEmpty() && !exactRevision(exact)) ||
            (!profilePath.isEmpty() && (!localPath(profilePath) || !QFileInfo(profilePath).isFile()))) {
            status->setText(txt("Use a complete 40-character commit and an existing local profile file.",
                                "Dùng mã commit đầy đủ 40 ký tự và tệp hồ sơ cục bộ hiện có."));
            return;
        }
        const int before = replace ? find(selectedPath) : -1;
        const int duplicate = find(candidate);
        if (duplicate >= 0 && before != duplicate) {
            status->setText(txt("This repository is already registered.", "Kho mã này đã được đăng ký."));
            return;
        }
        if (before < 0 && entries.size() >= 128) {
            status->setText(txt("The local registry has reached its 128-binding limit.", "Danh sách đã đạt giới hạn 128 liên kết."));
            return;
        }
        Entry entry;
        entry.binding = {candidate, {}, profilePath};
        entry.revisionOverride = exact;
        if (before >= 0)
            entries[before] = entry;
        else
            entries.append(entry);
        selectedPath = candidate;
        refill();
        showSelection();
        publishSelection();
        enqueue(candidate);
    }

    void removeBinding()
    {
        const int row = find(selectedPath);
        if (row < 0 || QMessageBox::question(page, txt("Remove repository binding", "Gỡ liên kết kho mã"),
            txt("Remove this binding from the local catalog?", "Gỡ liên kết này khỏi danh sách cục bộ?")) != QMessageBox::Yes)
            return;
        entries.removeAt(row);
        selectedPath = entries.isEmpty() ? QString{} : entries.at(qMin(row, int(entries.size() - 1))).binding.path;
        refill();
        publishSelection();
        showSelection();
        if (!selectedPath.isEmpty())
            enqueue(selectedPath);
    }

    void discover()
    {
        if (discovery) return;
        if (approvedRoot.isEmpty()) {
            status->setStatus(DashboardStatus::State::Error, txt("The approved repository discovery root is unavailable.",
                                "Thư mục khám phá kho mã đã duyệt không khả dụng."));
            return;
        }
        struct Scan { QStringList paths; int inspected = 0; };
        const auto result = std::make_shared<Scan>();
        DashboardCommand request;
        request.loading = DashboardLoad::Background;
        request.timeoutMs = 15000;
        request.preflight = [root = approvedRoot, result] {
            QDirIterator folders(root, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
            while (folders.hasNext() && result->inspected < 256) {
                const auto candidate = localDirectory(folders.next());
                ++result->inspected;
                if (!candidate.isEmpty() && within(root, candidate) && gitMarker(candidate))
                    result->paths.append(candidate);
            }
            return QString{};
        };
        discovery = new DashboardProcess(std::move(request), this);
        scan->setEnabled(false);
        status->setStatus(DashboardStatus::State::Loading,
            txt("Discovering repositories…", "Đang dò tìm kho mã…"), entries.isEmpty());
        updateCatalogState();
        connect(discovery, &DashboardProcess::completed, this, [this, result](const DashboardCommandResult &reply) {
            std::exchange(discovery, nullptr)->deleteLater();
            scan->setEnabled(true);
            if (reply.failure != DashboardCommandResult::Failure::None) {
                status->setStatus(DashboardStatus::State::Error,
                    txt("Repository discovery did not finish.", "Dò tìm kho mã chưa hoàn tất."));
                updateCatalogState();
                return;
            }
            int added = 0;
            for (const auto &candidate : std::as_const(result->paths)) {
                if (entries.size() >= 128) break;
                if (find(candidate) >= 0) continue;
                Entry entry;
                entry.binding.path = candidate;
                entries.append(entry);
                ++added;
            }
            if (selectedPath.isEmpty() && !entries.isEmpty())
                selectedPath = entries.first().binding.path;
            refill();
            publishSelection();
            showSelection();
            status->setStatus(entries.isEmpty() ? DashboardStatus::State::Empty : DashboardStatus::State::Success,
                txt("Added %1 binding(s) from %2 immediate folders.",
                    "Đã thêm %1 liên kết sau khi đọc %2 thư mục trực tiếp.").arg(added).arg(result->inspected));
            if (!selectedPath.isEmpty()) enqueue(selectedPath);
        });
    }

    void enqueue(const QString &candidate)
    {
        const int row = find(candidate);
        if (candidate.isEmpty() || row < 0 ||
            (samePath(candidate, probing) && probingRevision == entries.at(row).revisionOverride))
            return;
        if (samePath(candidate, selectedPath)) {
            pending.removeAll(candidate);
            pending.prepend(candidate);
        } else if (!pending.contains(candidate)) {
            pending.append(candidate);
        }
        next();
    }

    void git(const QString &candidate, const QStringList &args, std::function<void(CommandReply)> done)
    {
        const QString tool = installed("git");
        const QStringList options{"--no-pager", "--no-optional-locks", "--no-replace-objects",
                                  "-c", "core.fsmonitor=false", "-c", "core.untrackedCache=false", "-C", candidate};
        observeCommand(this, tool, options + args, candidate, readEnvironment(), {}, 10000, 128 * 1024, std::move(done));
    }

    void complete(const QString &candidate, Entry entry)
    {
        const int row = find(candidate);
        if (row >= 0 && entries.at(row).revisionOverride == entry.revisionOverride) {
            entry.binding.profile = entries.at(row).binding.profile;
            entry.binding.identity = entry.identity;
            entries[row] = entry;
            model->updateRow(row, rowValues(entry));
            emit page->repositoriesChanged();
            if (samePath(selectedPath, candidate)) {
                if (!discovery) status->setStatus(entry.error.isEmpty() ? DashboardStatus::State::Success : DashboardStatus::State::Error,
                    entry.error.isEmpty() ? txt("Repository observed locally.", "Đã xác minh kho mã cục bộ.")
                                          : txt("Repository validation requires attention.", "Cần xem lại việc xác minh kho mã."));
                showSelection(false);
                emit page->selectionChanged(entry.binding);
                if (entry.observed)
                    readHistory(entry.binding);
            }
        }
        probing.clear();
        QTimer::singleShot(0, this, [this] { next(); });
    }

    void readHistory(const WorkspaceRepository &binding)
    {
        inspectVerification(this, connection, binding, "History", {}, {},
            [this, binding](const QJsonObject &response, const QString &) {
                const int row = find(binding.path);
                if (row < 0 || entries[row].binding.revision != binding.revision
                    || entries[row].binding.profile != binding.profile || response.value("status") != "PASS")
                    return;
                auto &entry = entries[row];
                entry.recentRuns.clear();
                const auto runs = response.value("result").toObject().value("runs").toArray();
                for (const auto &value : runs) {
                    const auto run = value.toObject();
                    if (run.value("revision").toString() != binding.revision)
                        continue;
                    entry.recentRuns << run.value("status").toString() + "  •  " + run.value("checkId").toString()
                        + "  •  " + run.value("completedAt").toString() + "  •  " + run.value("runId").toString();
                    if (entry.recentRuns.size() == 3)
                        break;
                }
                entry.historyObserved = true;
                if (samePath(selectedPath, binding.path))
                    showSelection(false);
            });
    }

    void next()
    {
        if (!probing.isEmpty() || pending.isEmpty())
            return;
        const QString candidate = pending.takeFirst();
        const int row = find(candidate);
        if (row < 0) {
            QTimer::singleShot(0, this, [this] { next(); });
            return;
        }
        probing = candidate;
        probingRevision = entries.at(row).revisionOverride;
        Entry observation;
        observation.binding = {candidate, {}, entries.at(row).binding.profile};
        observation.revisionOverride = entries.at(row).revisionOverride;
        if (samePath(selectedPath, candidate) && !discovery)
            status->setStatus(DashboardStatus::State::Loading,
                txt("Validating local Git state…", "Đang xác minh trạng thái Git cục bộ…"));
        if (localDirectory(candidate).isEmpty() || !gitMarker(candidate)) {
            observation.error = txt("The registered Git worktree is unavailable.", "Worktree Git đã đăng ký không khả dụng.");
            complete(candidate, observation);
            return;
        }
        const QString requested = observation.revisionOverride.isEmpty() ? "HEAD" : observation.revisionOverride;
        git(candidate, {"rev-parse", "--path-format=absolute", "--show-toplevel", requested + "^{commit}"},
            [this, candidate, observation](CommandReply identity) mutable {
                const QStringList lines = QString::fromUtf8(identity.output).trimmed().split('\n');
                if (identity.exitCode != 0 || !identity.error.isEmpty() || lines.size() != 2 ||
                    !samePath(lines.value(0).trimmed(), candidate) || !exactRevision(lines.value(1).trimmed())) {
                    observation.error = txt("Unable to verify the worktree root or revision.", "Không xác minh được thư mục gốc hoặc revision.")
                        + "\n" + outputError(identity);
                    complete(candidate, observation);
                    return;
                }
                observation.binding.revision = lines.value(1).trimmed();
                observation.manifests = manifests(candidate);
                git(candidate, {"status", "--porcelain=v2", "--branch", "--ignore-submodules=all", "--untracked-files=normal"},
                    [this, candidate, observation](CommandReply result) mutable {
                        if (result.exitCode != 0 || !result.error.isEmpty()) {
                            observation.error = outputError(result);
                            observation.binding.revision.clear();
                            complete(candidate, observation);
                            return;
                        }
                        observation.observed = true;
                        QString counts;
                        for (const auto &line : QString::fromUtf8(result.output).split('\n', Qt::SkipEmptyParts)) {
                            if (line.startsWith("# branch.head "))
                                observation.branch = line.mid(14).trimmed();
                            else if (line.startsWith("# branch.oid "))
                                observation.head = line.mid(13).trimmed();
                            else if (line.startsWith("# branch.upstream "))
                                observation.upstream = line.mid(18).trimmed();
                            else if (line.startsWith("# branch.ab "))
                                counts = line.mid(12).trimmed();
                            else if (!line.startsWith('#'))
                                observation.dirty = true;
                        }
                        if (observation.upstream.isEmpty())
                            observation.upstream = txt("No local tracking ref", "Không có ref theo dõi cục bộ");
                        else if (!counts.isEmpty())
                            observation.upstream += "  (" + counts + ')';
                        git(candidate, {"config", "--local", "--no-includes", "--get", "remote.origin.url"},
                            [this, candidate, observation](CommandReply origin) mutable {
                                if (origin.exitCode == 0 && origin.error.isEmpty())
                                    observation.identity = remoteIdentity(QString::fromUtf8(origin.output));
                                complete(candidate, observation);
                            });
                    });
            });
    }

    void applyLanguage(bool vi)
    {
        vietnamese = vi;
        search->setPlaceholderText(txt("Filter name, path, branch or manifest", "Lọc tên, đường dẫn, nhánh hoặc manifest"));
        search->setAccessibleName(search->placeholderText());
        browse->setText(txt("Browse…", "Duyệt…"));
        scan->setText(txt("Scan and add", "Quét và thêm"));
        refresh->setText(txt("Refresh all", "Làm mới tất cả"));
        add->setText(txt("Add binding", "Thêm liên kết"));
        update->setText(txt("Apply edits", "Lưu chỉnh sửa"));
        validate->setText(txt("Validate", "Xác minh"));
        remove->setText(txt("Remove binding", "Gỡ liên kết"));
        profileBrowse->setText(txt("Browse…", "Duyệt…"));
        pathLabel->setText(txt("Checkout", "Checkout"));
        revisionLabel->setText(txt("Pinned revision", "Revision đã ghim"));
        revision->setPlaceholderText(txt("Use current HEAD when blank", "Để trống để dùng HEAD hiện tại"));
        profileLabel->setText(txt("Product profile", "Hồ sơ sản phẩm"));
        hint->setText(txt("Discovery root", "Thư mục khám phá") + "  •  " +
            (approvedRoot.isEmpty() ? txt("Unavailable", "Không khả dụng") : QDir::toNativeSeparators(approvedRoot)));
        model->setHeaders({txt("Repository", "Kho mã"), txt("Local path", "Đường dẫn"), txt("Branch", "Nhánh"),
                           "HEAD", txt("Worktree", "Worktree"), txt("Local upstream", "Upstream cục bộ"),
                           txt("Manifests", "Manifest"), txt("Profile", "Hồ sơ")});
        refill();
        showSelection(path->text().isEmpty());
    }

    RepositoryWorkspace *page;
    DashboardConnection connection;
    QSettings &settings;
    bool vietnamese;
    bool updating = false;
    QString approvedRoot;
    QString selectedPath;
    QString probing;
    QString probingRevision;
    QStringList pending;
    QList<Entry> entries;
    RegistryModel *model = nullptr;
    QSortFilterProxyModel *proxy = nullptr;
    QTableView *table = nullptr;
    QSplitter *splitter = nullptr;
    QLineEdit *search = nullptr;
    QLineEdit *path = nullptr;
    QLineEdit *revision = nullptr;
    QLineEdit *profile = nullptr;
    QLabel *hint = nullptr;
    DashboardStatus *status = nullptr;
    DashboardProcess *discovery = nullptr;
    QTimer filter;
    QLabel *empty = nullptr;
    QLabel *pathLabel = nullptr;
    QLabel *revisionLabel = nullptr;
    QLabel *profileLabel = nullptr;
    QPlainTextEdit *info = nullptr;
    QPushButton *profileBrowse = nullptr;
    QPushButton *browse = nullptr;
    QPushButton *scan = nullptr;
    QPushButton *refresh = nullptr;
    QPushButton *add = nullptr;
    QPushButton *update = nullptr;
    QPushButton *validate = nullptr;
    QPushButton *remove = nullptr;
};

RepositoryWorkspace::RepositoryWorkspace(const DashboardConnection &connection, QSettings &settings, bool vietnamese,
                                         QWidget *parent)
    : QWidget(parent), state_(std::make_unique<State>(this, connection, settings, vietnamese))
{
}

RepositoryWorkspace::~RepositoryWorkspace() = default;

WorkspaceRepository RepositoryWorkspace::selection() const { return state_->selection(); }

QList<WorkspaceRepository> RepositoryWorkspace::registeredRepositories() const
{
    QList<WorkspaceRepository> bindings;
    for (const auto &entry : std::as_const(state_->entries)) bindings.append(entry.binding);
    return bindings;
}

void RepositoryWorkspace::observeRepositories(const QString &scope)
{
    for (const auto &entry : std::as_const(state_->entries))
        if ((scope.isEmpty() || samePath(entry.binding.path, scope))
            && !entry.observed && entry.error.isEmpty()) state_->enqueue(entry.binding.path);
}

bool RepositoryWorkspace::focusRepository(const QString &path)
{
    const int index = state_->find(path);
    if (index < 0 || state_->entries.at(index).binding.revision.isEmpty()) return false;
    state_->selectedPath = state_->entries.at(index).binding.path;
    state_->refill();
    state_->showSelection();
    state_->publishSelection();
    return true;
}

QStringList RepositoryWorkspace::registeredPaths() const
{
    QStringList paths;
    for (const auto &entry : std::as_const(state_->entries)) paths.append(entry.binding.path);
    return paths;
}

void RepositoryWorkspace::setProfile(const QString &repository, const QString &profile)
{
    state_->setProfile(repository, profile);
}

void RepositoryWorkspace::retranslate(bool vietnamese) { state_->applyLanguage(vietnamese); }

namespace {

struct ToolDefinition {
    const char *id;
    const char *name;
    const char *program;
    const char *adapter;
    const char *needs;
    const char *needsVi;
    const char *reference;
};

constexpr ToolDefinition definitions[] = {
    {"rustc", "Rust compiler", "rustc", "", "Direct Rust compiler for independent verification",
     "Trình biên dịch Rust trực tiếp cho kiểm chứng độc lập", ""},
    {"cargo", "Cargo", "cargo", "cargo-test", "Direct toolchain, Cargo.lock and local offline registry",
     "Toolchain trực tiếp, Cargo.lock và registry ngoại tuyến cục bộ", ""},
    {"clippy", "Clippy", "cargo-clippy", "clippy", "Direct toolchain, Cargo.lock and local offline registry",
     "Toolchain trực tiếp, Cargo.lock và registry ngoại tuyến cục bộ", "rust/rust-clippy"},
    {"llvm-cov", "cargo-llvm-cov", "cargo-llvm-cov", "", "Instrumented owner workload and LLVM coverage tools",
     "Workload của chủ sở hữu có đo coverage và bộ công cụ LLVM", "rust/cargo-llvm-cov"},
    {"rustsec", "RustSec / cargo-audit", "cargo-audit", "", "Reviewed local advisory database and owner audit workflow",
     "Cơ sở dữ liệu tư vấn cục bộ và luồng kiểm tra đã rà soát", "rust/rustsec"},
    {"cmake", "CMake", "cmake", "", "Reviewed CMake build and toolchain for the selected source",
     "Bản build CMake và toolchain đã rà soát cho nguồn được chọn", "cpp/llvm-project"},
    {"ctest", "CTest", "ctest", "", "Reviewed CTest configuration and existing build artifacts",
     "Cấu hình CTest đã rà soát và artifact build hiện có", "cpp/llvm-project"},
    {"clang-tidy", "clang-tidy", "clang-tidy", "", "Reviewed compile database, compiler and owner analysis configuration",
     "Cơ sở dữ liệu compile, trình biên dịch và cấu hình phân tích đã rà soát", "cpp/llvm-project"},
    {"node", "Node.js", "node", "npm-node", "Committed direct Node package script and local dependencies",
     "Script Node trực tiếp đã commit và phụ thuộc cục bộ", ""},
    {"vitest", "Vitest", "node", "vitest", "Committed selector and reviewed node_modules containing Vitest",
     "Selector đã commit và node_modules chứa Vitest đã rà soát", "web/vitest"},
    {"playwright", "Playwright", "node", "playwright", "Committed selector, reviewed node_modules and browser cache",
     "Selector đã commit, node_modules và bộ nhớ đệm trình duyệt đã rà soát", "web/playwright"},
    {"eslint", "ESLint", "node", "eslint", "Committed selector and reviewed node_modules containing ESLint",
     "Selector đã commit và node_modules chứa ESLint đã rà soát", "web/eslint"},
    {"rtl", "Icarus Verilog", "iverilog", "", "Reviewed RTL software-only workflow and matching simulator",
     "Luồng RTL chỉ chạy phần mềm đã rà soát và trình mô phỏng tương ứng", ""},
    {"palette", "Interface Component Palette", "node", "interface-palette", "Committed owner benchmark and reviewed node_modules",
     "Benchmark của chủ sở hữu đã commit và node_modules đã rà soát", ""},
    {"graphify", "Graphify", "graphify", "", "Existing owner-generated graph and reviewed extraction scope",
     "Đồ thị do chủ sở hữu tạo và phạm vi trích xuất đã rà soát", "framework/graphify"},
};

QStringList directRustTools(const QString &program)
{
    QStringList paths;
    QString base = qEnvironmentVariable("RUSTUP_HOME");
    if (base.isEmpty())
        base = QDir::home().filePath(".rustup");
    QDir toolchains(QDir(base).filePath("toolchains"));
    for (const auto &name : toolchains.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
#if defined(Q_OS_WIN)
        if (!name.endsWith("-pc-windows-msvc"))
            continue;
#endif
        const auto executable = localExecutable(toolchains.filePath(name + "/bin/" + program + suffix));
        if (!executable.isEmpty())
            paths.append(executable);
    }
    return paths;
}

QString detectRegistryTool(const ToolDefinition &tool)
{
    const auto program = QString::fromLatin1(tool.program);
    if (program == "cargo" || program == "cargo-clippy" || program == "rustc") {
        const auto direct = directRustTools(program).value(0);
        if (!direct.isEmpty()) return direct;
    }
    return installed(program);
}

QString packageTool(const QString &id)
{
    if (id == "playwright")
        return "@playwright/test";
    return id == "vitest" || id == "eslint" ? id : QString{};
}

QStringList selectorSuggestions(const QString &root, const QString &adapter)
{
    if (root.isEmpty() || adapter.isEmpty())
        return {};
    const QDir directory(root);
    if (adapter == "interface-palette")
        return QFileInfo::exists(directory.filePath("scripts/benchmarks/benchmark-component-palette.mjs"))
            ? QStringList{"component-palette"} : QStringList{};
    if (adapter == "cargo-test" || adapter == "clippy") {
        QStringList names;
        if (QFileInfo::exists(directory.filePath("src/lib.rs")))
            names << "lib";
        const QFileInfoList tests = QDir(directory.filePath("tests")).entryInfoList({"*.rs"}, QDir::Files, QDir::Name);
        for (const auto &test : tests)
            names << test.completeBaseName();
        return names.mid(0, 64);
    }
    if (adapter == "npm-node") {
        const auto scripts = readObject(directory.filePath("package.json"), 256 * 1024).value("scripts").toObject();
        const QRegularExpression direct("\\Anode (?:--test )?[A-Za-z0-9_@./-]+(?: [A-Za-z0-9_@./-]+){0,15}\\z");
        QStringList names;
        for (auto item = scripts.constBegin(); item != scripts.constEnd() && names.size() < 64; ++item) {
            if (direct.match(item.value().toString()).hasMatch() && !scripts.contains("pre" + item.key())
                && !scripts.contains("post" + item.key()))
                names << item.key();
        }
        return names;
    }
    const auto package = packageTool(adapter);
    const auto manifest = readObject(directory.filePath("package.json"), 256 * 1024);
    if (package.isEmpty() || (!manifest.value("dependencies").toObject().contains(package) &&
                              !manifest.value("devDependencies").toObject().contains(package) &&
                              !QFileInfo::exists(directory.filePath("node_modules/" + package + "/package.json"))))
        return {};
    QStringList names;
    for (const auto *name : {"tests", "test", "e2e", "src", "app"}) {
        if (QFileInfo(directory.filePath(name)).isDir())
            names << QString::fromLatin1(name);
    }
    return names;
}

QString verificationStorage(const DashboardConnection &connection)
{
    QString storage = QDir::fromNativeSeparators(connection.verificationStorage);
    if (storage.isEmpty())
        storage = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("CIRNET/verification/v1");
    return localPath(storage) ? storage : QString{};
}

QString profileStorage(const DashboardConnection &connection)
{
    const QString storage = QDir::fromNativeSeparators(connection.verificationStorage);
    if (!localPath(storage))
        return {};
    for (QString current = QDir::cleanPath(storage); !current.isEmpty();) {
        const QFileInfo info(current);
        if (info.isSymLink() || info.isJunction() || gitMarker(current) || info.fileName() == ".git")
            return {};
        const QString parent = info.absolutePath();
        if (samePath(current, parent))
            break;
        current = parent;
    }
    const QString target = QDir(storage).filePath("profiles");
    return QDir().mkpath(target) && !QFileInfo(target).isSymLink() ? target : QString{};
}

} // namespace

QStringList dashboardRustCompilerChoices(const QStringList &preferred)
{
    QStringList paths;
    for (const auto &path : preferred + directRustTools("rustc") + QStringList{installed("rustc")}) {
        const auto executable = localExecutable(path);
        if (!executable.isEmpty() && QFileInfo(executable).fileName() == QStringLiteral("rustc") + suffix)
            paths.append(QDir::toNativeSeparators(executable));
    }
    paths.removeDuplicates();
    return paths;
}

QString dashboardRegistryExecutable(const QString &toolId, const QString &configuredPath)
{
    for (const auto &tool : definitions) {
        if (toolId != tool.id) continue;
        return configuredPath.isEmpty() ? detectRegistryTool(tool) : localExecutable(configuredPath);
    }
    return {};
}

struct ToolsWorkspace::State : QObject {
    State(ToolsWorkspace *parent, const DashboardConnection &workbench, QSettings &preferences, bool vi)
        : page(parent), connection(workbench), settings(preferences), vietnamese(vi)
    {
        page->setObjectName("toolsWorkspace");
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(18, 16, 18, 16);
        layout->setSpacing(10);
        tabs = new QTabWidget;
        layout->addWidget(tabs);
        auto *tools = new QWidget;
        auto *toolsLayout = new QVBoxLayout(tools);
        auto *controls = new DashboardControlRow;
        toolSearch = new QLineEdit;
        toolSearch->setObjectName("toolSearch");
        controls->addWidget(toolSearch, 1);
        scan = action(controls, "toolScan");
        refresh = action(controls, "toolRefresh");
        toolBrowse = action(controls, "toolBrowse");
        repair = action(controls, "toolRepair");
        version = action(controls, "toolValidate");
        toolsLayout->addLayout(controls);
        toolModel = new RegistryModel(this, 0);
        toolProxy = new QSortFilterProxyModel(this);
        toolProxy->setSourceModel(toolModel);
        toolProxy->setFilterKeyColumn(-1);
        toolProxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
        toolTable = catalog(toolProxy, "toolTable");
        new DashboardColumns(toolTable, settings, "workspace/toolColumnWidths", {160, 130, 240, 180});
        toolsLayout->addWidget(toolTable, 3);
        toolInfo = new DashboardCodeView;
        toolInfo->setObjectName("toolDetails");
        toolInfo->setReadOnly(true);
        toolsLayout->addWidget(toolInfo, 1);
        useTool = new QPushButton;
        useTool->setObjectName("toolOpenProductProfile");
        toolsLayout->addWidget(useTool, 0, Qt::AlignLeft);
        connect(useTool, &QPushButton::clicked, this, [this] {
            const auto row = toolRow();
            if (row < 0 || !*definitions[row].adapter) return;
            const auto adapterId = QString::fromLatin1(definitions[row].adapter);
            tabs->setCurrentIndex(1);
            for (int index = 0; index < suggestions->count(); ++index) {
                const auto workload = suggestions->itemData(index).toStringList();
                if (!workload.isEmpty() && workload.first() == adapterId) {
                    suggestions->setCurrentIndex(index);
                    suggestions->setFocus();
                    return;
                }
            }
            profileStatus->setText(txt("No suggested workload for this tool. Select a reviewed owner workload in the editor.",
                                       "Chưa có tác vụ gợi ý cho công cụ này. Chọn tác vụ đã được chủ kho rà soát trong trình chỉnh sửa."));
        });
        tabs->addTab(tools, {});

        auto *editor = new QWidget;
        auto *editorLayout = new QVBoxLayout(editor);
        binding = note("profileRepositoryBinding");
        editorLayout->addWidget(binding);
        profileStatus = note("productProfileStatus");
        editorLayout->addWidget(profileStatus);
        auto *recommendations = new DashboardControlRow;
        suggestions = new DashboardComboBox;
        suggestions->setObjectName("repositoryWorkloadSuggestions");
        recommendations->addWidget(suggestions, 1);
        applySuggestion = action(recommendations, "useRepositoryWorkload");
        editorLayout->addLayout(recommendations);
        auto *split = new QSplitter(Qt::Horizontal);
        split->setObjectName("profileEditorSplit");
        split->setChildrenCollapsible(false);

        auto *formPage = new QWidget;
        auto *left = new QVBoxLayout(formPage);
        left->setContentsMargins(0, 0, 0, 0);
        auto *form = new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        checkList = new DashboardComboBox;
        checkList->setObjectName("profileCheckList");
        listLabel = new QLabel;
        listLabel->setBuddy(checkList);
        form->addRow(listLabel, checkList);
        adapter = new DashboardComboBox;
        adapter->setObjectName("productProfileAdapter");
        adapterLabel = new QLabel;
        adapterLabel->setBuddy(adapter);
        form->addRow(adapterLabel, adapter);
        id = input(form, &idLabel, "productProfileCheckId", nullptr, nullptr);
        selector = new DashboardComboBox;
        selector->setEditable(true);
        selector->setObjectName("productProfileSelector");
        selectorLabel = new QLabel;
        selectorLabel->setBuddy(selector);
        form->addRow(selectorLabel, selector);
        executable = input(form, &executableLabel, "productProfileExecutable", &exeBrowse, "productProfileExecutableBrowse");
        guide = input(form, &guideLabel, "productProfileOwnerGuide", &guideBrowse, "productProfileOwnerGuideBrowse");
        dependencies = input(form, &dependencyLabel, "productProfileDependencyRoot", &dependencyBrowse, "productProfileDependencyBrowse");
        browsers = input(form, &browserLabel, "productProfileBrowserRoot", &browserBrowse, "productProfileBrowserBrowse");
        left->addLayout(form);
        auto *edit = new DashboardControlRow;
        update = action(edit, "productProfileStoreCheck");
        remove = action(edit, "productProfileRemoveCheck");
        blank = action(edit, "productProfileNewCheck");
        left->addLayout(edit);
        left->addStretch(1);
        auto *loadbar = new DashboardControlRow;
        load = action(loadbar, "productProfileLoad");
        validate = action(loadbar, "productProfileValidate");
        preview = action(loadbar, "productProfilePreview");
        save = action(loadbar, "productProfileSave");
        auto *outputPage = new QWidget;
        auto *right = new QVBoxLayout(outputPage);
        right->setContentsMargins(8, 0, 0, 0);
        previewText = new DashboardCodeView;
        previewText->setObjectName("productProfileResult");
        previewText->setReadOnly(true);
        right->addWidget(previewText, 1);
        split->addWidget(formPage);
        split->addWidget(outputPage);
        split->setStretchFactor(0, 1);
        split->setStretchFactor(1, 1);
        editorLayout->addWidget(split, 1);
        editorLayout->addLayout(loadbar);
        tabs->addTab(editor, {});

        connect(toolSearch, &QLineEdit::textChanged, toolProxy, &QSortFilterProxyModel::setFilterFixedString);
        connect(toolTable->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { showTool(); });
        connect(scan, &QPushButton::clicked, this, [this] { refreshTools(true); });
        connect(refresh, &QPushButton::clicked, this, [this] { refreshTools(true); inspectHistory(); });
        connect(toolBrowse, &QPushButton::clicked, this, [this] { configureTool(false); });
        connect(repair, &QPushButton::clicked, this, [this] { configureTool(true); });
        connect(version, &QPushButton::clicked, this, [this] { validateTool(); });
        connect(adapter, &QComboBox::currentIndexChanged, this, [this] {
            if (!changingForm)
                fillSuggestions(true);
        });
        connect(checkList, &QComboBox::currentIndexChanged, this, [this] { editCheck(); });
        connect(suggestions, &QComboBox::currentIndexChanged, this, [this](int index) {
            applySuggestion->setEnabled(index >= 0);
        });
        connect(applySuggestion, &QPushButton::clicked, this, [this] { useSuggestedWorkload(); });
        for (auto *field : {id, selector->lineEdit(), executable, guide, dependencies, browsers})
            connect(field, &QLineEdit::textEdited, this, [this] { markFormEdited(); });
        connect(adapter, &QComboBox::activated, this, [this] { markFormEdited(); });
        connect(selector, &QComboBox::activated, this, [this] { markFormEdited(); });
        connect(blank, &QPushButton::clicked, this, [this] {
            checkList->setCurrentIndex(0);
            editCheck();
        });
        connect(update, &QPushButton::clicked, this, [this] { storeCheck(); });
        connect(remove, &QPushButton::clicked, this, [this] { removeCheck(); });
        connect(exeBrowse, &QPushButton::clicked, this, [this] {
            browseFile(executable, txt("Select a local executable", "Chọn tệp thực thi cục bộ"));
        });
        connect(guideBrowse, &QPushButton::clicked, this, [this] {
            if (selected.path.isEmpty())
                return;
            const QString chosen = QFileDialog::getOpenFileName(page, txt("Select an owner guide", "Chọn hướng dẫn chủ sở hữu"),
                selected.path, txt("Markdown documents (*.md)", "Tài liệu Markdown (*.md)"));
            if (localPath(chosen) && within(selected.path, chosen)) {
                guide->setText(QDir(selected.path).relativeFilePath(chosen));
                markFormEdited();
            }
        });
        connect(dependencyBrowse, &QPushButton::clicked, this, [this] { browseDirectory(dependencies); });
        connect(browserBrowse, &QPushButton::clicked, this, [this] { browseDirectory(browsers); });
        connect(load, &QPushButton::clicked, this, [this] {
            const QString chosen = QFileDialog::getOpenFileName(page, txt("Open an existing product profile", "Mở hồ sơ sản phẩm hiện có"),
                selected.profile, txt("JSON profiles (*.json)", "Hồ sơ JSON (*.json)"));
            if (!chosen.isEmpty())
                loadProfile(chosen);
        });
        connect(validate, &QPushButton::clicked, this, [this] { inspectProfile(false); });
        connect(preview, &QPushButton::clicked, this, [this] { inspectProfile(true); });
        connect(save, &QPushButton::clicked, this, [this] { saveProfile(); });
        applyLanguage(vietnamese);
        refreshTools();
    }

    QString txt(const char *en, const char *vi) const { return trText(vietnamese, en, vi); }

    void setRepository(const WorkspaceRepository &repository)
    {
        if (samePath(selected.path, repository.path) && selected.revision == repository.revision && selected.profile == repository.profile)
            return;
        const QString worktreeKey = selected.path + '\n' + selected.revision;
        if (!selected.path.isEmpty() && !checks.isEmpty())
            drafts[worktreeKey] = checks;
        const bool different = !samePath(selected.path, repository.path) || selected.revision != repository.revision;
        selected = repository;
        invalidate();
        history = {};
        if (different) {
            const QString key = selected.path + '\n' + selected.revision;
            checks = drafts.value(key);
            if (checks.isEmpty() && !selected.profile.isEmpty())
                loadProfile(selected.profile);
        } else if (!selected.profile.isEmpty() && checks.isEmpty()) {
            loadProfile(selected.profile);
        }
        refreshBinding();
        refreshChecks();
        refreshTools();
        inspectHistory();
    }

    void browseFile(QLineEdit *editor, const QString &title)
    {
        const QString chosen = QFileDialog::getOpenFileName(page, title, editor->text());
        if (localPath(chosen)) {
            editor->setText(QDir::toNativeSeparators(chosen));
            markFormEdited();
        }
    }

    void browseDirectory(QLineEdit *editor)
    {
        const QString chosen = QFileDialog::getExistingDirectory(page,
            txt("Select an existing local directory", "Chọn thư mục cục bộ hiện có"),
            editor->text().isEmpty() ? selected.path : editor->text());
        if (localPath(chosen)) {
            editor->setText(QDir::toNativeSeparators(chosen));
            markFormEdited();
        }
    }

    QString configuredPath(const ToolDefinition &tool) const
    {
        return settings.value("workspace/tools/" + QString::fromLatin1(tool.id)).toString();
    }

    QString effective(const ToolDefinition &tool) const
    {
        return toolObservation.paths.value(QString::fromLatin1(tool.id));
    }

    int toolRow() const
    {
        const QModelIndex current = toolTable->currentIndex();
        return current.isValid() ? toolProxy->mapToSource(current).row() : -1;
    }

    bool ready(const ToolDefinition &tool) const
    {
        for (const auto &value : checks) {
            const auto check = value.toObject();
            const QString identifier = check.value("id").toString();
            if (check.value("adapter").toString() == tool.adapter &&
                samePath(check.value("executable").toString(), effective(tool)) && readyChecks.contains(identifier))
                return true;
        }
        return false;
    }

    static QString executionEvidence(const ToolDefinition &tool, const QJsonArray &history, const QJsonArray &checks,
                                     const QString &revision, const QString &storage, QHash<QString, QJsonObject> &reports)
    {
        for (const auto &value : history) {
            const auto run = value.toObject();
            for (const auto &candidate : checks) {
                const auto check = candidate.toObject();
                if (check.value("adapter").toString() == tool.adapter &&
                    check.value("id") == run.value("checkId") &&
                    revision == run.value("revision").toString() &&
                    (run.value("status").toString() == "PASS" || run.value("status").toString() == "FAIL")) {
                    const QString reportPath = run.value("reportPath").toString();
                    if (!within(storage, reportPath))
                        continue;
                    if (!reports.contains(reportPath)) reports.insert(reportPath, readObject(reportPath, 256 * 1024));
                    const auto provenance = reports.value(reportPath).value("provenance").toObject();
                    const auto command = provenance.value("commands").toArray();
                    if (!command.isEmpty() && samePath(command.first().toObject().value("executable").toString(),
                                                        check.value("executable").toString()))
                        return run.value("status").toString() + "  •  " + run.value("runId").toString();
                }
            }
        }
        return {};
    }

    QString toolVersion(const ToolDefinition &tool) const
    {
        const QString package = packageTool(QString::fromLatin1(tool.id));
        if (!package.isEmpty() && !selected.path.isEmpty())
            return toolObservation.versions.value(package);
        const auto versionRecord = versions.value(QString::fromLatin1(tool.id));
        return samePath(versionRecord.first, effective(tool)) ? versionRecord.second : QString{};
    }

    struct ToolObservation {
        QHash<QString, QString> paths, automatic, versions, evidence;
        QHash<QString, QStringList> selectors;
        QSet<QString> packages, references;
        QString guide, cargoDependencies, nodeDependencies;
    };

    void refreshTools(bool force = false)
    {
        QHash<QString, QString> bindings;
        for (const auto &tool : definitions) bindings.insert(tool.id, configuredPath(tool));
        if (!force && toolRepository.path == selected.path && toolRepository.revision == selected.revision
            && toolBindings == bindings && toolHistory == history && toolChecks == checks && (toolRead || toolObserved)) {
            paintTools();
            return;
        }
        if (toolRead) {
            toolRead->cancel();
            toolRead->deleteLater();
        }
        if (toolRepository.path != selected.path || toolRepository.revision != selected.revision) {
            toolObservation = {};
            toolObserved = false;
            refreshWorkloads();
        }
        toolRepository = selected;
        toolBindings = bindings;
        toolHistory = history;
        toolChecks = checks;
        auto observed = std::make_shared<ToolObservation>();
        DashboardCommand request;
        request.loading = DashboardLoad::Background;
        request.timeoutMs = 12000;
        request.preflight = [observed, bindings, history = history, checks = checks, repository = selected, connection = connection] {
            const QDir repo(repository.path);
            const auto storage = verificationStorage(connection);
            QHash<QString, QJsonObject> reports;
            QHash<QString, QString> detected;
            const auto referenceRoot = QDir(QFileInfo(QFileInfo(connection.repository).absolutePath()).absolutePath()).filePath("TOOLS");
            for (const auto &tool : definitions) {
                const QString name = QString::fromLatin1(tool.id);
                const QString program = QString::fromLatin1(tool.program);
                if (!detected.contains(program)) detected.insert(program, detectRegistryTool(tool));
                observed->automatic.insert(name, detected.value(program));
                const auto bound = bindings.value(name);
                observed->paths.insert(name, bound.isEmpty() ? detected.value(program) : localExecutable(bound));
                const auto package = packageTool(name);
                if (!package.isEmpty() && !repository.path.isEmpty()) {
                    const auto manifest = repo.filePath("node_modules/" + package + "/package.json");
                    if (QFileInfo(manifest).isFile()) {
                        observed->packages.insert(package);
                        observed->versions.insert(package, readObject(manifest).value("version").toString());
                    }
                }
                observed->selectors.insert(tool.adapter, selectorSuggestions(repository.path, tool.adapter));
                observed->evidence.insert(name, executionEvidence(tool, history, checks, repository.revision, storage, reports));
                if (*tool.reference && QFileInfo(QDir(referenceRoot).filePath(tool.reference)).isDir())
                    observed->references.insert(name);
            }
            if (!repository.path.isEmpty()) {
                for (const auto *name : {"docs/en/verification.md", "docs/en/contributing/verification.md",
                                         "docs/en/development/verification.md", "AGENTS.md"}) {
                    if (!QFileInfo(repo.filePath(name)).isFile()) continue;
                    observed->guide = QString::fromLatin1(name);
                    break;
                }
                observed->nodeDependencies = localDirectory(repo.filePath("node_modules"));
            }
            auto cargoHome = qEnvironmentVariable("CARGO_HOME");
            if (cargoHome.isEmpty()) cargoHome = QDir::home().filePath(".cargo");
            observed->cargoDependencies = localDirectory(cargoHome);
            return QString{};
        };
        toolRead = new DashboardProcess(std::move(request), this);
        connect(toolRead, &DashboardProcess::completed, this, [this, observed, request = toolRead](const auto &result) {
            request->deleteLater();
            if (request != toolRead) return;
            toolRead.clear();
            if (result.failure != DashboardCommandResult::Failure::None) {
                toolInfo->setPlainText(txt("Tool discovery could not finish. Scan again to refresh the results.",
                                           "Không thể dò xong công cụ. Quét lại để làm mới kết quả."));
                return;
            }
            toolObservation = std::move(*observed);
            toolObserved = true;
            refreshWorkloads();
            const auto choice = selector->currentText();
            const QSignalBlocker selectorSignals(selector);
            fillSuggestions(false);
            selector->setEditText(choice);
            paintTools();
        });
        if (!toolObserved) paintTools();
    }

    void paintTools()
    {
        const int previous = toolRow();
        QList<QStringList> rows;
        for (const auto &tool : definitions) {
            const QString id = QString::fromLatin1(tool.id);
            const QString path = effective(tool);
            const bool hasBinding = !configuredPath(tool).isEmpty();
            const bool available = !path.isEmpty() || (hasBinding && !toolObservation.automatic.value(id).isEmpty());
            const QString package = packageTool(id);
            const bool packageInstalled = package.isEmpty() || toolObservation.packages.contains(package);
            const QString evidence = toolObservation.evidence.value(id);
            const QString configuration = !hasBinding ? txt("Automatic", "Tự phát hiện")
                : (path.isEmpty() ? txt("Invalid path", "Đường dẫn không hợp lệ") : txt("Configured", "Đã cấu hình"));
            rows.append({QString::fromLatin1(tool.name), !toolObserved ? txt("Detecting…", "Đang dò…") : available && packageInstalled
                            ? txt("Detected", "Đã phát hiện") : txt("Unavailable", "Không khả dụng"),
                        configuration,
                        !*tool.adapter ? txt("Separate workflow", "Luồng riêng") :
                            (ready(tool) ? txt("Ready", "Sẵn sàng") : txt("Unconfirmed", "Chưa xác nhận")),
                        evidence.isEmpty() ? txt("No run recorded", "Chưa ghi nhận lượt chạy") : evidence,
                        toolVersion(tool), QDir::toNativeSeparators(path)});
        }
        toolModel->setRows(std::move(rows));
        const auto index = toolProxy->mapFromSource(toolModel->index(qMax(previous, 0), 0));
        if (index.isValid())
            toolTable->setCurrentIndex(index);
        showTool();
    }

    void showTool()
    {
        const int row = toolRow();
        toolBrowse->setEnabled(row >= 0);
        repair->setEnabled(row >= 0);
        version->setEnabled(row >= 0 && !effective(definitions[row]).isEmpty());
        useTool->setEnabled(row >= 0 && *definitions[row].adapter && !selected.path.isEmpty());
        if (row < 0) {
            toolInfo->setPlainText(txt("Select a local tool to inspect prerequisites and configuration.",
                                       "Chọn công cụ cục bộ để xem điều kiện và cấu hình."));
            return;
        }
        const auto &tool = definitions[row];
        QStringList lines{QString::fromLatin1(tool.name), QDir::toNativeSeparators(effective(tool)),
                          txt(tool.needs, tool.needsVi)};
        if (effective(tool).isEmpty() && !configuredPath(tool).isEmpty())
            lines << txt("The configured path is unavailable. Use Repair path to select an installed copy.",
                         "Đường dẫn đã cấu hình không khả dụng. Dùng Sửa đường dẫn để chọn công cụ đã cài.")
                  << QDir::toNativeSeparators(configuredPath(tool));
        if (!*tool.adapter) {
            lines << txt("Use the repository owner's verified workflow and prerequisites. A Dashboard executable adapter is unavailable.",
                         "Dùng quy trình và các điều kiện đã được chủ kho xác nhận. Dashboard chưa có adapter thực thi cho công cụ này.");
        } else if (!ready(tool)) {
            lines << txt("Open Product Profiles to select an owner workload, then validate and preview its exact command.",
                         "Mở Hồ sơ sản phẩm để chọn tác vụ của chủ kho, sau đó xác minh và xem trước lệnh chính xác.");
        }
        const QString repositoryParent = QFileInfo(connection.repository).absolutePath();
        const QString referenceRoot = QDir(QFileInfo(repositoryParent).absolutePath()).filePath("TOOLS");
        if (toolObservation.references.contains(tool.id))
            lines << txt("Local source reference", "Nguồn tham khảo cục bộ") + "  •  "
                + QDir::toNativeSeparators(QDir(referenceRoot).filePath(tool.reference));
        const QString error = toolErrors.value(QString::fromLatin1(tool.id));
        if (!error.isEmpty())
            lines << error;
        toolInfo->setPlainText(lines.join('\n'));
    }

    void configureTool(bool restore)
    {
        const int row = toolRow();
        if (row < 0)
            return;
        const auto &tool = definitions[row];
        QString path;
        if (restore) {
            path = toolObservation.automatic.value(tool.id);
        } else {
            path = localExecutable(QFileDialog::getOpenFileName(page, txt("Select the installed tool", "Chọn công cụ đã cài"), effective(tool)));
            if (path.isEmpty())
                return;
        }
        const QString toolId = QString::fromLatin1(tool.id);
        if (!path.isEmpty() && QFileInfo(path).fileName() != QString::fromLatin1(tool.program) + suffix) {
            toolErrors[toolId] = txt("The executable filename does not match this tool.",
                                    "Tên tệp thực thi không khớp với công cụ.");
            showTool();
            return;
        }
        if (path.isEmpty())
            settings.remove("workspace/tools/" + toolId);
        else
            settings.setValue("workspace/tools/" + toolId, path);
        settings.sync();
        versions.remove(toolId);
        toolErrors.remove(toolId);
        invalidate();
        refreshTools();
    }

    void validateTool()
    {
        const int row = toolRow();
        if (row < 0)
            return;
        const auto &tool = definitions[row];
        const QString toolId = QString::fromLatin1(tool.id);
        const QString path = effective(tool);
        if (path.isEmpty())
            return;
        const QString package = packageTool(toolId);
        if (!package.isEmpty()) {
            toolErrors[toolId] = toolVersion(tool).isEmpty()
                ? txt("This checkout has no existing package metadata for this tool.",
                      "Checkout này không có metadata gói hiện có cho công cụ.")
                : txt("Read the installed package version. Check the selected profile to establish readiness.",
                      "Đã đọc phiên bản gói cục bộ. Kiểm tra hồ sơ đã chọn để xác nhận khả năng chạy.");
            showTool();
            return;
        }
        toolErrors[toolId] = txt("Reading executable version…", "Đang đọc phiên bản công cụ…");
        showTool();
        observeCommand(this, path, {"--version"}, QDir::homePath(), readEnvironment(), {}, 7000, 8192,
            [this, toolId, path](CommandReply reply) {
                if (reply.exitCode == 0 && reply.error.isEmpty()) {
                    const auto text = QString::fromUtf8(reply.output.isEmpty() ? reply.diagnostics : reply.output).trimmed();
                    versions[toolId] = {path, text.section('\n', 0, 0).left(250)};
                    toolErrors.remove(toolId);
                } else {
                    toolErrors[toolId] = outputError(reply);
                }
                refreshTools();
            });
    }

    void fillSuggestions(bool populate)
    {
        const QString key = adapter->currentData().toString();
        const QSignalBlocker block(selector);
        selector->clear();
        selector->addItems(toolObservation.selectors.value(key));
        if (populate) {
            for (const auto &tool : definitions) {
                if (key == tool.adapter) {
                    executable->setText(QDir::toNativeSeparators(effective(tool)));
                    break;
                }
            }
            guide->setText(toolObservation.guide);
            const auto dependency = key == "cargo-test" || key == "clippy"
                ? toolObservation.cargoDependencies : toolObservation.nodeDependencies;
            dependencies->setText(QDir::toNativeSeparators(dependency));
        }
        browserLabel->setVisible(key == "playwright");
        browsers->parentWidget()->setVisible(key == "playwright");
    }

    void useSuggestedWorkload()
    {
        const auto entry = suggestions->currentData().toStringList();
        if (entry.size() != 2) return;
        checkList->setCurrentIndex(0);
        editCheck();
        adapter->setCurrentIndex(adapter->findData(entry.first()));
        fillSuggestions(true);
        selector->setCurrentText(entry.last());
        auto checkId = entry.join('-');
        checkId.replace(QRegularExpression("[^a-zA-Z0-9_.:-]"), "-");
        id->setText(checkId.left(80));
        markFormEdited();
        profileStatus->setText(executable->text().isEmpty()
            ? txt("The suggested workload needs an executable from Tool Registry. Configure its adapter tool, then reload the suggestion.",
                  "Tác vụ đề xuất cần tệp thực thi từ danh mục công cụ. Cấu hình công cụ cho adapter rồi nạp lại gợi ý.")
            : txt("Review the draft and store the check. Validate and preview it against the pinned commit before saving.",
                  "Rà soát bản nháp và lưu phép kiểm. Xác minh và xem trước theo commit đã ghim trước khi lưu hồ sơ."));
    }

    void refreshWorkloads()
    {
        suggestions->clear();
        if (exactRevision(selected.revision)) {
            for (const auto &tool : definitions) {
                const auto key = QString::fromLatin1(tool.adapter);
                for (const auto &workload : toolObservation.selectors.value(key))
                    suggestions->addItem(QString::fromLatin1(tool.name) + " · " + workload, QStringList{key, workload});
            }
        }
        suggestions->setPlaceholderText(txt("Choose a repository workload", "Chọn tác vụ phát hiện từ kho mã"));
        suggestions->setCurrentIndex(suggestions->count() ? 0 : -1);
        suggestions->setEnabled(suggestions->count() > 0);
        applySuggestion->setEnabled(suggestions->currentIndex() >= 0);
    }

    void refreshBinding()
    {
        refreshWorkloads();
        binding->setText(exactRevision(selected.revision)
            ? QDir::toNativeSeparators(selected.path) + "  •  " + selected.revision
            : txt("Select a validated repository and exact revision in Repositories.",
                  "Chọn kho mã đã xác minh và revision chính xác trong Kho mã."));
    }

    void invalidProfile(const QString &message)
    {
        profileStatus->setText(message);
    }

    void invalidate()
    {
        verifiedDraft.clear();
        readyChecks.clear();
        ++profileGeneration;
        checking = false;
        updateActions();
    }

    void refreshChecks(int position = 0)
    {
        const QSignalBlocker blocker(checkList);
        checkList->clear();
        checkList->addItem(txt("New check", "Phép kiểm mới"));
        for (const auto &check : checks)
            checkList->addItem(check.toObject().value("id").toString());
        checkList->setCurrentIndex(qBound(0, position, int(checks.size())));
        editCheck();
        updateActions();
    }

    void editCheck()
    {
        if (changingForm)
            return;
        const int position = checkList->currentIndex() - 1;
        changingForm = true;
        if (position < 0) {
            id->clear();
            fillSuggestions(true);
            browsers->clear();
        } else {
            const auto check = checks.at(position).toObject();
            adapter->setCurrentIndex(adapter->findData(check.value("adapter").toString()));
            fillSuggestions(false);
            id->setText(check.value("id").toString());
            selector->setEditText(check.value("selector").toString());
            executable->setText(QDir::toNativeSeparators(check.value("executable").toString()));
            guide->setText(check.value("ownerGuide").toString());
            dependencies->setText(QDir::toNativeSeparators(check.value("dependencyRoot").toString()));
            browsers->setText(QDir::toNativeSeparators(check.value("browserRoot").toString()));
        }
        changingForm = false;
        formDirty = false;
        updateActions();
    }

    void markFormEdited()
    {
        formDirty = true;
        invalidProfile(txt("Store the edited check before validating or saving the profile.",
                           "Lưu phép kiểm đã sửa vào bản nháp trước khi xác minh hoặc lưu hồ sơ."));
        updateActions();
    }

    void updateActions()
    {
        const bool bound = exactRevision(selected.revision);
        const bool selectedCheck = checkList->currentIndex() > 0;
        update->setEnabled(bound && !checking);
        remove->setEnabled(selectedCheck && !checking);
        checkList->setEnabled(bound && !checking);
        load->setEnabled(bound && !checking);
        validate->setEnabled(bound && !formDirty && !checks.isEmpty() && !checking);
        preview->setEnabled(bound && !formDirty && selectedCheck && !checks.isEmpty() && !checking);
        save->setEnabled(bound && !formDirty && !verifiedDraft.isEmpty() && !readyChecks.isEmpty() && !checking);
    }

    void storeCheck()
    {
        const int position = checkList->currentIndex() - 1;
        const QString key = adapter->currentData().toString();
        const QString target = selector->currentText().trimmed();
        QString checkId = id->text().trimmed();
        if (checkId.isEmpty()) {
            QString slug = target;
            slug.replace(QRegularExpression("[^A-Za-z0-9_.:-]"), "-");
            checkId = (key + ':' + slug).left(80);
        }
        const QRegularExpression identifiers("\\A[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}\\z");
        const QRegularExpression relative("\\A[A-Za-z0-9_@][A-Za-z0-9_@.-]*(?:/[A-Za-z0-9_@][A-Za-z0-9_@.-]*)*\\.md\\z");
        const QString program = localExecutable(executable->text().trimmed());
        const QString ownerGuide = QDir::fromNativeSeparators(guide->text().trimmed());
        if (key.isEmpty() || target.isEmpty() || !identifiers.match(checkId).hasMatch() ||
            !relative.match(ownerGuide).hasMatch() || program.isEmpty() || (position < 0 && checks.size() >= 24)) {
            invalidProfile(txt("Select an adapter, selector, existing executable and repository-relative Markdown guide. The limit is 24 checks.",
                               "Chọn adapter, selector, tệp thực thi hiện có và hướng dẫn Markdown tương đối trong repo. Tối đa 24 phép kiểm."));
            return;
        }
        for (int i = 0; i < checks.size(); ++i) {
            if (i != position && checks.at(i).toObject().value("id").toString().compare(checkId, Qt::CaseInsensitive) == 0) {
                invalidProfile(txt("Use a distinct check ID.", "Dùng ID phép kiểm khác."));
                return;
            }
        }
        QJsonObject check{{"id", checkId}, {"adapter", key}, {"selector", target},
                          {"executable", QDir::toNativeSeparators(program)}, {"ownerGuide", ownerGuide}};
        const QString dependency = dependencies->text().trimmed();
        const QString browser = browsers->text().trimmed();
        if (!dependency.isEmpty())
            check.insert("dependencyRoot", QDir::toNativeSeparators(dependency));
        if (key == "playwright" && !browser.isEmpty())
            check.insert("browserRoot", QDir::toNativeSeparators(browser));
        if (position < 0)
            checks.append(check);
        else
            checks.replace(position, check);
        invalidate();
        refreshChecks(position < 0 ? int(checks.size()) : position + 1);
        invalidProfile(txt("Updated the draft. Validate against the committed repository before saving.",
                           "Đã cập nhật bản nháp. Xác minh với commit của kho mã trước khi lưu."));
    }

    void removeCheck()
    {
        const int row = checkList->currentIndex() - 1;
        if (row >= 0) {
            checks.removeAt(row);
            invalidate();
            refreshChecks();
        }
    }

    QByteArray profileBytes() const
    {
        return QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"repository", QDir::toNativeSeparators(selected.path)},
                                         {"revision", selected.revision}, {"checks", checks}}).toJson(QJsonDocument::Indented);
    }

    void loadProfile(const QString &path)
    {
        const auto document = readObject(path);
        const QJsonArray candidate = document.value("checks").toArray();
        if (document.value("schemaVersion").toInt() != 1 || !samePath(document.value("repository").toString(), selected.path) ||
            document.value("revision").toString() != selected.revision || candidate.isEmpty() || candidate.size() > 24) {
            invalidProfile(txt("The local profile does not match this repository and exact revision.",
                               "Hồ sơ cục bộ không khớp kho mã và revision đã chọn."));
            return;
        }
        checks = candidate;
        invalidate();
        refreshChecks();
        invalidProfile(txt("Profile loaded. Use Validate to review current prerequisites.",
                           "Đã đọc hồ sơ. Dùng Xác minh để kiểm tra điều kiện hiện tại."));
    }

    void engine(const QString &operation, const QString &profilePath, const QJsonObject &request,
                std::function<void(QJsonObject, QString)> callback)
    {
        inspectVerification(this, connection, selected, operation, profilePath, request, std::move(callback));
    }

    void inspectHistory()
    {
        if (!exactRevision(selected.revision))
            return;
        const QString repository = selected.path;
        const QString revision = selected.revision;
        engine("History", {}, {}, [this, repository, revision](const QJsonObject &response, const QString &) {
            if (!samePath(selected.path, repository) || selected.revision != revision || response.value("status") != "PASS")
                return;
            history = response.value("result").toObject().value("runs").toArray();
            refreshTools();
        });
    }

    void inspectProfile(bool command)
    {
        const QByteArray bytes = profileBytes();
        const QString directory = profileStorage(connection);
        if (bytes.size() > 64 * 1024 || directory.isEmpty()) {
            invalidProfile(txt("The profile exceeds its size limit or approved local profile storage is unavailable.",
                               "Hồ sơ vượt giới hạn dung lượng hoặc vùng lưu cục bộ được duyệt không khả dụng."));
            return;
        }
        const auto draft = std::make_shared<QTemporaryDir>(QDir(directory).filePath("preview-XXXXXX"));
        if (!draft->isValid()) {
            invalidProfile(txt("Could not prepare the profile draft.", "Không thể chuẩn bị bản nháp hồ sơ."));
            return;
        }
        const auto draftPath = draft->filePath("profile.json");
        QSaveFile file(draftPath);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            invalidProfile(txt("Could not prepare the profile draft.", "Không thể chuẩn bị bản nháp hồ sơ."));
            return;
        }
        QJsonObject request;
        if (command)
            request.insert("checkId", checkList->currentText());
        const auto generation = ++profileGeneration;
        checking = true;
        updateActions();
        invalidProfile(txt("Checking the exact approved source and local prerequisites…",
                           "Đang kiểm tra nguồn chính xác đã duyệt và điều kiện cục bộ…"));
        engine(command ? "Preview" : "Discover", draftPath, request,
            [this, draft, generation, command, bytes](const QJsonObject &response, const QString &error) {
                if (profileGeneration != generation)
                    return;
                checking = false;
                if (!error.isEmpty() || response.value("status") != "PASS") {
                    invalidProfile(error.isEmpty() ? response.value("reason").toString() : error);
                    previewText->setPlainText(QString::fromUtf8(QJsonDocument(response).toJson(QJsonDocument::Indented)));
                    updateActions();
                    return;
                }
                const auto result = response.value("result").toObject();
                previewText->setPlainText(QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Indented)));
                if (command) {
                    invalidProfile(txt("Command preview is ready for review. Execution is authorized in Testing or Benchmark.",
                                       "Có thể rà soát bản xem trước lệnh. Cho phép thực thi trong Kiểm thử hoặc Benchmark."));
                } else {
                    readyChecks.clear();
                    for (const auto &value : result.value("capabilities").toArray()) {
                        const auto capability = value.toObject();
                        if (capability.value("availability").toString() == "AVAILABLE")
                            readyChecks.insert(capability.value("id").toString());
                    }
                    verifiedDraft = bytes;
                    invalidProfile(readyChecks.isEmpty()
                        ? txt("Profile structure is valid. See prerequisites for the blocked checks.",
                              "Cấu trúc hồ sơ hợp lệ. Xem điều kiện của các phép kiểm đang bị chặn.")
                        : txt("%1 check(s) are ready for command preview. No workload has run.",
                              "%1 phép kiểm có thể xem trước lệnh. Chưa có workload nào được chạy.").arg(readyChecks.size()));
                    refreshTools();
                }
                updateActions();
            });
    }

    void saveProfile()
    {
        const QByteArray bytes = profileBytes();
        if (verifiedDraft != bytes || readyChecks.isEmpty())
            return;
        if (QMessageBox::question(page, txt("Associate reviewed profile", "Gắn hồ sơ đã rà soát"),
            txt("Associate these reviewed checks with the exact repository revision?",
                "Gắn các phép kiểm đã rà soát với revision chính xác của kho mã?")) != QMessageBox::Yes)
            return;
        const QString storage = profileStorage(connection);
        if (storage.isEmpty()) {
            invalidProfile(txt("Local profile storage is unavailable.", "Vùng lưu hồ sơ cục bộ không khả dụng."));
            return;
        }
        const QString digest = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        const QString path = QDir(storage).filePath("profile-" + digest + ".json");
        if (QFileInfo(path).isSymLink()) {
            invalidProfile(txt("The target profile path is a symbolic link.", "Đường dẫn hồ sơ đích là liên kết tượng trưng."));
            return;
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            invalidProfile(txt("Could not save the reviewed local profile.", "Không thể lưu hồ sơ cục bộ đã rà soát."));
            return;
        }
        selected.profile = path;
        emit page->profileSaved(selected.path, path);
        invalidProfile(txt("Reviewed profile saved and selected for this repository.", "Đã lưu và chọn hồ sơ đã rà soát cho kho mã."));
    }

    void applyLanguage(bool vi)
    {
        vietnamese = vi;
        tabs->setTabText(0, txt("Installed tools", "Công cụ đã cài"));
        tabs->setTabText(1, txt("Product profile editor", "Soạn hồ sơ sản phẩm"));
        toolSearch->setPlaceholderText(txt("Filter tool, path or readiness", "Lọc công cụ, đường dẫn hoặc khả năng chạy"));
        toolSearch->setAccessibleName(toolSearch->placeholderText());
        scan->setText(txt("Scan", "Quét"));
        refresh->setText(txt("Refresh", "Làm mới"));
        toolBrowse->setText(txt("Configure…", "Cấu hình…"));
        repair->setText(txt("Repair path", "Sửa đường dẫn"));
        version->setText(txt("Validate tool", "Xác minh công cụ"));
        listLabel->setText(txt("Profile checks", "Các phép kiểm"));
        adapterLabel->setText(txt("Supported adapter", "Adapter hỗ trợ"));
        idLabel->setText(txt("Check ID", "ID phép kiểm"));
        selectorLabel->setText(txt("Workload selector", "Selector workload"));
        executableLabel->setText(txt("Executable", "Tệp thực thi"));
        guideLabel->setText(txt("Owner guide", "Hướng dẫn chủ sở hữu"));
        dependencyLabel->setText(txt("Local dependencies", "Phụ thuộc cục bộ"));
        browserLabel->setText(txt("Browser cache", "Trình duyệt cục bộ"));
        for (auto *button : {exeBrowse, guideBrowse, dependencyBrowse, browserBrowse})
            button->setText(txt("Browse…", "Duyệt…"));
        update->setText(txt("Store check", "Lưu phép kiểm"));
        remove->setText(txt("Remove check", "Bỏ phép kiểm"));
        blank->setText(txt("New check", "Phép kiểm mới"));
        load->setText(txt("Open…", "Mở…"));
        validate->setText(txt("Validate", "Xác minh"));
        preview->setText(txt("Preview command", "Xem trước lệnh"));
        applySuggestion->setText(txt("Use suggestion", "Dùng gợi ý"));
        useTool->setText(txt("Open Product Profiles", "Mở hồ sơ sản phẩm"));
        save->setText(txt("Save reviewed profile", "Lưu hồ sơ đã rà soát"));
        toolModel->setHeaders({txt("Tool", "Công cụ"), txt("Installed", "Đã cài"), txt("Configuration", "Cấu hình"),
                                txt("Workload readiness", "Khả năng chạy"), txt("Execution evidence", "Bằng chứng thực thi"),
                                txt("Version", "Phiên bản"), txt("Executable", "Tệp thực thi")});
        const auto chosen = adapter->currentData().toString();
        const QSignalBlocker adapterBlock(adapter);
        adapter->clear();
        for (const auto &tool : definitions) {
            if (*tool.adapter)
                adapter->addItem(QString::fromLatin1(tool.name), QString::fromLatin1(tool.adapter));
        }
        if (!chosen.isEmpty())
            adapter->setCurrentIndex(adapter->findData(chosen));
        refreshBinding();
        if (checkList->count() == 0)
            refreshChecks();
        else
            checkList->setItemText(0, txt("New check", "Phép kiểm mới"));
        refreshTools();
    }

    ToolsWorkspace *page;
    DashboardConnection connection;
    QSettings &settings;
    bool vietnamese;
    WorkspaceRepository selected;
    QHash<QString, QJsonArray> drafts;
    QHash<QString, QPair<QString, QString>> versions;
    QHash<QString, QString> toolErrors;
    QJsonArray checks;
    QJsonArray history;
    ToolObservation toolObservation;
    WorkspaceRepository toolRepository;
    QHash<QString, QString> toolBindings;
    QJsonArray toolHistory, toolChecks;
    QPointer<DashboardProcess> toolRead;
    bool toolObserved = false;
    QSet<QString> readyChecks;
    QByteArray verifiedDraft;
    qsizetype profileGeneration = 0;
    bool checking = false;
    bool changingForm = false;
    bool formDirty = false;

    RegistryModel *toolModel = nullptr;
    QSortFilterProxyModel *toolProxy = nullptr;
    QTableView *toolTable = nullptr;
    QTabWidget *tabs = nullptr;
    QPlainTextEdit *toolInfo = nullptr;
    QPlainTextEdit *previewText = nullptr;
    QLabel *binding = nullptr;
    QLabel *profileStatus = nullptr;
    QComboBox *suggestions = nullptr;
    QPushButton *applySuggestion = nullptr;
    QPushButton *useTool = nullptr;
    QLabel *listLabel = nullptr;
    QLabel *adapterLabel = nullptr;
    QLabel *selectorLabel = nullptr;
    QLabel *idLabel = nullptr;
    QLabel *executableLabel = nullptr;
    QLabel *guideLabel = nullptr;
    QLabel *dependencyLabel = nullptr;
    QLabel *browserLabel = nullptr;
    QLineEdit *toolSearch = nullptr;
    QLineEdit *id = nullptr;
    QLineEdit *executable = nullptr;
    QLineEdit *guide = nullptr;
    QLineEdit *dependencies = nullptr;
    QLineEdit *browsers = nullptr;
    QComboBox *checkList = nullptr;
    QComboBox *adapter = nullptr;
    QComboBox *selector = nullptr;
    QPushButton *scan = nullptr;
    QPushButton *refresh = nullptr;
    QPushButton *toolBrowse = nullptr;
    QPushButton *repair = nullptr;
    QPushButton *version = nullptr;
    QPushButton *exeBrowse = nullptr;
    QPushButton *guideBrowse = nullptr;
    QPushButton *dependencyBrowse = nullptr;
    QPushButton *browserBrowse = nullptr;
    QPushButton *update = nullptr;
    QPushButton *remove = nullptr;
    QPushButton *blank = nullptr;
    QPushButton *load = nullptr;
    QPushButton *validate = nullptr;
    QPushButton *preview = nullptr;
    QPushButton *save = nullptr;
};

ToolsWorkspace::ToolsWorkspace(const DashboardConnection &connection, QSettings &settings, bool vietnamese, QWidget *parent)
    : QWidget(parent), state_(std::make_unique<State>(this, connection, settings, vietnamese))
{
}

ToolsWorkspace::~ToolsWorkspace() = default;

void ToolsWorkspace::setRepository(const WorkspaceRepository &repository) { state_->setRepository(repository); }
void ToolsWorkspace::showProfiles() { state_->tabs->setCurrentIndex(1); }
void ToolsWorkspace::retranslate(bool vietnamese) { state_->applyLanguage(vietnamese); }
