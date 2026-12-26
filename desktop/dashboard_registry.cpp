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
    const auto prefix = root.endsWith('/') ? root : root + '/';
    return !root.isEmpty() && (samePath(root, path) || QDir::fromNativeSeparators(path).startsWith(prefix, pathCase));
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

bool confirmedAbsent(const QString &path)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(QFileInfo(path).filesystemFilePath(), error);
    return status.type() == std::filesystem::file_type::not_found &&
        (!error || error == std::errc::no_such_file_or_directory);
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

QString toolchainsClient()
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

DashboardProcess *observeCommand(QObject *context, const QString &executable, const QStringList &arguments,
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

namespace {

class RepositoryListModel final : public DashboardTableRows {
public:
    enum Column { Name, Path, Branch, Head, State, Upstream, Manifests, Profile, VerificationState, ColumnCount };
    explicit RepositoryListModel(QObject *parent) : DashboardTableRows(Path, parent) {}

    void setInk(const QColor &ink) {
        repositoryIcon = dashboardOutlineIcon(DashboardGlyph::Repository, ink);
        if (rowCount()) emit dataChanged(index(0, Name), index(rowCount() - 1, Name), {Qt::DecorationRole});
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid()) return {};
        if (role == Qt::UserRole && (index.column() == State || index.column() == VerificationState))
            return DashboardTableRows::data(createIndex(index.row(), ColumnCount + (index.column() == VerificationState)), Qt::DisplayRole);
        if (role == Qt::ToolTipRole && index.column() == VerificationState) {
            const auto reason = DashboardTableRows::data(createIndex(index.row(), ColumnCount + 2), Qt::DisplayRole);
            if (!reason.toString().isEmpty()) return reason;
        }
        if (role == Qt::DecorationRole && index.column() == Name) return repositoryIcon;
        const auto value = DashboardTableRows::data(index, role);
        if (role == Qt::DisplayRole && index.column() == Head) return value.toString().left(10);
        return value;
    }
private:
    QIcon repositoryIcon;
};

class RepositoryFilter final : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setState(const QString &next) {
        if (state == next) return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
#endif
        state = next;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        endFilterChange(Direction::Rows);
#else
        invalidateFilter();
#endif
    }
protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override {
        const auto column = state == "verification-attention" ? RepositoryListModel::VerificationState : RepositoryListModel::State;
        const auto code = sourceModel()->index(row, column, parent).data(Qt::UserRole).toString();
        return (state.isEmpty() || code == state) && QSortFilterProxyModel::filterAcceptsRow(row, parent);
    }
private:
    QString state;
};

class RepositoryStatusCell final : public DashboardTableRowDelegate {
public:
    using DashboardTableRowDelegate::DashboardTableRowDelegate;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        QStyleOptionViewItem cell(option);
        initStyleOption(&cell, index);
        const auto title = cell.text;
        cell.text.clear();
        const auto *style = option.widget ? option.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, option.widget);
        const auto code = index.data(Qt::UserRole).toString();
        const bool dark = option.palette.color(QPalette::Base).lightness() < 128;
        QColor ink = option.palette.color(option.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text);
        if (code == "clean" || code == "ready") ink = dark ? QColor("#99edbb") : QColor("#08683b");
        else if (code == "modified" || code == "stale") ink = dark ? QColor("#ffce91") : QColor("#8e4505");
        else if (code == "unavailable" || code == "verification-attention") ink = dark ? QColor("#ffadb6") : QColor("#a12939");
        QColor fill = ink;
        fill.setAlpha(dark ? 36 : 24);
        const auto area = option.rect.adjusted(7, 2, -5, -2);
        const int h = qMin(area.height(), option.fontMetrics.height() + 4);
        const QRect badge(area.left(), area.center().y() - h / 2,
                          qMin(area.width(), option.fontMetrics.horizontalAdvance(title) + 14), h);
        if (badge.isEmpty()) return;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(fill);
        painter->drawRoundedRect(badge, h / 2.0, h / 2.0);
        painter->setPen(ink);
        painter->drawText(badge.adjusted(6, 0, -5, 0), Qt::AlignCenter,
                          option.fontMetrics.elidedText(title, Qt::ElideRight, badge.width() - 11));
        painter->restore();
    }
};

} // namespace

struct RepositoryWorkspace::State : QObject {
    struct Entry {
        WorkspaceRepository binding;
        QString pinned, identity, anchor, branch, head, upstream;
        QString error, revisionError, profileError;
        QStringList manifests;
        QDateTime observedAt;
        bool dirty = false;
        bool stale = false;

        QString problem() const {
            for (const auto &message : {error, revisionError, profileError})
                if (!message.isEmpty()) return message;
            return {};
        }

        WorkspaceRepository context() const {
            auto current = binding;
            if (!problem().isEmpty()) current.revision.clear();
            if (current.revision.isEmpty()) current.profile.clear();
            return current;
        }
    };
    struct Activation {
        QString path, expectedRevision;
        std::function<void(const QString &)> finished;
    };
    struct BindingEdit {
        QString path, pinned, profile;
        std::function<void(const QString &)> finished;
    };
    using Status = DashboardStatus::State;
    enum Detail { Identity, LocalPath, Scope, Branch, Head, Upstream, Manifests, ObservedAt, Verification, Profile, DetailCount };

    State(RepositoryWorkspace *parent, const DashboardConnection &source, QSettings &preferences, bool vi)
        : page(parent), connection(source), settings(preferences), vietnamese(vi)
    {
        page->setObjectName("repositoryWorkspace");

        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 3, 0, 0);
        layout->setSpacing(10);

        auto *toolbar = new DashboardControlRow;
        hint = note("repositoryDiscoveryRoot");
        hint->setWordWrap(false);
        hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        toolbar->addWidget(hint, 1);
        configure = action(toolbar, "repositoryConfigureRoot");
        refresh = action(toolbar, "repositoryRefresh");
        layout->addLayout(toolbar);

        auto *filters = new DashboardControlRow;
        search = new QLineEdit;
        search->setObjectName("repositorySearch");
        search->setClearButtonEnabled(true);
        searchIcon = search->addAction(QIcon{}, QLineEdit::LeadingPosition);
        filters->addWidget(search, 1);
        filterState = new DashboardComboBox;
        filterState->setObjectName("repositoryStatusFilter");
        filters->addWidget(filterState);
        layout->addLayout(filters);

        model = new RepositoryListModel(this);
        proxy = new RepositoryFilter(this);
        proxy->setSourceModel(model);
        proxy->setFilterKeyColumn(-1);
        proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
        proxy->setSortCaseSensitivity(Qt::CaseInsensitive);
        table = catalog(proxy, "repositoryTable");
        auto *badge = new RepositoryStatusCell(table);
        table->setItemDelegateForColumn(RepositoryListModel::State, badge);
        table->setItemDelegateForColumn(RepositoryListModel::VerificationState, badge);
        table->setContextMenuPolicy(Qt::CustomContextMenu);
        search->setText(settings.value("workspace/repositoryFilter").toString());
        proxy->setFilterFixedString(search->text().trimmed());
        status = new DashboardStatus("repositoryStatus");
        status->attachPlaceholder(table->viewport());
        layout->addWidget(status);

        auto *inspector = new QScrollArea;
        inspector->setObjectName("repositoryDetails");
        inspector->setWidgetResizable(true);
        inspector->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        inspector->setFrameShape(QFrame::NoFrame);
        auto *body = new QFrame;
        body->setObjectName("panel");
        auto *review = new QVBoxLayout(body);
        review->setContentsMargins(16, 13, 16, 13);
        review->setSpacing(8);
        title = note("panelTitle");
        review->addWidget(title);
        context = note("meta");
        review->addWidget(context);
        auto *buttons = new DashboardControlRow;
        activate = action(buttons, "repositoryActivate");
        activate->setIcon(dashboardFeatureIcon(QStyle::SP_DialogApplyButton, page));
        edit = action(buttons, "repositoryEdit");
        buttons->addStretch();
        review->addLayout(buttons);
        problem = note("repositoryIssue");
        review->addWidget(problem);
        details = new QFormLayout;
        details->setRowWrapPolicy(QFormLayout::WrapLongRows);
        details->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        const QList<const char *> ids{"repositoryIdentity", "repositoryLocalPath", "repositoryScope", "repositoryBranch",
            "repositoryHead", "repositoryUpstream", "repositoryManifests", "repositoryLastObserved",
            "repositoryVerificationRevision", "repositoryProductProfile"};
        for (const auto *id : ids) {
            auto *label = note("meta");
            auto *value = note(id);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
            value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            labels.append(label);
            values.append(value);
            details->addRow(label, value);
        }
        review->addLayout(details);
        review->addStretch();
        inspector->setWidget(body);

        splitter = new DashboardSplitter(Qt::Vertical);
        splitter->setObjectName("repositorySplitter");
        splitter->setChildrenCollapsible(false);
        splitter->addWidget(table);
        splitter->addWidget(inspector);
        splitter->setStretchFactor(0, 3);
        splitter->setStretchFactor(1, 2);
        layout->addWidget(splitter, 1);
        page->installEventFilter(this);
        hint->installEventFilter(this);
        restoreSplit();

        load();
        applyLanguage(vietnamese);
        for (const int column : {RepositoryListModel::Path, RepositoryListModel::Upstream,
                                RepositoryListModel::Manifests, RepositoryListModel::Profile})
            table->hideColumn(column);
        table->sortByColumn(RepositoryListModel::Name, Qt::AscendingOrder);
        new DashboardColumns(table, settings, "workspace/repositoryColumnWidths", {220, 250, 115, 125, 130, 170, 170, 210, 166});

        filter.setSingleShot(true);
        filter.setInterval(100);
        connect(search, &QLineEdit::textChanged, this, [this] {
            settings.setValue("workspace/repositoryFilter", search->text());
            filter.start();
        });
        connect(&filter, &QTimer::timeout, this, [this] {
            const QSignalBlocker silence(table->selectionModel());
            proxy->setFilterFixedString(search->text().trimmed());
            restoreRow();
            updateSummary();
        });
        connect(filterState, &QComboBox::currentIndexChanged, this, [this] {
            const QSignalBlocker silence(table->selectionModel());
            proxy->setState(filterState->currentData().toString());
            restoreRow();
            updateSummary();
        });
        connect(table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex &row) {
            if (!row.isValid()) return;
            viewedPath = entries.at(proxy->mapToSource(row).row()).binding.path;
            showDetails();
        });
        connect(table, &QWidget::customContextMenuRequested, this, [this](const QPoint &at) {
            const auto index = table->indexAt(at);
            if (!index.isValid()) return;
            const auto path = entries.at(proxy->mapToSource(index).row()).binding.path;
            viewedPath = path;
            table->setCurrentIndex(index);
            showDetails();
            QMenu menu(table);
            menu.setToolTipsVisible(true);
            menu.addAction(dashboardMenuIcon(DashboardGlyph::Edit, menu), edit->text(), this, [this] { editBinding(); });
            auto *remove = menu.addAction(dashboardMenuIcon(DashboardGlyph::Remove, menu), txt("Remove obsolete binding…", "Gỡ liên kết không còn dùng…"),
                                          this, [this, path] { removeBinding(path); });
            const auto blocker = removalBlocker(path);
            remove->setEnabled(blocker.isEmpty());
            if (!blocker.isEmpty()) remove->setToolTip(blocker);
            menu.exec(table->viewport()->mapToGlobal(at));
        });
        connect(configure, &QPushButton::clicked, this, [this] { emit page->discoverySettingsRequested(); });
        connect(refresh, &QPushButton::clicked, this, [this] { refreshAll(); });
        connect(splitter, &QSplitter::splitterMoved, this, [this] {
            customSplit = true;
            settings.setValue(splitKey(), splitter->saveState());
        });
        connect(edit, &QPushButton::clicked, this, [this] { editBinding(); });
        connect(activate, &QPushButton::clicked, this, [this] {
            const int row = find(viewedPath);
            if (row < 0 || !canActivate(entries.at(row))) return;
            requestActivation(viewedPath, {}, {});
        });
        QTimer::singleShot(0, this, [this] { if (!connection.fixture) refreshAll(); });
    }

    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == hint && (event->type() == QEvent::Resize || dashboardFontEvent(event->type())))
            updateRootLabel();
        if (object == page && event->type() == QEvent::Resize) {
            const int width = static_cast<QResizeEvent *>(event)->size().width();
            const auto orientation = width >= 1060 ? Qt::Horizontal : Qt::Vertical;
            if (splitter->orientation() != orientation) {
                splitter->setOrientation(orientation);
                restoreSplit();
            }
            adjustSplit();
        }
        return QObject::eventFilter(object, event);
    }

    QString splitKey() const {
        return splitter->orientation() == Qt::Vertical ? "workspace/repositorySplitter" : "workspace/repositorySplitterWide";
    }

    void restoreSplit() {
        const auto saved = settings.value(splitKey()).toByteArray();
        customSplit = !saved.isEmpty() && splitter->restoreState(saved);
    }

    QString txt(const char *en, const char *vi) const { return trText(vietnamese, en, vi); }

    int find(const QString &candidate) const {
        for (int i = 0; i < entries.size(); ++i)
            if (samePath(entries.at(i).binding.path, candidate)) return i;
        return -1;
    }

    WorkspaceRepository selection() const {
        const int row = find(activePath);
        return row < 0 ? WorkspaceRepository{} : entries.at(row).context();
    }

    void load() {
        const auto saved = QJsonDocument::fromJson(settings.value("workspace/repositories").toByteArray()).array();
        for (const auto &value : saved) {
            const auto item = value.toObject();
            const auto path = QDir::cleanPath(QDir::fromNativeSeparators(item.value("path").toString()));
            if (!localPath(path) || find(path) >= 0) continue;
            Entry entry;
            entry.binding.path = path;
            entry.binding.profile = item.value("profile").toString();
            entry.pinned = item.value("revision").toString();
            entry.identity = item.value("identity").toString();
            entry.binding.identity = entry.identity;
            const auto anchor = item.value("anchor").toString();
            if (exactRevision(anchor)) entry.anchor = anchor;
            entries.append(entry);
        }
        activePath = settings.value("workspace/selectedRepository").toString();
        if (find(activePath) < 0) activePath.clear();
        viewedPath = activePath.isEmpty() ? connection.repository : activePath;
    }

    QString persist(const QList<Entry> &candidate, const QString &selection) const {
        QJsonArray saved;
        for (const auto &entry : candidate)
            saved.append(QJsonObject{{"path", entry.binding.path}, {"profile", entry.binding.profile},
                {"revision", entry.pinned}, {"identity", entry.identity}, {"anchor", entry.anchor}});
        const auto error = [this] {
            return txt("Could not save the Repository Registry. Check the settings file and write access. The previous settings were kept.",
                       "Không lưu được danh sách kho mã. Hãy kiểm tra tệp cài đặt và quyền ghi. Cài đặt trước đó được giữ lại.");
        };

        // Use a fresh handle because QSettings::status() retains the first error on a handle.
        QSettings writer(settings.fileName(), settings.format());
        writer.setAtomicSyncRequired(true);
        writer.sync();
        if (writer.status() != QSettings::NoError) return error();

        const QString bindingsKey = "workspace/repositories";
        const QString selectionKey = "workspace/selectedRepository";
        const auto previousBindings = writer.value(bindingsKey);
        const auto previousSelection = writer.value(selectionKey);
        writer.setValue(bindingsKey, QJsonDocument(saved).toJson(QJsonDocument::Compact));
        writer.setValue(selectionKey, selection);
        writer.sync();
        if (writer.status() == QSettings::NoError) return {};

        // Discard pending registry edits so a later sync cannot write a rejected change.
        if (previousBindings.isValid()) writer.setValue(bindingsKey, previousBindings);
        else writer.remove(bindingsKey);
        if (previousSelection.isValid()) writer.setValue(selectionKey, previousSelection);
        else writer.remove(selectionKey);
        return error();
    }

    void reportPersistenceFailure(const QString &error) {
        persistenceError = error;
        updateSummary();
        emit page->persistenceFailed(error);
    }

    QString name(const Entry &entry) const {
        return entry.identity.isEmpty() ? QFileInfo(entry.binding.path).fileName() : entry.identity.section('/', -1);
    }

    bool working(const QString &path) const { return samePath(path, probing) || pending.contains(path, pathCase); }

    QString stateCode(const Entry &entry) const {
        if (working(entry.binding.path)) return entry.head.isEmpty() ? "loading" : "refreshing";
        if (!entry.error.isEmpty()) return entry.stale ? "stale" : "unavailable";
        if (entry.head.isEmpty()) return "unobserved";
        return entry.dirty ? "modified" : "clean";
    }

    QString stateText(const QString &code) const {
        if (code == "clean") return txt("Clean", "Sạch");
        if (code == "modified") return txt("Modified", "Có thay đổi");
        if (code == "unavailable") return txt("Unavailable", "Không khả dụng");
        if (code == "stale") return txt("Stale", "Dữ liệu đã cũ");
        if (code == "loading") return txt("Loading", "Đang tải");
        if (code == "refreshing") return txt("Refreshing", "Đang làm mới");
        return txt("Not observed", "Chưa quan sát");
    }

    QString verificationCode(const Entry &entry) const {
        if (working(entry.binding.path)) return entry.head.isEmpty() ? "loading" : "refreshing";
        if (!entry.problem().isEmpty()) return "verification-attention";
        return entry.binding.revision.isEmpty() ? QStringLiteral("unobserved") : QStringLiteral("ready");
    }

    QString verificationText(const QString &code) const {
        if (code == "ready") return txt("Binding ready", "Liên kết sẵn sàng");
        if (code == "verification-attention") return txt("Needs attention", "Cần xử lý");
        return stateText(code);
    }

    bool active(const Entry &entry) const {
        return samePath(activePath.isEmpty() ? connection.repository : activePath, entry.binding.path);
    }

    bool inDiscoveryRoot(const QString &path) const {
        const auto &root = canonicalRoot.isEmpty() ? approvedRoot : canonicalRoot;
        return root.isEmpty() || within(root, path);
    }

    QStringList rowValues(const Entry &entry) const {
        const auto state = stateCode(entry);
        const auto verification = verificationCode(entry);
        const auto scope = inDiscoveryRoot(entry.binding.path) ? QString{} : txt(" · Outside root", " · Ngoài thư mục dò");
        const auto selected = active(entry) ? (entry.context().revision.isEmpty()
            ? txt(" · Selected", " · Đã chọn") : txt(" · Active", " · Đang dùng")) : QString{};
        return {name(entry) + selected + scope,
                QDir::toNativeSeparators(entry.binding.path), entry.branch, entry.head, stateText(state),
                entry.upstream, entry.manifests.join(", "), QDir::toNativeSeparators(entry.binding.profile),
                verificationText(verification), state, verification, entry.problem()};
    }

    void restoreRow() {
        const auto current = proxy->mapFromSource(model->index(find(viewedPath), 0));
        if (current.isValid()) table->setCurrentIndex(current);
        else table->selectionModel()->clear();
    }

    void refill() {
        const QSignalBlocker silence(table->selectionModel());
        QList<QStringList> rows;
        for (const auto &entry : std::as_const(entries)) rows.append(rowValues(entry));
        model->setRows(std::move(rows));
        restoreRow();
        showDetails();
        adjustSplit();
    }

    void adjustSplit() {
        if (customSplit) return;
        if (splitter->orientation() == Qt::Horizontal) {
            const int width = splitter->width();
            splitter->setSizes({width * 3 / 5, width * 2 / 5});
        } else {
            const int rows = qBound(2, proxy->rowCount(), 8);
            const int listHeight = table->horizontalHeader()->sizeHint().height() + rows * table->verticalHeader()->defaultSectionSize() + 4;
            const int height = splitter->height();
            splitter->setSizes({qMin(listHeight, height / 2), qMax(height - listHeight, height / 2)});
        }
    }

    void updateSummary() {
        status->show();
        if (!persistenceError.isEmpty()) {
            status->setStatus(Status::Error, persistenceError);
        } else if (discovery || !probing.isEmpty() || !pending.isEmpty()) {
            status->setStatus(entries.isEmpty() ? Status::Loading : Status::Refreshing,
                txt("Discovering and observing repositories…", "Đang dò và đọc trạng thái kho mã…"), entries.isEmpty());
        } else if (!scanError.isEmpty()) {
            status->setStatus(entries.isEmpty() ? Status::Error : Status::Stale, scanError);
        } else if (!proxy->rowCount()) {
            status->setStatus(Status::Empty, entries.isEmpty()
                ? txt("No local Git repositories found.", "Không tìm thấy kho Git cục bộ.")
                : txt("No repositories match the filters.", "Không có kho mã phù hợp với bộ lọc."));
        } else {
            status->setStatus(Status::Idle, {});
            status->hide();
        }
    }

    void showDetails() {
        const int row = find(viewedPath);
        activate->setEnabled(false);
        edit->setEnabled(row >= 0);
        if (row < 0) {
            title->setText(txt("Repository details", "Chi tiết kho mã"));
            context->setText(txt("Select a repository to inspect its configuration.", "Chọn một kho mã để xem cấu hình."));
            problem->hide();
            for (int i = 0; i < DetailCount; ++i) details->setRowVisible(i, false);
            return;
        }
        const auto &entry = entries.at(row);
        title->setText(name(entry));
        const auto availability = stateText(stateCode(entry));
        const auto selected = active(entry) ? (entry.context().revision.isEmpty()
            ? txt(" · Selected binding", " · Liên kết đã chọn")
            : txt(" · Active verification context", " · Ngữ cảnh kiểm chứng đang dùng")) : QString{};
        context->setText(availability + " · " + verificationText(verificationCode(entry)) + selected
            + (!entry.error.isEmpty() && !entry.head.isEmpty() ? txt(" · Last observed details", " · Chi tiết lần đọc trước") : QString{}));
        const auto revision = entry.pinned.isEmpty()
            ? txt("Tracks HEAD", "Theo HEAD") + (entry.binding.revision.isEmpty() ? QString{} : "\n" + entry.binding.revision)
            : txt("Pinned", "Đã ghim") + "\n" + entry.pinned;
        const auto scope = approvedRoot.isEmpty() ? txt("Unknown", "Chưa rõ")
            : inDiscoveryRoot(entry.binding.path) ? txt("Within current discovery root", "Trong thư mục dò hiện tại")
            : txt("Registered outside current discovery root", "Đã đăng ký ngoài thư mục dò hiện tại");
        const auto observed = entry.observedAt.isValid()
            ? QLocale(vietnamese ? QLocale::Vietnamese : QLocale::English).toString(entry.observedAt.toLocalTime(), QLocale::ShortFormat)
            : txt("Not observed", "Chưa quan sát");
        const QStringList data{entry.identity, QDir::toNativeSeparators(entry.binding.path), scope, entry.branch, entry.head,
            entry.upstream, entry.manifests.join(", "), observed, revision, QDir::toNativeSeparators(entry.binding.profile)};
        for (int i = 0; i < DetailCount; ++i) {
            details->setRowVisible(i, true);
            values.at(i)->setText(data.at(i).isEmpty() ? QStringLiteral("—") : data.at(i));
        }
        QStringList errors{entry.error, entry.revisionError, entry.profileError};
        errors.removeAll(QString{});
        problem->setText(errors.join('\n'));
        problem->setVisible(!errors.isEmpty());
        activate->setEnabled(canActivate(entry));
    }

    bool canActivate(const Entry &entry) const {
        return verificationCode(entry) == "ready";
    }

    void requestActivation(const QString &path, const QString &expectedRevision, std::function<void(const QString &)> finished) {
        if (find(path) < 0 && !samePath(path, connection.repository)) {
            activation.reset();
            if (finished) finished(txt("This repository no longer has a registry binding.", "Kho mã này không còn liên kết đã đăng ký."));
            return;
        }
        activation = Activation{path, expectedRevision, std::move(finished)};
        enqueue(path);
        showDetails();
    }

    bool finishActivation(const Entry &entry, bool registered, QString error = {}) {
        if (!activation || !samePath(activation->path, entry.binding.path)) return false;
        auto request = std::move(*activation);
        activation.reset();
        if (error.isEmpty()) error = entry.problem();
        if (error.isEmpty() && entry.binding.revision.isEmpty())
            error = txt("The verification revision is unavailable.", "Revision kiểm chứng không khả dụng.");
        if (error.isEmpty() && !request.expectedRevision.isEmpty() && request.expectedRevision != entry.binding.revision)
            error = txt("The workload revision changed. Refresh the Dashboard and try again.",
                        "Revision của tác vụ đã thay đổi. Hãy làm mới Dashboard và thử lại.");
        if (error.isEmpty()) {
            const auto candidate = registered ? entry.binding.path : QString{};
            error = persist(entries, candidate);
            if (error.isEmpty()) {
                activePath = candidate;
                persistenceError.clear();
                updateSummary();
                refill();
                emit page->selectionChanged(entry.context());
            } else reportPersistenceFailure(error);
        }
        if (request.finished) request.finished(error);
        return error.isEmpty();
    }

    QString profileProblem(const Entry &entry) const {
        if (entry.binding.profile.isEmpty() || entry.binding.revision.isEmpty()) return {};
        const auto file = QFileInfo(entry.binding.profile);
        if (!file.isFile() || !localPath(file.canonicalFilePath()))
            return txt("The product profile file is unavailable.", "Tệp hồ sơ sản phẩm không khả dụng.");
        const auto document = readObject(entry.binding.profile);
        const int version = document.value("schemaVersion").toInt();
        const auto boundPath = document.value("repository").toString();
        const auto revision = document.value("revision").toString();
        const auto checks = document.value("checks").toArray();
        if ((version != 1 && version != 2) || !localPath(boundPath) || !exactRevision(revision) || checks.isEmpty() || checks.size() > 128)
            return txt("The product profile must be a readable version 1 or 2 JSON profile with an exact binding and 1–128 checks.",
                       "Hồ sơ sản phẩm phải là JSON phiên bản 1 hoặc 2 đọc được, có liên kết revision chính xác và 1–128 phép kiểm.");
        if (!samePath(localDirectory(boundPath), entry.binding.path))
            return txt("The product profile belongs to a different checkout.", "Hồ sơ sản phẩm thuộc checkout khác.");
        if (revision != entry.binding.revision)
            return txt("The product profile belongs to a different revision.", "Hồ sơ sản phẩm thuộc revision khác.");
        return {};
    }

    ProfileUpdate setProfile(const QString &repository, const QString &newProfile) {
        const int row = find(repository);
        if (row < 0) return ProfileUpdate::NotRegistered;
        auto candidate = entries;
        auto &entry = candidate[row];
        entry.binding.profile = newProfile;
        entry.profileError = profileProblem(entry);
        const auto error = persist(candidate, activePath);
        if (!error.isEmpty()) {
            reportPersistenceFailure(error);
            return ProfileUpdate::SaveFailed;
        }
        entries = std::move(candidate);
        persistenceError.clear();
        updateSummary();
        refill();
        emit page->repositoriesChanged();
        if (samePath(activePath, repository)) emit page->selectionChanged(selection());
        return ProfileUpdate::Saved;
    }

    void editBinding() {
        const int row = find(viewedPath);
        if (row < 0) return;
        const auto path = entries.at(row).binding.path;
        QDialog dialog(page);
        dialog.setObjectName("repositoryBindingDialog");
        dialog.setWindowTitle(txt("Edit verification binding", "Sửa liên kết kiểm chứng"));
        auto *layout = new QVBoxLayout(&dialog);
        auto *form = new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        auto *mode = new DashboardComboBox;
        mode->setObjectName("repositoryRevisionMode");
        mode->addItem(txt("Track HEAD", "Theo HEAD"), false);
        mode->addItem(txt("Pin exact commit", "Ghim commit chính xác"), true);
        auto *picker = new DashboardRevisionPicker("repositoryPinnedRevision", vietnamese);
        picker->setRepository(path);
        auto *revision = picker->editor();
        revision->setText(entries.at(row).pinned);
        mode->setCurrentIndex(revision->text().isEmpty() ? 0 : 1);
        auto *profile = new QLineEdit(QDir::toNativeSeparators(entries.at(row).binding.profile));
        profile->setObjectName("repositoryBindingProfile");
        auto *profileRow = new DashboardControlRow;
        profileRow->addWidget(profile, 1);
        auto *browse = action(profileRow, "repositoryBindingProfileBrowse");
        browse->setText(txt("Browse…", "Duyệt…"));
        connect(browse, &QPushButton::clicked, &dialog, [this, &dialog, profile] {
            const auto chosen = QFileDialog::getOpenFileName(&dialog, txt("Select a reviewed product profile", "Chọn hồ sơ sản phẩm đã rà soát"),
                profile->text(), txt("JSON profiles (*.json)", "Hồ sơ JSON (*.json)"));
            if (!chosen.isEmpty()) profile->setText(QDir::toNativeSeparators(chosen));
        });
        form->addRow(txt("Revision mode", "Chế độ revision"), mode);
        form->addRow(txt("Exact commit", "Commit chính xác"), picker);
        const auto showCommit = [form, mode, picker] {
            const bool pinned = mode->currentData().toBool();
            form->setRowVisible(picker, pinned);
            if (pinned) picker->refresh();
        };
        connect(mode, &QComboBox::currentIndexChanged, picker, showCommit);
        showCommit();
        form->addRow(txt("Product profile", "Hồ sơ sản phẩm"), profileRow);
        layout->addLayout(form);
        auto *message = note("repositoryBindingError");
        message->setText(entries.at(row).problem());
        layout->addWidget(message);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(&dialog, &QDialog::finished, this, [this, path] {
            if (!bindingEdit) return;
            bindingEdit.reset();
            enqueue(path);
        });
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            const bool pin = mode->currentData().toBool();
            const auto pinned = pin ? revision->text().trimmed() : QString{};
            const auto profilePath = QDir::fromNativeSeparators(profile->text().trimmed());
            if ((pin && !exactRevision(pinned)) || (!profilePath.isEmpty() && !localPath(profilePath))) {
                message->setText(txt("Choose a commit and use an absolute local profile path.", "Chọn commit và dùng đường dẫn hồ sơ cục bộ tuyệt đối."));
                return;
            }
            auto *submit = buttons->button(QDialogButtonBox::Save);
            submit->setEnabled(false);
            mode->setEnabled(false);
            picker->setEnabled(false);
            profile->setEnabled(false);
            browse->setEnabled(false);
            message->setText(txt("Checking the checkout, revision and product profile…",
                                 "Đang xác minh checkout, revision và hồ sơ sản phẩm…"));
            bindingEdit = BindingEdit{path, pinned, profilePath, [&, submit](const QString &error) {
                if (error.isEmpty()) { dialog.accept(); return; }
                mode->setEnabled(true);
                picker->setEnabled(true);
                profile->setEnabled(true);
                browse->setEnabled(true);
                submit->setEnabled(true);
                message->setText(error);
            }};
            enqueue(path);
        });
        dialog.resize(560, dialog.sizeHint().height());
        dialog.exec();
    }

    QString removalBlocker(const QString &path) const {
        const int row = find(path);
        if (row < 0)
            return txt("This binding no longer exists.", "Liên kết này không còn tồn tại.");
        if (active(entries.at(row)))
            return txt("Choose another repository for verification before removing this binding.",
                       "Hãy chọn kho mã khác để kiểm chứng trước khi gỡ liên kết này.");
        if (working(path) || discovery)
            return txt("Wait for repository discovery and verification to finish.",
                       "Hãy đợi quá trình dò tìm và xác minh kho mã hoàn tất.");

        // A reachable parent distinguishes a missing checkout from an unavailable volume.
        const QFileInfo info(path);
        if (!localDirectory(info.absolutePath()).isEmpty() && confirmedAbsent(path)) return {};
        const auto checkout = localDirectory(path);
        if (samePath(checkout, path) && confirmedAbsent(QDir(checkout).filePath(".git"))) return {};

        if (canonicalRoot.isEmpty() || !samePath(localDirectory(discoveryRoot()), canonicalRoot))
            return txt("Refresh after the discovery root becomes available to verify this binding's scope.",
                       "Hãy làm mới khi thư mục dò tìm khả dụng để xác minh phạm vi của liên kết.");
        if (!checkout.isEmpty() && !within(canonicalRoot, path) && !within(canonicalRoot, checkout)) return {};
        if (within(canonicalRoot, path) || within(canonicalRoot, checkout))
            return txt("Bindings for checkouts inside the discovery root are protected.",
                       "Liên kết của checkout bên trong thư mục dò tìm được bảo vệ.");
        return txt("The checkout location could not be verified.",
                   "Không xác minh được vị trí checkout.");
    }

    void removeBinding(const QString &path) {
        if (!removalBlocker(path).isEmpty()) return;
        if (QMessageBox::question(page, txt("Remove repository binding", "Gỡ liên kết kho mã"),
            txt("Remove the saved binding for %1? This clears its saved revision and profile association. The checkout, profile file and evidence are preserved.",
                "Gỡ liên kết đã lưu cho %1? Thao tác này xóa revision và liên kết hồ sơ đã lưu. Checkout, tệp hồ sơ và bằng chứng được giữ lại.")
                .arg(QDir::toNativeSeparators(path)), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        const auto blocker = removalBlocker(path);
        if (!blocker.isEmpty()) {
            QMessageBox::information(page, txt("Binding was kept", "Đã giữ liên kết"), blocker);
            return;
        }
        const int row = find(path);
        auto candidate = entries;
        candidate.removeAt(row);
        const auto error = persist(candidate, activePath);
        if (!error.isEmpty()) {
            reportPersistenceFailure(error);
            return;
        }
        entries = std::move(candidate);
        persistenceError.clear();
        if (samePath(viewedPath, path))
            viewedPath = entries.isEmpty() ? QString{} : entries.at(qMin(row, int(entries.size()) - 1)).binding.path;
        refill();
        emit page->repositoriesChanged();
        next();
    }

    QString discoveryRoot() const {
        for (const auto *file : {".cirnet/storage-archives/cirnet-devkit/dashboard/storage.json", ".cirnet/storage-archives/cirnet-testing/dashboard/storage.json", "cirnet-testing-storage/dashboard/storage.json"}) {
            if (!localPath(connection.storageRoot)) break;
            const auto path = QDir(connection.storageRoot).filePath(file);
            if (!QFileInfo::exists(path)) continue;
            const auto document = readObject(path, 16384);
            const auto root = document.value("directory").toString();
            if (document.value("schemaVersion").toInt() != 1 || (document.contains("directory") && !localPath(root))) return {};
            if (!root.isEmpty()) return QDir::cleanPath(QDir::fromNativeSeparators(root));
            break;
        }
        return localPath(connection.repository) ? QFileInfo(connection.repository).absolutePath() : QString{};
    }

    void cancelProbe() {
        if (probe) {
            probe->cancel();
            probe->deleteLater();
            probe = nullptr;
        }
        probing.clear();
    }

    void refreshAll() {
        if (discovery) {
            discovery->cancel();
            discovery->deleteLater();
            discovery = nullptr;
        }
        cancelProbe();
        pending.clear();
        scanError.clear();
        persistenceError.clear();
        const auto root = discoveryRoot();
        if (!samePath(approvedRoot, root)) {
            canonicalRoot.clear();
            scanObservedAt = {};
            approvedRoot = root;
        }
        discoveryState = scanObservedAt.isValid() ? RepositoryDiscovery::State::Refreshing : RepositoryDiscovery::State::Loading;
        updateRootLabel();
        struct Scan { QString root; QStringList paths; bool truncated = false, unreadable = false; };
        const auto result = std::make_shared<Scan>();
        DashboardCommand request;
        request.loading = DashboardLoad::Background;
        request.timeoutMs = 15000;
        request.preflight = [root, result] {
            const auto canonical = localDirectory(root);
            if (canonical.isEmpty()) return QString{};
            result->root = canonical;
            if (gitMarker(canonical)) result->paths.append(canonical);
            std::error_code error;
            std::filesystem::directory_iterator folder(QFileInfo(canonical).filesystemFilePath(), error), end;
            int inspected = 0;
            for (; !error && folder != end; folder.increment(error)) {
                const QFileInfo info(folder->path());
                if (!info.isDir() || info.isSymLink() || info.isJunction()) continue;
                if (inspected++ >= 256) {
                    result->truncated = true;
                    break;
                }
                const auto candidate = localDirectory(info.absoluteFilePath());
                if (candidate.isEmpty() || !info.isReadable()) result->unreadable = true;
                else if (within(canonical, candidate) && gitMarker(candidate)) result->paths.append(candidate);
            }
            result->unreadable |= bool(error);
            return QString{};
        };
        discovery = new DashboardProcess(std::move(request), this);
        connect(discovery, &DashboardProcess::completed, this, [this, result](const DashboardCommandResult &reply) {
            std::exchange(discovery, nullptr)->deleteLater();
            const bool completed = reply.failure == DashboardCommandResult::Failure::None;
            const bool rootAvailable = completed && !result->root.isEmpty();
            if (rootAvailable) canonicalRoot = result->root;
            if (!completed)
                scanError = reply.detail.isEmpty() ? txt("Repository discovery did not finish.", "Dò tìm kho mã chưa hoàn tất.") : reply.detail;
            else if (!rootAvailable)
                scanError = txt("The repository discovery root is unavailable.", "Thư mục dò tìm kho mã không khả dụng.");
            else if (result->unreadable)
                scanError = txt("Some discovery folders could not be read.", "Không đọc được một số thư mục dò tìm.");
            else if (result->truncated)
                scanError = txt("Discovery reached its folder limit. Choose a narrower root in Storage settings.",
                                "Đã đạt giới hạn thư mục dò tìm. Hãy chọn thư mục hẹp hơn trong cài đặt Storage.");
            auto candidate = entries;
            const auto paths = completed ? result->paths : QStringList{};
            for (const auto &path : paths) {
                if (find(path) >= 0) continue;
                if (candidate.size() >= 128) {
                    scanError = txt("Discovery reached the 128-binding limit.", "Đã đạt giới hạn 128 liên kết.");
                    break;
                }
                Entry entry;
                entry.binding.path = path;
                candidate.append(entry);
            }
            if (candidate.size() != entries.size()) {
                const auto error = persist(candidate, activePath);
                if (error.isEmpty()) entries = std::move(candidate);
                else {
                    reportPersistenceFailure(error);
                    if (!scanError.isEmpty()) scanError += '\n';
                    scanError += error;
                }
            }
            discoveryState = !rootAvailable ? RepositoryDiscovery::State::Unavailable
                : scanError.isEmpty() ? RepositoryDiscovery::State::Ready : RepositoryDiscovery::State::Incomplete;
            if (completed) scanObservedAt = QDateTime::currentDateTimeUtc();
            if (find(viewedPath) < 0 && !entries.isEmpty()) viewedPath = entries.first().binding.path;
            for (const auto &entry : std::as_const(entries))
                if (!pending.contains(entry.binding.path, pathCase)) pending.append(entry.binding.path);
            if (!activePath.isEmpty() && pending.removeAll(activePath)) pending.prepend(activePath);
            if (activation) {
                pending.removeAll(activation->path);
                pending.prepend(activation->path);
            }
            refill();
            emit page->repositoriesChanged();
            emit page->discoveryChanged();
            next();
        });
        refill();
        updateSummary();
        emit page->discoveryChanged();
    }

    void enqueue(const QString &path) {
        if (samePath(path, probing)) cancelProbe();
        pending.removeAll(path);
        pending.prepend(path);
        next();
    }

    void git(const QString &candidate, const QStringList &args, QByteArray inputBytes, std::function<void(CommandReply)> done) {
        const QStringList options{"--no-pager", "--no-optional-locks", "--no-replace-objects",
                                  "-c", "core.fsmonitor=false", "-c", "core.untrackedCache=false", "-C", candidate};
        probe = observeCommand(this, gitTool, options + args, candidate, readEnvironment(), inputBytes, 10000, 128 * 1024, std::move(done));
    }

    void complete(Entry entry) {
        const int row = find(entry.binding.path);
        probe = nullptr;
        probing.clear();
        auto edit = bindingEdit && samePath(bindingEdit->path, entry.binding.path)
            ? std::exchange(bindingEdit, std::nullopt) : std::nullopt;
        auto editError = edit ? entry.problem() : QString{};
        if (row >= 0 && editError.isEmpty()) {
            const auto &previous = entries.at(row);
            if (!edit && entry.binding.profile != previous.binding.profile) {
                entry.binding.profile = previous.binding.profile;
                entry.profileError = profileProblem(entry);
            }
            if (edit || previous.identity != entry.identity || previous.anchor != entry.anchor) {
                auto candidate = entries;
                candidate[row] = entry;
                editError = persist(candidate, activePath);
                if (!editError.isEmpty()) reportPersistenceFailure(editError);
                else if (edit) {
                    persistenceError.clear();
                    updateSummary();
                }
            }
        }
        if (row >= 0 && !editError.isEmpty()) {
            model->updateRow(row, rowValues(entries.at(row)));
            if (samePath(viewedPath, entry.binding.path)) showDetails();
            finishActivation(entry, true, editError);
        } else if (row >= 0) {
            const auto previous = entries.at(row);
            const auto before = previous.context();
            const auto after = entry.context();
            const bool bindingChanged = before.revision != after.revision || before.profile != after.profile || before.identity != after.identity;
            const bool coverageChanged = previous.binding.revision != entry.binding.revision || previous.problem() != entry.problem();
            entries[row] = std::move(entry);
            {
                const QSignalBlocker silence(table->selectionModel());
                model->updateRow(row, rowValues(entries.at(row)));
                restoreRow();
            }
            if (samePath(viewedPath, entries.at(row).binding.path)) showDetails();
            const bool activated = finishActivation(entries.at(row), true);
            if (bindingChanged && !activated && samePath(activePath, entries.at(row).binding.path))
                emit page->selectionChanged(selection());
            if (bindingChanged || coverageChanged)
                emit page->repositoriesChanged();
        } else finishActivation(entry, false);
        if (edit) edit->finished(editError);
        QTimer::singleShot(0, this, [this] { next(); });
    }

    void next() {
        if (discovery || !probing.isEmpty()) return;
        if (pending.isEmpty()) { updateSummary(); return; }
        const auto candidate = pending.takeFirst();
        const int row = find(candidate);
        if (row < 0 && (!activation || !samePath(candidate, activation->path))) {
            QTimer::singleShot(0, this, [this] { next(); });
            return;
        }
        probing = candidate;
        if (row >= 0) model->updateRow(row, rowValues(entries.at(row)));
        updateSummary();
        Entry observed;
        if (row >= 0) {
            observed = entries.at(row);
        } else {
            observed.binding.path = candidate;
            observed.pinned = connection.revision;
        }
        if (bindingEdit && samePath(bindingEdit->path, candidate)) {
            observed.pinned = bindingEdit->pinned;
            observed.binding.profile = bindingEdit->profile;
        }
        observed.binding.revision.clear();
        observed.error.clear();
        observed.revisionError.clear();
        observed.profileError.clear();
        const auto directory = localDirectory(candidate);
        if (directory.isEmpty() || !samePath(directory, candidate) || !gitMarker(candidate)) {
            observed.error = txt("The registered Git checkout is unavailable.", "Checkout Git đã đăng ký không khả dụng.");
            observed.stale = false;
            complete(observed);
            return;
        }
        if (gitTool.isEmpty()) gitTool = installed("git");
        if (gitTool.isEmpty()) {
            observed.error = txt("Git is unavailable on PATH.", "Git không có trong PATH.");
            observed.stale = !observed.head.isEmpty();
            complete(observed);
            return;
        }
        git(candidate, {"rev-parse", "--path-format=absolute", "--show-toplevel", "HEAD^{commit}"}, {},
            [this, candidate, observed](CommandReply reply) mutable {
                const auto lines = QString::fromUtf8(reply.output).trimmed().split('\n');
                if (reply.exitCode != 0 || !reply.error.isEmpty() || lines.size() != 2 ||
                    !samePath(lines.first().trimmed(), candidate) || !exactRevision(lines.last().trimmed())) {
                    observed.error = txt("Could not verify this checkout and its HEAD.", "Không xác minh được checkout và HEAD.")
                        + "\n" + outputError(reply);
                    observed.stale = !observed.head.isEmpty();
                    complete(observed);
                    return;
                }
                inspectOrigin(std::move(observed), lines.last().trimmed());
            });
    }

    void inspectOrigin(Entry entry, const QString &head) {
        const auto candidate = entry.binding.path;
        git(candidate, {"config", "--local", "--no-includes", "--get", "remote.origin.url"}, {},
            [this, entry, head](CommandReply reply) mutable {
                const auto origin = reply.exitCode == 0 ? remoteIdentity(QString::fromUtf8(reply.output)) : QString{};
                if (!reply.error.isEmpty() || (reply.exitCode != 0 && reply.exitCode != 1)) {
                    entry.error = txt("Could not read repository identity.", "Không đọc được danh tính kho mã.");
                    entry.stale = !entry.head.isEmpty();
                    complete(entry);
                    return;
                }
                if (!entry.identity.isEmpty() && entry.identity.compare(origin, Qt::CaseInsensitive) != 0) {
                    entry.error = txt("This path now has a different repository identity.", "Đường dẫn này hiện thuộc kho mã khác.");
                    entry.stale = false;
                    complete(entry);
                    return;
                }
                inspectCommits(std::move(entry), head, origin);
            });
    }

    void inspectCommits(Entry entry, const QString &head, const QString &origin) {
        // The persisted history anchor guards local repositories that have no origin.
        QStringList checks;
        for (const auto &sha : {entry.anchor, entry.pinned})
            if (exactRevision(sha) && sha != head && !checks.contains(sha)) checks.append(sha);
        auto validated = [this, entry, head, origin, checks](CommandReply reply) mutable {
            QSet<QString> commits{head};
            if (reply.exitCode == 0 && reply.error.isEmpty()) {
                const auto lines = QString::fromUtf8(reply.output).split('\n', Qt::SkipEmptyParts);
                for (const auto &line : lines) {
                    const auto hash = line.trimmed().section(' ', 0, 0);
                    if (checks.contains(hash) && line.trimmed().section(' ', 1) == "commit") commits.insert(hash);
                }
            }
            if (!entry.anchor.isEmpty() && !commits.contains(entry.anchor)) {
                entry.error = txt("The previously observed repository history could not be verified.",
                                  "Không xác minh được lịch sử kho mã đã quan sát trước đây.");
                entry.stale = reply.exitCode != 0 || !reply.error.isEmpty();
                complete(entry);
                return;
            }
            const auto resolved = entry.pinned.isEmpty() ? head : entry.pinned;
            if (!commits.contains(resolved))
                entry.revisionError = txt("The pinned commit is unavailable in this checkout.", "Commit đã ghim không khả dụng trong checkout này.");
            inspectWorktree(std::move(entry), head, origin, commits.contains(resolved) ? resolved : QString{});
        };
        if (checks.isEmpty()) { validated({{}, {}, 0, {}}); return; }
        git(entry.binding.path, {"cat-file", "--batch-check=%(objectname) %(objecttype)"}, checks.join('\n').toUtf8() + '\n', validated);
    }

    void inspectWorktree(Entry entry, const QString &head, const QString &origin, const QString &revision) {
        const auto candidate = entry.binding.path;
        git(candidate, {"status", "--porcelain=v2", "--branch", "--ignore-submodules=all", "--untracked-files=normal"}, {},
            [this, entry, head, origin, revision](CommandReply reply) mutable {
                if (reply.exitCode != 0 || !reply.error.isEmpty()) {
                    entry.error = outputError(reply);
                    entry.stale = !entry.head.isEmpty();
                    complete(entry);
                    return;
                }
                QString counts, observedHead, branch, upstream;
                bool dirty = false;
                for (const auto &line : QString::fromUtf8(reply.output).split('\n', Qt::SkipEmptyParts)) {
                    if (line.startsWith("# branch.head ")) branch = line.mid(14).trimmed();
                    else if (line.startsWith("# branch.oid ")) observedHead = line.mid(13).trimmed();
                    else if (line.startsWith("# branch.upstream ")) upstream = line.mid(18).trimmed();
                    else if (line.startsWith("# branch.ab ")) counts = line.mid(12).trimmed();
                    else if (!line.startsWith('#')) dirty = true;
                }
                if (observedHead != head) {
                    entry.error = txt("HEAD changed during observation. Refresh to read the new state.",
                                      "HEAD đã đổi trong lúc đọc. Hãy làm mới để xem trạng thái mới.");
                    entry.stale = true;
                    complete(entry);
                    return;
                }
                if (!upstream.isEmpty() && !counts.isEmpty()) upstream += "  (" + counts + ')';
                entry.branch = branch;
                entry.upstream = upstream;
                entry.dirty = dirty;
                entry.identity = origin;
                if (entry.anchor.isEmpty()) entry.anchor = head;
                entry.head = head;
                entry.manifests = manifests(entry.binding.path);
                entry.binding.revision = revision;
                entry.binding.identity = origin;
                entry.profileError = profileProblem(entry);
                entry.stale = false;
                entry.observedAt = QDateTime::currentDateTimeUtc();
                complete(entry);
            });
    }

    void updateRootLabel() {
        const auto root = approvedRoot.isEmpty() ? txt("Unavailable", "Không khả dụng") : QDir::toNativeSeparators(approvedRoot);
        const auto caption = txt("Discovery root", "Thư mục dò tìm") + " · ";
        const auto metrics = hint->fontMetrics();
        hint->setText(caption + metrics.elidedText(root, Qt::ElideMiddle, qMax(0, hint->width() - metrics.horizontalAdvance(caption))));
        hint->setToolTip(root);
        hint->setAccessibleName(caption + root);
    }

    void applyLanguage(bool vi) {
        vietnamese = vi;
        search->setPlaceholderText(txt("Search repositories", "Tìm kho mã"));
        search->setAccessibleName(search->placeholderText());
        refresh->setText(txt("Refresh", "Làm mới"));
        page->findChild<QPushButton *>("repositoryConfigureRoot")->setText(txt("Discovery settings", "Cài đặt dò tìm"));
        activate->setText(txt("Use for verification", "Dùng để kiểm chứng"));
        edit->setText(txt("Edit binding…", "Sửa liên kết…"));
        const auto current = filterState->currentData().toString();
        const QSignalBlocker silence(filterState);
        filterState->clear();
        filterState->setAccessibleName(txt("Repository status", "Trạng thái kho mã"));
        filterState->addItem(txt("All statuses", "Mọi trạng thái"), QString{});
        filterState->addItem(txt("Verification needs attention", "Kiểm chứng cần xử lý"), "verification-attention");
        for (const auto *code : {"clean", "modified", "unavailable", "stale", "loading", "refreshing", "unobserved"})
            filterState->addItem(stateText(code), QString::fromLatin1(code));
        filterState->setCurrentIndex(qMax(0, filterState->findData(current)));
        updateRootLabel();
        model->setHeaders({txt("Repository", "Kho mã"), txt("Local path", "Đường dẫn"), txt("Branch", "Nhánh"), "HEAD",
            txt("Git status", "Trạng thái Git"), txt("Local upstream", "Upstream cục bộ"), txt("Manifests", "Manifest"),
            txt("Profile", "Hồ sơ"), txt("Verification status", "Trạng thái kiểm chứng")});
        const QStringList captions{txt("Identity", "Danh tính"), txt("Local checkout", "Checkout cục bộ"),
            txt("Discovery scope", "Phạm vi dò tìm"), txt("Branch", "Nhánh"),
            txt("Current HEAD", "HEAD hiện tại"), txt("Local upstream", "Upstream cục bộ"), txt("Detected manifests", "Manifest đã phát hiện"),
            txt("Last observed", "Quan sát lần cuối"),
            txt("Verification revision", "Revision kiểm chứng"), txt("Saved product profile", "Hồ sơ sản phẩm đã lưu")};
        for (int i = 0; i < DetailCount; ++i) labels.at(i)->setText(captions.at(i));
        refill();
        updateSummary();
    }

    RepositoryWorkspace *page;
    DashboardConnection connection;
    QSettings &settings;
    bool vietnamese;
    bool customSplit = false;
    QString approvedRoot, canonicalRoot, activePath, viewedPath, probing, gitTool, scanError, persistenceError;
    std::optional<Activation> activation;
    std::optional<BindingEdit> bindingEdit;
    RepositoryDiscovery::State discoveryState = RepositoryDiscovery::State::Loading;
    QDateTime scanObservedAt;
    QStringList pending;
    QList<Entry> entries;
    RepositoryListModel *model = nullptr;
    RepositoryFilter *proxy = nullptr;
    QTableView *table = nullptr;
    DashboardSplitter *splitter = nullptr;
    QLineEdit *search = nullptr;
    QAction *searchIcon = nullptr;
    QComboBox *filterState = nullptr;
    QLabel *hint = nullptr, *title = nullptr, *context = nullptr, *problem = nullptr;
    QFormLayout *details = nullptr;
    QList<QLabel *> labels, values;
    DashboardStatus *status = nullptr;
    DashboardProcess *discovery = nullptr, *probe = nullptr;
    QTimer filter;
    QPushButton *refresh = nullptr, *configure = nullptr, *activate = nullptr, *edit = nullptr;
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
    for (const auto &entry : std::as_const(state_->entries)) {
        auto binding = entry.context();
        // A saved profile can block activation while the exact revision still scopes recorded evidence.
        binding.revision = entry.binding.revision;
        binding.verificationProblem = entry.problem();
        binding.inDiscoveryRoot = state_->inDiscoveryRoot(binding.path);
        bindings.append(binding);
    }
    return bindings;
}

RepositoryDiscovery RepositoryWorkspace::discoveryObservation() const
{
    return {state_->discoveryState, state_->approvedRoot, state_->scanError, state_->scanObservedAt};
}

void RepositoryWorkspace::focusRepository(const QString &path, const QString &expectedRevision,
                                          std::function<void(const QString &)> finished)
{
    state_->requestActivation(path, expectedRevision, std::move(finished));
}

QStringList RepositoryWorkspace::registeredPaths() const
{
    QStringList paths;
    for (const auto &entry : std::as_const(state_->entries)) paths.append(entry.binding.path);
    return paths;
}

RepositoryWorkspace::ProfileUpdate RepositoryWorkspace::setProfile(const QString &repository, const QString &profile)
{
    return state_->setProfile(repository, profile);
}

void RepositoryWorkspace::retranslate(bool vietnamese) { state_->applyLanguage(vietnamese); }

void RepositoryWorkspace::setInk(const QColor &ink)
{
    state_->model->setInk(ink);
    state_->configure->setIcon(dashboardOutlineIcon(DashboardGlyph::Settings, ink));
    state_->refresh->setIcon(dashboardOutlineIcon(DashboardGlyph::Refresh, ink));
    state_->searchIcon->setIcon(dashboardOutlineIcon(DashboardGlyph::Search, ink));
}

namespace {

using DashboardTools::ToolDefinition;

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
    const auto program = tool.program;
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
    for (const auto &tool : DashboardTools::catalog()) {
        if (toolId != tool.id) continue;
        return configuredPath.isEmpty() ? detectRegistryTool(tool) : localExecutable(configuredPath);
    }
    return {};
}

QString dashboardLocalGit() { return installed("git"); }

static QString environmentKey(const QString &checkout)
{
    auto path = QDir::cleanPath(QDir::fromNativeSeparators(checkout));
#ifdef Q_OS_WIN
    path = path.toCaseFolded();
#endif
    return "workspace/environments/" + QString::fromLatin1(
        QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex()) + "/";
}

QString dashboardToolSettingsKey(const QSettings &settings, const QString &checkout, const QString &toolId)
{
    const auto key = environmentKey(checkout);
    if (!checkout.isEmpty() && settings.value(key + "isolated", false).toBool())
        return key + "tools/" + toolId;
    return "workspace/tools/" + toolId;
}

struct ToolsWorkspace::State : QObject {
    State(ToolsWorkspace *parent, const DashboardConnection &workbench, QSettings &preferences, bool vi)
        : page(parent), connection(workbench), settings(preferences), vietnamese(vi)
    {
        page->setObjectName("toolsWorkspace");
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(10);
        auto heading = [](const char *name) {
            auto *label = note(name);
            auto font = label->font();
            font.setBold(true);
            label->setFont(font);
            label->setProperty("toolsHeading", true);
            return label;
        };
        auto scroll = [](QWidget *content) {
            auto *area = new QScrollArea;
            area->setFrameShape(QFrame::NoFrame);
            area->setWidgetResizable(true);
            area->setWidget(content);
            area->setMinimumHeight(115);
            return area;
        };
        tabs = new DashboardTabWidget;
        layout->addWidget(tabs);
        auto *tools = new QWidget;
        auto *toolsLayout = new QVBoxLayout(tools);
        toolsLayout->setContentsMargins(0, 11, 0, 0);
        auto *controls = new DashboardControlRow;
        scope = new DashboardComboBox;
        scope->setObjectName("environmentScope");
        controls->addWidget(scope);
        toolSearch = new QLineEdit;
        toolSearch->setObjectName("toolSearch");
        controls->addWidget(toolSearch, 1);
        toolSearch->setClearButtonEnabled(true);
        statusFilter = new DashboardComboBox;
        statusFilter->setObjectName("toolStatusFilter");
        controls->addWidget(statusFilter);
        refresh = action(controls, "toolRefresh");
        refresh->setProperty("primary", true);
        toolsLayout->addLayout(controls);
        auto *inventory = new DashboardTools::AdaptiveSplit("toolSplit", 940);
        toolsLayout->addWidget(inventory, 1);
        toolModel = new RegistryModel(this, 0);
        toolProxy = new DashboardTools::ToolFilter(this);
        toolProxy->setSourceModel(toolModel);
        toolTable = catalog(toolProxy, "toolTable");
        DashboardTools::installStatusIndicators(toolTable);
        toolTable->sortByColumn(0, Qt::AscendingOrder);
        toolTable->horizontalHeader()->setStretchLastSection(true);
        new DashboardColumns(toolTable, settings, "workspace/toolInventoryWidths", {175, 128, 150, 165});
        inventory->addWidget(toolTable);
        auto *details = new QWidget;
        auto *info = new QVBoxLayout(details);
        info->setContentsMargins(14, 10, 14, 10);
        info->setSpacing(12);
        toolName = heading("toolName");
        info->addWidget(toolName);
        toolState = note("toolState");
        info->addWidget(toolState);
        toolPath = new QLineEdit;
        toolPath->setObjectName("toolPath");
        toolPath->setReadOnly(true);
        info->addWidget(toolPath);
        auto *paths = new DashboardControlRow;
        toolBrowse = action(paths, "toolBrowse");
        repair = action(paths, "toolRepair");
        info->addLayout(paths);
        toolInfo = note("toolDetails");
        toolInfo->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        info->addWidget(toolInfo);
        auto *actions = new DashboardControlRow;
        version = action(actions, "toolValidate");
        useTool = action(actions, "toolOpenProductProfile");
        info->addLayout(actions);
        diagnostics = new DashboardDisclosure("toolDiagnostics");
        info->addWidget(diagnostics);
        auto *evidenceBody = new QWidget;
        auto *evidenceLayout = new QVBoxLayout(evidenceBody);
        evidenceLayout->setContentsMargins(10, 0, 0, 0);
        evidence = note("toolEvidence");
        evidence->setTextInteractionFlags(Qt::TextSelectableByMouse);
        evidenceLayout->addWidget(evidence);
        reportsLink = action(evidenceLayout, "toolsReports");
        info->addWidget(evidenceBody);
        diagnostics->setContent(evidenceBody);
        connect(reportsLink, &QPushButton::clicked, this, [this] { emit page->destinationRequested("Evidence"); });
        info->addStretch();
        auto *inspector = scroll(details);
        inspector->setObjectName("toolInspector");
        inspector->setProperty("dashboardSurface", true);
        inventory->addWidget(inspector);
        inventory->setSizes({690, 355});
        inventory->restoreState(settings.value("workspace/toolsSplit").toByteArray());
        connect(inventory, &QSplitter::splitterMoved, this, [this, inventory] {
            settings.setValue("workspace/toolsSplit", inventory->saveState());
        });
        scanStatus = note("toolScanStatus");
        scanStatus->hide();
        toolsLayout->insertWidget(1, scanStatus);
        connect(useTool, &QPushButton::clicked, this, [this] {
            const auto row = toolRow();
            if (row < 0 || DashboardTools::catalog().at(row).adapter.isEmpty()) return;
            const auto adapterId = DashboardTools::catalog().at(row).adapter;
            page->showProfiles();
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
        auto *environmentPage = new QWidget;
        auto *environmentLayout = new QVBoxLayout(environmentPage);
        environmentLayout->setContentsMargins(0, 11, 0, 0);
        environmentRead = new QPushButton;
        environmentRead->setObjectName("managedToolchainsRefresh");
        auto *envBar = new DashboardControlRow;
        environmentTitle = heading("environmentTitle");
        envBar->addWidget(environmentTitle, 1);
        environmentRead->setProperty("primary", true);
        envBar->addWidget(environmentRead);
        environmentLayout->addLayout(envBar);
        environmentSearch = new QLineEdit;
        environmentSearch->setObjectName("environmentSearch");
        environmentSearch->setClearButtonEnabled(true);
        environmentLayout->addWidget(environmentSearch);
        environmentSummary = note("environmentSummary");
        environmentSummary->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        environmentSummary->setMargin(16);
        environmentSummary->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        environmentSummary->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        environmentLayout->addWidget(environmentSummary);
        auto *statusRow = new DashboardControlRow;
        detectedCount = note("environmentDetected");
        missingCount = note("environmentMissing");
        for (auto *badge : {detectedCount, missingCount}) {
            badge->setWordWrap(false);
            badge->setProperty("statusChip", badge == detectedCount ? "positive" : "warning");
            badge->hide();
            statusRow->addWidget(badge);
        }
        statusRow->addStretch();
        environmentLayout->addLayout(statusRow);
        environmentModel = new RegistryModel(this, 0);
        auto *proxy = new QSortFilterProxyModel(this);
        proxy->setSourceModel(environmentModel);
        proxy->setFilterKeyColumn(-1);
        proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
        connect(environmentSearch, &QLineEdit::textChanged, proxy, &QSortFilterProxyModel::setFilterFixedString);
        environmentTable = catalog(proxy, "environmentTools");
        environmentTable->sortByColumn(0, Qt::AscendingOrder);
        new DashboardColumns(environmentTable, settings, "workspace/environmentWidths", {165, 150, 145, 175, 310});
        environmentLayout->addWidget(environmentTable, 2);
        environmentTable->hide();
        environmentEmpty = new QWidget;
        environmentLayout->addWidget(environmentEmpty, 1);
        environmentRaw = new DashboardDisclosure("environmentRaw");
        environmentLayout->addWidget(environmentRaw);
        environmentRaw->hide();
        environmentInfo = new DashboardCodeView;
        environmentInfo->setObjectName("managedToolchainsResult");
        environmentInfo->setReadOnly(true);
        environmentLayout->addWidget(environmentInfo, 1);
        environmentRaw->setContent(environmentInfo);
        connect(environmentInfo, &QPlainTextEdit::textChanged, this, [this] {
            const auto message = environmentInfo->toPlainText();
            if (!message.startsWith('{')) {
                environmentSummary->setText(message);
                environmentSummary->show();
            }
        });
        connect(environmentRead, &QPushButton::clicked, this, [this] { readManagedEnvironment(); });

        editor = new QWidget(page);
        editor->hide();
        auto *editorLayout = new QVBoxLayout(editor);
        editorLayout->setContentsMargins(0, 11, 0, 0);
        profileStatus = note("productProfileStatus");
        auto *recommendations = new DashboardControlRow;
        suggestionTitle = heading("suggestionTitle");
        suggestionTitle->setWordWrap(false);
        recommendations->addWidget(suggestionTitle);
        suggestions = new DashboardComboBox;
        suggestions->setObjectName("repositoryWorkloadSuggestions");
        recommendations->addWidget(suggestions, 1);
        applySuggestion = action(recommendations, "useRepositoryWorkload");
        editorLayout->addLayout(recommendations);
        auto *split = new DashboardTools::AdaptiveSplit("profileEditorSplit", 850);

        auto *formPage = new QWidget;
        auto *left = new QVBoxLayout(formPage);
        left->setContentsMargins(8, 8, 8, 8);
        configureTitle = heading("configureTitle");
        left->addWidget(configureTitle);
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
        left->addLayout(form);
        advanced = new DashboardDisclosure("profileAdvanced");
        left->addWidget(advanced);
        auto *extra = new QWidget;
        auto *pathsForm = new QFormLayout(extra);
        pathsForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
        pathsForm->setContentsMargins(0, 0, 0, 0);
        executable = input(pathsForm, &executableLabel, "productProfileExecutable", &exeBrowse, "productProfileExecutableBrowse");
        guide = input(pathsForm, &guideLabel, "productProfileOwnerGuide", &guideBrowse, "productProfileOwnerGuideBrowse");
        dependencies = input(pathsForm, &dependencyLabel, "productProfileDependencyRoot", &dependencyBrowse, "productProfileDependencyBrowse");
        browsers = input(pathsForm, &browserLabel, "productProfileBrowserRoot", &browserBrowse, "productProfileBrowserBrowse");
        left->addWidget(extra);
        advanced->setContent(extra);
        auto *edit = new DashboardControlRow;
        update = action(edit, "productProfileStoreCheck");
        remove = action(edit, "productProfileRemoveCheck");
        discard = action(edit, "discardCheckChanges");
        connect(discard, &QPushButton::clicked, this, [this] {
            if (QMessageBox::question(page, discard->text(),
                txt("Discard changes to this check?", "Bỏ các thay đổi của phép kiểm này?"),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
                editCheck();
                profileStatus->setText(txt("Draft not verified", "Bản nháp chưa xác minh"));
            }
        });
        left->addLayout(edit);
        left->addStretch(1);
        auto *loadbar = new DashboardControlRow;
        load = action(loadbar, "productProfileLoad");
        validate = action(loadbar, "productProfileValidate");
        preview = action(loadbar, "productProfilePreview");
        save = action(loadbar, "productProfileSave");
        auto *outputPage = new QFrame;
        outputPage->setProperty("dashboardSurface", true);
        auto *right = new QVBoxLayout(outputPage);
        right->setContentsMargins(12, 8, 8, 8);
        reviewTitle = heading("reviewTitle");
        right->addWidget(reviewTitle);
        right->addWidget(profileStatus);
        review = note("profileReview");
        review->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        review->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        right->addWidget(scroll(review), 1);
        profileRaw = new DashboardDisclosure("profileRaw");
        right->addWidget(profileRaw);
        previewText = new DashboardCodeView;
        previewText->setObjectName("productProfileResult");
        previewText->setReadOnly(true);
        right->addWidget(previewText, 1);
        profileRaw->setContent(previewText);
        auto *profileForm = scroll(formPage);
        profileForm->setProperty("dashboardSurface", true);
        split->addWidget(profileForm);
        split->addWidget(outputPage);
        split->setSizes({565, 435});
        editorLayout->addWidget(split, 1);
        editorLayout->addLayout(loadbar);
        for (const auto glyph : {DashboardGlyph::Layers, DashboardGlyph::Tools}) {
            auto *host = new QWidget;
            auto *box = new QVBoxLayout(host);
            box->setContentsMargins(0, 0, 0, 0);
            tabs->addNavigationTab(host, {}, glyph);
        }
        tabs->widget(0)->layout()->addWidget(environmentPage);
        tabs->addNavigationTab(tools, {}, DashboardGlyph::Edit);
        connect(tabs, &QTabWidget::currentChanged, this, [this, environmentPage](int index) {
            if (index == 2) return;
            tabs->widget(index)->layout()->addWidget(environmentPage);
            environmentPage->show();
            inventoryMode = index == 1;
            environmentSearch->clear();
            clearEnvironment();
        });

        auto filter = [this] {
            toolProxy->setCriteria(statusFilter->currentData().toInt(), toolSearch->text());
            if (!toolTable->currentIndex().isValid()) toolTable->setCurrentIndex(toolProxy->index(0, 0));
            showTool();
        };
        refresh->setIcon(dashboardOutlineIcon(DashboardGlyph::Refresh, Qt::white));
        environmentRead->setIcon(dashboardOutlineIcon(DashboardGlyph::Layers, Qt::white));
        connect(scope, &QComboBox::activated, this, [this](int choice) {
            if (selected.path.isEmpty()) return;
            settings.setValue(environmentKey(selected.path) + "isolated", choice == 1);
            settings.sync();
            if (settings.status() != QSettings::NoError)
                scanStatus->setText(txt("Cannot save profile scope.", "Không lưu được phạm vi hồ sơ."));
            invalidate();
            clearEnvironment();
            versions.clear();
            toolErrors.clear();
            refreshTools(true);
        });
        connect(toolSearch, &QLineEdit::textChanged, this, filter);
        connect(statusFilter, &QComboBox::currentIndexChanged, this, filter);
        connect(toolTable->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { showTool(); });
        connect(refresh, &QPushButton::clicked, this, [this] {
            invalidate();
            refreshTools(true);
            inspectHistory();
        });
        connect(toolBrowse, &QPushButton::clicked, this, [this] { configureTool(false); });
        connect(repair, &QPushButton::clicked, this, [this] { configureTool(true); });
        connect(version, &QPushButton::clicked, this, [this] { validateTool(); });
        connect(adapter, &QComboBox::currentIndexChanged, this, [this] {
            if (!changingForm)
                fillSuggestions(true);
        });
        connect(checkList, &QComboBox::currentIndexChanged, this, [this] { editCheck(); });
        connect(suggestions, &QComboBox::currentIndexChanged, this, [this](int index) {
            applySuggestion->setEnabled(index >= 0 && !formDirty && !checking);
        });
        connect(applySuggestion, &QPushButton::clicked, this, [this] { useSuggestedWorkload(); });
        for (auto *field : {id, selector->lineEdit(), executable, guide, dependencies, browsers})
            connect(field, &QLineEdit::textEdited, this, [this] { markFormEdited(); });
        connect(adapter, &QComboBox::activated, this, [this] { markFormEdited(); });
        connect(selector, &QComboBox::activated, this, [this] { markFormEdited(); });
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
        if (!selected.path.isEmpty()) {
            drafts[worktreeKey] = checks;
            if (formDirty)
                edits[worktreeKey] = {checkList->currentIndex(), adapter->currentIndex(), id->text(),
                    selector->currentText(), executable->text(), guide->text(), dependencies->text(), browsers->text()};
            else edits.remove(worktreeKey);
        }
        const bool different = !samePath(selected.path, repository.path) || selected.revision != repository.revision;
        selected = repository;
        syncScope();
        clearEnvironment();
        invalidate();
        history = {};
        if (different) {
            toolErrors.clear();
            const QString key = selected.path + '\n' + selected.revision;
            checks = drafts.value(key);
            if (checks.isEmpty() && !selected.profile.isEmpty())
                loadProfile(selected.profile);
        } else if (!selected.profile.isEmpty() && checks.isEmpty()) {
            loadProfile(selected.profile);
        }
        refreshWorkloads();
        const auto key = selected.path + '\n' + selected.revision;
        refreshChecks(edits.contains(key) ? edits.value(key).position : (checks.isEmpty() ? 0 : 1));
        if (edits.contains(key)) {
            const auto edit = edits.value(key);
            adapter->setCurrentIndex(edit.adapter);
            id->setText(edit.id);
            selector->setEditText(edit.selector);
            executable->setText(edit.program);
            guide->setText(edit.guide);
            dependencies->setText(edit.dependencies);
            browsers->setText(edit.browsers);
            markFormEdited();
        }
        refreshTools();
        inspectHistory();
    }

    QString environmentHint() const
    {
        if (inventoryMode) return txt("Read installed tools and their executable identities from Toolchains.",
                                      "Đọc các công cụ đã cài và định danh tệp thực thi từ Toolchains.");
        return selected.path.isEmpty()
            ? txt("Open Inventory or select a repository to resolve its requirements.",
                  "Xem danh sách đã cài hoặc chọn kho mã để kiểm tra các yêu cầu.")
            : txt("Check this repository’s toolchain requirements against this machine.\n\nReview missing tools, versions and executable paths before configuring checks. No workload will run.",
                  "Đối chiếu yêu cầu toolchain của kho với máy này.\n\nXem công cụ còn thiếu, phiên bản và đường dẫn trước khi cấu hình phép kiểm. Thao tác này không chạy tác vụ.");
    }

    void clearEnvironment()
    {
        auto previous = environmentProcess;
        environmentProcess.clear();
        if (previous) previous->cancel();
        environmentRead->setEnabled(inventoryMode || !selected.path.isEmpty());
        environmentRead->setText(inventoryMode ? txt("Read inventory", "Đọc danh mục")
                                               : txt("Resolve environment", "Phân giải môi trường"));
        environmentObservation = {};
        environmentInfo->clear();
        environmentSummary->setText(environmentHint());
        environmentSummary->show();
        environmentTable->hide();
        detectedCount->hide();
        missingCount->hide();
        environmentEmpty->show();
        environmentRaw->setChecked(false);
        environmentRaw->hide();
        environmentModel->setRows({});
    }

    void readManagedEnvironment()
    {
        clearEnvironment();
        if (!inventoryMode && selected.path.isEmpty()) return;
        const auto path = selected.path;
        const auto revision = selected.revision;
        const auto executable = toolchainsClient();
        if (executable.isEmpty()) {
            environmentInfo->setPlainText(txt("Toolchains client unavailable or its checksum changed. Run Setup.ps1 or review CIRNET_TOOLCHAINS_EXE.",
                                               "Client Toolchains không khả dụng hoặc mã băm đã đổi. Chạy Setup.ps1 hoặc kiểm tra CIRNET_TOOLCHAINS_EXE."));
            return;
        }
        QJsonObject action{{"action", inventoryMode ? "inventory" : "resolve"}};
        if (!inventoryMode) {
            action.insert("repository", path);
            if (exactRevision(revision)) {
                action.insert("revision", revision);
                action.insert("verification", true);
            }
        }
        DashboardCommand command;
        command.program = executable;
        command.arguments = {"request", "--start"};
        command.input = QJsonDocument(QJsonObject{{"version", 1}, {"request", action}}).toJson(QJsonDocument::Compact);
        command.timeoutMs = 85000;
        command.parseJson = true;
        environmentRead->setEnabled(false);
        environmentInfo->setPlainText(txt("Resolving local toolchains…", "Đang phân giải toolchain cục bộ…"));
        environmentProcess = new DashboardProcess(std::move(command), this);
        connect(environmentProcess, &DashboardProcess::completed, this,
                [this, path, revision, executable, process = environmentProcess](const auto &result) {
            process->deleteLater();
            if (environmentProcess != process) return;
            environmentProcess.clear();
            environmentRead->setEnabled(true);
            if (path != selected.path || revision != selected.revision) return;
            const auto reply = result.json;
            if (result.failure != DashboardCommandResult::Failure::None
                || result.exitCode != 0 || reply.value("version").toInt() != 1 || !reply.value("ok").toBool()) {
                const auto error = reply.value("error").toObject().value("message").toString();
                environmentInfo->setPlainText(error.isEmpty()
                    ? txt("The Toolchains client did not return a valid response.", "Client Toolchains không trả về phản hồi hợp lệ.")
                    : error);
                return;
            }
            const auto data = reply.value("result").toObject();
            if (toolchainsClient() != executable || !reply.value("result").isObject()
                || (!inventoryMode && (data.value("schema").toInt() != 1
                    || !samePath(data.value("repository").toString(), path)
                    || (exactRevision(revision) && (data.value("revision").toString() != revision
                                                   || !data.value("verification").toBool()))
                    || !data.value("tools").isArray() || !data.value("missing").isObject()
                    || !QRegularExpression("^[a-f0-9]{64}$").match(data.value("fingerprint").toString()).hasMatch()))) {
                environmentInfo->setPlainText(txt("Blocked: invalid or stale environment identity. Resolve again.",
                                                  "Bị chặn: định danh môi trường sai hoặc cũ. Hãy phân giải lại."));
                return;
            }
            environmentObservation = QJsonDocument(data);
            environmentInfo->setPlainText(QString::fromUtf8(environmentObservation.toJson()));
            displayEnvironment(data);
        });
    }

    void displayEnvironment(const QJsonObject &result)
    {
        const auto rows = DashboardTools::environmentRows(result, inventoryMode, vietnamese);
        environmentModel->setRows(rows);
        environmentTable->setVisible(!rows.isEmpty());
        environmentEmpty->setVisible(rows.isEmpty());
        environmentRaw->show();
        const auto counts = DashboardTools::environmentCounts(rows);
        detectedCount->setText(txt("Detected %1", "Đã tìm thấy %1").arg(counts.detected));
        missingCount->setText(txt("Missing %1", "Còn thiếu %1").arg(counts.missing));
        detectedCount->setVisible(!rows.isEmpty());
        missingCount->setVisible(!rows.isEmpty());
        environmentSummary->setText(rows.isEmpty()
            ? txt("No tool details returned. See the technical response.",
                  "Không có thông tin công cụ. Xem phản hồi kỹ thuật.")
            : QString{});
        environmentSummary->setVisible(rows.isEmpty());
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

    void syncScope()
    {
        scope->setEnabled(!selected.path.isEmpty());
        scope->setCurrentIndex(!selected.path.isEmpty() && settings.value(environmentKey(selected.path) + "isolated", false).toBool() ? 1 : 0);
        scope->setToolTip(QDir::toNativeSeparators(selected.path));
    }

    QString configuredPath(const ToolDefinition &tool) const
    {
        return settings.value(dashboardToolSettingsKey(settings, selected.path, tool.id)).toString();
    }

    QString effective(const ToolDefinition &tool) const
    {
        return toolObservation.paths.value(tool.id);
    }

    int toolRow() const
    {
        const QModelIndex current = toolTable->currentIndex();
        return current.isValid() ? toolProxy->mapToSource(current).row() : -1;
    }

    DashboardTools::Readiness readiness(const ToolDefinition &tool) const
    {
        return DashboardTools::readiness(checks, readyChecks, tool.adapter, effective(tool));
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
        const QString package = packageTool(tool.id);
        if (!package.isEmpty() && !selected.path.isEmpty())
            return toolObservation.versions.value(package);
        const auto versionRecord = versions.value(tool.id);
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
        for (const auto &tool : DashboardTools::catalog()) bindings.insert(tool.id, configuredPath(tool));
        if (!force && toolRepository.path == selected.path && toolRepository.revision == selected.revision
            && toolBindings == bindings && toolHistory == history && toolChecks == checks && (toolRead || toolObserved)) {
            paintTools();
            return;
        }
        if (toolRead) {
            toolRead->cancel();
            toolRead->deleteLater();
        }
        scanStatus->setText(txt("Scanning tools…", "Đang quét công cụ…"));
        scanStatus->show();
        refresh->setEnabled(false);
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
            for (const auto &tool : DashboardTools::catalog()) {
                const QString name = tool.id;
                const QString program = tool.program;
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
                if (!tool.reference.isEmpty() && QFileInfo(QDir(referenceRoot).filePath(tool.reference)).isDir())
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
            refresh->setEnabled(true);
            if (result.failure != DashboardCommandResult::Failure::None) {
                toolObserved = false;
                toolObservation = {};
                paintTools();
                scanStatus->setText(txt("Discovery failed. Rescan to retry.", "Không dò được công cụ. Hãy quét lại."));
                return;
            }
            toolObservation = std::move(*observed);
            toolObserved = true;
            scanStatus->clear();
            scanStatus->hide();
            refreshWorkloads();
            const auto choice = selector->currentText();
            const QSignalBlocker selectorSignals(selector);
            const bool fresh = !formDirty && checkList->currentIndex() == 0;
            fillSuggestions(fresh);
            if (!fresh || !choice.isEmpty()) selector->setEditText(choice);
            paintTools();
        });
        paintTools();
    }

    void paintTools()
    {
        const int previous = toolRow();
        QList<QStringList> rows;
        QStringList searchPaths;
        QList<int> flags;
        for (const auto &tool : DashboardTools::catalog()) {
            const QString id = tool.id;
            const QString path = effective(tool);
            const bool hasBinding = !configuredPath(tool).isEmpty();
            const QString package = packageTool(id);
            const bool missing = !package.isEmpty() && !toolObservation.packages.contains(package);
            const auto state = readiness(tool);
            const bool external = tool.adapter.isEmpty();
            const bool detected = toolObserved && !path.isEmpty() && !missing;
            const bool blocked = !verifiedDraft.isEmpty() && state.ready < state.total;
            const bool attention = toolObserved && ((!external && (!detected || blocked)) || (hasBinding && path.isEmpty()));
            flags << ((external ? DashboardTools::ToolFilter::External : 0)
                      | (detected ? DashboardTools::ToolFilter::Detected : 0)
                      | (attention ? DashboardTools::ToolFilter::Attention : 0));
            searchPaths << QDir::toNativeSeparators(path + " " + configuredPath(tool));
            const auto local = !toolObserved ? (toolRead ? txt("Scanning…", "Đang quét…") : txt("Unknown", "Chưa rõ"))
                : path.isEmpty() ? (hasBinding ? txt("Invalid path", "Sai đường dẫn") : txt("Not found", "Chưa thấy"))
                : missing ? (selected.path.isEmpty() ? txt("Runtime only", "Chỉ runtime") : txt("Missing package", "Thiếu gói"))
                : txt("Detected", "Đã tìm thấy");
            const auto project = external ? txt("External workflow", "Quy trình riêng")
                : !exactRevision(selected.revision) ? txt("No revision", "Chưa ghim")
                : !detected ? txt("Blocked", "Bị chặn")
                : !state.total ? txt("No checks", "Chưa cấu hình")
                : !state.matched ? txt("Path mismatch", "Khác đường dẫn")
                : verifiedDraft.isEmpty() ? txt("Not verified", "Chưa xác minh")
                : txt("%1/%2 ready", "%1/%2 sẵn sàng").arg(state.ready).arg(state.total);
            rows.append({tool.name, toolVersion(tool).isEmpty() ? QStringLiteral("—") : toolVersion(tool),
                         local, project});
        }
        toolProxy->setMetadata(searchPaths, flags);
        toolModel->setRows(std::move(rows));
        const auto index = toolProxy->mapFromSource(toolModel->index(previous, 0));
        toolTable->setCurrentIndex(index.isValid() ? index : toolProxy->index(0, 0));
        showTool();
    }

    void showTool()
    {
        const int row = toolRow();
        toolBrowse->setEnabled(row >= 0 && !toolRead);
        repair->setEnabled(row >= 0 && !toolRead);
        repair->setVisible(row >= 0 && !configuredPath(DashboardTools::catalog().at(row)).isEmpty());
        version->setEnabled(row >= 0 && !toolRead && !effective(DashboardTools::catalog().at(row)).isEmpty());
        useTool->setVisible(row >= 0 && !DashboardTools::catalog().at(row).adapter.isEmpty());
        useTool->setEnabled(exactRevision(selected.revision));
        toolName->clear();
        toolState->clear();
        toolPath->clear();
        toolPath->setToolTip({});
        toolPath->setPlaceholderText(txt("No executable found", "Chưa tìm thấy tệp thực thi"));
        evidence->clear();
        if (row < 0) {
            toolInfo->setText(txt("No matching tools. Try a different filter.", "Không có công cụ phù hợp. Hãy đổi bộ lọc."));
            return;
        }
        const auto &tool = DashboardTools::catalog().at(row);
        const auto package = packageTool(tool.id);
        const bool manual = !configuredPath(tool).isEmpty();
        toolName->setText(tool.name + "   " + toolVersion(tool));
        toolState->setText(toolModel->index(row, 2).data().toString() + "   ·   " +
                           toolModel->index(row, 3).data().toString() + "\n" +
                           (package.isEmpty() ? txt("Executable", "Tệp thực thi") : txt("Node.js runtime", "Runtime Node.js"))
                           + "   ·   " + (manual ? txt("Manual", "Thủ công") : txt("Automatic", "Tự phát hiện")));
        toolPath->setText(QDir::toNativeSeparators(manual ? configuredPath(tool) : effective(tool)));
        toolPath->setToolTip(toolPath->text());
        toolPath->setCursorPosition(0);
        QStringList lines;
        if (manual && effective(tool).isEmpty())
            lines << txt("Choose an installed copy or reset automatic discovery.", "Chọn tệp đã cài hoặc khôi phục tự phát hiện.");
        if (!package.isEmpty() && !toolObservation.packages.contains(package))
            lines << txt("Check %1 in the repository’s node_modules. Node.js alone does not supply this package.",
                         "Kiểm tra %1 trong node_modules của kho. Node.js không bao gồm gói này.").arg(package);
        lines << (vietnamese ? tool.needsVi : tool.needs);
        if (tool.adapter.isEmpty()) {
            lines << txt("Use the repository owner's verified workflow and prerequisites. A Dashboard executable adapter is unavailable.",
                         "Dùng quy trình và các điều kiện đã được chủ kho xác nhận. Dashboard chưa có adapter thực thi cho công cụ này.");
        } else if (!readiness(tool).total || readiness(tool).ready < readiness(tool).total) {
            lines << txt("Open Product Profiles to select an owner workload, then validate and preview its exact command.",
                         "Mở Hồ sơ sản phẩm để chọn tác vụ của chủ kho, sau đó xác minh và xem trước lệnh chính xác.");
        }
        const QString repositoryParent = QFileInfo(connection.repository).absolutePath();
        const QString referenceRoot = QDir(QFileInfo(repositoryParent).absolutePath()).filePath("TOOLS");
        if (toolObservation.references.contains(tool.id))
            lines << txt("Local source reference", "Nguồn tham khảo cục bộ") + "  •  "
                + QDir::toNativeSeparators(QDir(referenceRoot).filePath(tool.reference));
        const QString error = toolErrors.value(tool.id);
        if (!error.isEmpty())
            lines << error;
        evidence->setText(toolObservation.evidence.value(tool.id,
            txt("No matching run", "Chưa có lượt chạy phù hợp")));
        toolInfo->setText(lines.join("\n\n"));
    }

    void configureTool(bool restore)
    {
        const int row = toolRow();
        if (row < 0)
            return;
        const auto &tool = DashboardTools::catalog().at(row);
        QString path;
        if (restore) {
            const auto detected = toolObservation.automatic.value(tool.id);
            const QString proposed = detected.isEmpty() ? txt("Not found", "Không tìm thấy") : QDir::toNativeSeparators(detected);
            if (QMessageBox::question(page, repair->text(),
                    txt("Remove the manual override?\n\nCurrent: %1\nAutomatic: %2",
                        "Xóa đường dẫn thủ công?\n\nHiện tại: %1\nTự phát hiện: %2")
                        .arg(QDir::toNativeSeparators(configuredPath(tool)), proposed),
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
                return;
        } else {
            path = localExecutable(QFileDialog::getOpenFileName(page, txt("Select the installed tool", "Chọn công cụ đã cài"), effective(tool)));
            if (path.isEmpty())
                return;
        }
        const QString toolId = tool.id;
        if (!path.isEmpty() && QFileInfo(path).fileName() != tool.program + suffix) {
            toolErrors[toolId] = txt("The executable filename does not match this tool.",
                                    "Tên tệp thực thi không khớp với công cụ.");
            showTool();
            return;
        }
        if (path.isEmpty())
            settings.remove(dashboardToolSettingsKey(settings, selected.path, toolId));
        else
            settings.setValue(dashboardToolSettingsKey(settings, selected.path, toolId), path);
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
        const auto &tool = DashboardTools::catalog().at(row);
        const QString toolId = tool.id;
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
            for (const auto &tool : DashboardTools::catalog()) {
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
        const auto current = suggestions->currentData();
        suggestions->clear();
        if (exactRevision(selected.revision)) {
            for (const auto &tool : DashboardTools::catalog()) {
                const auto key = tool.adapter;
                for (const auto &workload : toolObservation.selectors.value(key))
                    suggestions->addItem(tool.name + " · " + workload, QStringList{key, workload});
            }
        }
        suggestions->setPlaceholderText(txt("Choose a repository workload", "Chọn tác vụ phát hiện từ kho mã"));
        suggestions->setCurrentIndex(suggestions->count() ? qMax(0, suggestions->findData(current)) : -1);
        suggestions->setEnabled(suggestions->count() > 0);
        applySuggestion->setEnabled(suggestions->currentIndex() >= 0 && !formDirty && !checking);
    }

    void invalidProfile(const QString &message)
    {
        profileStatus->setText(message);
    }

    void invalidate()
    {
        verifiedDraft.clear();
        clearReview();
        profileStatus->setText(txt("Draft not verified", "Bản nháp chưa xác minh"));
        readyChecks.clear();
        ++profileGeneration;
        checking = false;
        updateActions();
    }

    void clearReview()
    {
        previewText->clear();
        profileRaw->setChecked(false);
        review->setText(exactRevision(selected.revision)
            ? txt("Add a check to the draft, then validate the profile before saving.",
                  "Thêm phép kiểm vào bản nháp rồi xác minh hồ sơ trước khi lưu.")
            : txt("Select a repository and an exact revision in Repositories.",
                  "Chọn kho mã và commit chính xác trong Kho mã."));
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
        clearReview();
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
        invalidate();
        paintTools();
        invalidProfile(txt("Update the draft or discard edits before switching checks.",
                           "Cập nhật bản nháp hoặc bỏ chỉnh sửa trước khi chuyển phép kiểm."));
        updateActions();
    }

    void updateActions()
    {
        const bool bound = exactRevision(selected.revision);
        const bool selectedCheck = checkList->currentIndex() > 0;
        update->setEnabled(bound && !checking);
        const bool canSwitch = !checking && !formDirty;
        for (QWidget *field : QList<QWidget *>{adapter, id, selector, executable, guide, dependencies, browsers,
                                               exeBrowse, guideBrowse, dependencyBrowse, browserBrowse})
            field->setEnabled(bound && !checking);
        discard->setVisible(formDirty);
        remove->setVisible(selectedCheck);
        remove->setEnabled(selectedCheck && canSwitch);
        checkList->setEnabled(bound && canSwitch);
        checkList->setVisible(!checks.isEmpty());
        listLabel->setVisible(!checks.isEmpty());
        load->setEnabled(bound && canSwitch);
        applySuggestion->setEnabled(canSwitch && suggestions->currentIndex() >= 0);
        update->setText(selectedCheck ? txt("Update draft", "Cập nhật nháp") : txt("Add to draft", "Thêm vào nháp"));
        validate->setProperty("primary", true);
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
            advanced->setChecked(true);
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
        refreshTools();
    }

    void removeCheck()
    {
        const int row = checkList->currentIndex() - 1;
        if (row >= 0 && QMessageBox::question(page, remove->text(),
                txt("Remove %1 from the draft?", "Bỏ %1 khỏi bản nháp?").arg(checkList->currentText()),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
            checks.removeAt(row);
            invalidate();
            refreshChecks();
            refreshTools();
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
        refreshChecks(1);
        refreshTools();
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
        clearReview();
        review->clear();
        if (!command) {
            verifiedDraft.clear();
            readyChecks.clear();
            paintTools();
        }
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
                    review->setText(txt("Review the check and its local prerequisites.", "Rà soát phép kiểm và các điều kiện cục bộ."));
                    updateActions();
                    return;
                }
                const auto result = response.value("result").toObject();
                previewText->setPlainText(QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Indented)));
                review->setText(DashboardTools::reviewSummary(result, command, vietnamese));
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
        invalidProfile(txt("Reviewed profile file saved.", "Đã lưu tệp hồ sơ đã rà soát."));
        emit page->profileSaved(selected.path, path);
    }

    void applyLanguage(bool vi)
    {
        vietnamese = vi;
        scope->clear();
        scope->addItem(txt("Workspace defaults", "Mặc định workspace"));
        scope->addItem(txt("This checkout", "Riêng kho này"));
        scope->setAccessibleName(txt("Tool override scope", "Phạm vi đường dẫn tùy chỉnh"));
        syncScope();
        tabs->setTabText(0, txt("Requirements", "Yêu cầu"));
        tabs->setTabText(1, txt("Inventory", "Danh mục"));
        tabs->setTabText(2, txt("Profiles", "Hồ sơ"));
        environmentSearch->setPlaceholderText(txt("Search tools, version, source or path", "Tìm công cụ, phiên bản, nguồn hoặc đường dẫn"));
        environmentSearch->setAccessibleName(environmentSearch->placeholderText());
        suggestionTitle->setText(txt("Suggested workload", "Tác vụ gợi ý"));
        configureTitle->setText(txt("Configure checks", "Cấu hình phép kiểm"));
        reviewTitle->setText(txt("Validate and review", "Xác minh và rà soát"));
        advanced->setText(txt("Advanced paths", "Đường dẫn nâng cao"));
        discard->setText(txt("Discard edits", "Bỏ chỉnh sửa"));
        environmentTitle->setText(txt("Local toolchains", "Toolchain cục bộ"));
        reportsLink->setText(txt("Reports & Evidence", "Báo cáo và bằng chứng"));
        environmentModel->setHeaders({txt("Tool", "Công cụ"), txt("Status", "Trạng thái"), txt("Version / constraint", "Phiên bản / yêu cầu"),
                                      txt("Source", "Nguồn"), txt("Executable", "Tệp thực thi")});
        if (environmentObservation.isObject()) displayEnvironment(environmentObservation.object());
        environmentRaw->setText(txt("Technical response", "Phản hồi kỹ thuật"));
        profileRaw->setText(environmentRaw->text());
        diagnostics->setText(txt("Execution evidence", "Bằng chứng thực thi"));
        if (environmentInfo->toPlainText().isEmpty()) environmentSummary->setText(environmentHint());
        if (previewText->toPlainText().isEmpty()) clearReview();
        const QSignalBlocker guard(statusFilter);
        const int filter = statusFilter->currentIndex();
        statusFilter->clear();
        statusFilter->addItem(txt("All tools", "Tất cả công cụ"), 0);
        statusFilter->addItem(txt("Needs attention", "Cần xử lý"), 1);
        statusFilter->addItem(txt("Detected", "Đã tìm thấy"), 2);
        statusFilter->addItem(txt("External workflow", "Quy trình riêng"), 4);
        statusFilter->setCurrentIndex(qMax(0, filter));
        statusFilter->setAccessibleName(txt("Tool status", "Trạng thái công cụ"));
        if (!checking && previewText->toPlainText().isEmpty())
            profileStatus->setText(formDirty ? txt("Unsaved check changes", "Phép kiểm có thay đổi chưa lưu")
                : txt("Draft not verified", "Bản nháp chưa xác minh"));
        toolPath->setAccessibleName(txt("Executable path", "Đường dẫn tệp thực thi"));
        environmentRead->setText(inventoryMode ? txt("Read inventory", "Đọc danh mục")
                                               : txt("Resolve environment", "Phân giải môi trường"));
        environmentRead->setEnabled(!environmentProcess && (inventoryMode || !selected.path.isEmpty()));
        toolSearch->setPlaceholderText(txt("Filter tool, path or readiness", "Lọc công cụ, đường dẫn hoặc khả năng chạy"));
        toolSearch->setAccessibleName(toolSearch->placeholderText());
        refresh->setText(txt("Rescan", "Quét lại"));
        toolBrowse->setText(txt("Choose path…", "Chọn đường dẫn…"));
        repair->setText(txt("Reset to automatic…", "Khôi phục tự động…"));
        version->setText(txt("Check version", "Kiểm tra phiên bản"));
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
        updateActions();
        remove->setText(txt("Remove check", "Bỏ phép kiểm"));
        load->setText(txt("Open…", "Mở…"));
        validate->setText(txt("Validate", "Xác minh"));
        preview->setText(txt("Preview command", "Xem trước lệnh"));
        applySuggestion->setText(txt("Use suggestion", "Dùng gợi ý"));
        useTool->setText(txt("Open Product Profiles", "Mở hồ sơ sản phẩm"));
        save->setText(txt("Save and associate…", "Lưu và gắn hồ sơ…"));
        toolModel->setHeaders({txt("Tool", "Công cụ"), txt("Version", "Phiên bản"),
                               txt("On this device", "Trên máy"), txt("Project", "Dự án")});
        const auto chosen = adapter->currentData().toString();
        const QSignalBlocker adapterBlock(adapter);
        adapter->clear();
        for (const auto &tool : DashboardTools::catalog()) {
            if (!tool.adapter.isEmpty())
                adapter->addItem(tool.name, tool.adapter);
        }
        if (!chosen.isEmpty())
            adapter->setCurrentIndex(adapter->findData(chosen));
        refreshWorkloads();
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
    QPointer<DashboardProcess> environmentProcess;
    QPushButton *environmentRead = nullptr;
    QPlainTextEdit *environmentInfo = nullptr;
    bool toolObserved = false;
    QSet<QString> readyChecks;
    QByteArray verifiedDraft;
    qsizetype profileGeneration = 0;
    bool checking = false;
    bool changingForm = false;
    bool formDirty = false;

    RegistryModel *toolModel = nullptr;
    DashboardTools::ToolFilter *toolProxy = nullptr;
    QTableView *toolTable = nullptr;
    DashboardTabWidget *tabs = nullptr;
    struct Edit {
        int position, adapter;
        QString id, selector, program, guide, dependencies, browsers;
    };
    QHash<QString, Edit> edits;
    QWidget *editor;
    QJsonDocument environmentObservation;
    bool inventoryMode = false;
    QComboBox *scope;
    QLineEdit *environmentSearch;
    RegistryModel *environmentModel;
    QTableView *environmentTable;
    QWidget *environmentEmpty;
    QPushButton *reportsLink;
    QLabel *detectedCount, *missingCount;
    QComboBox *statusFilter;
    QLineEdit *toolPath;
    QLabel *toolInfo, *toolName, *toolState, *scanStatus, *evidence;
    QLabel *configureTitle, *reviewTitle, *review, *suggestionTitle, *environmentTitle, *environmentSummary;
    DashboardDisclosure *diagnostics, *environmentRaw, *profileRaw, *advanced;
    QPushButton *discard;
    QPlainTextEdit *previewText = nullptr;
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
QWidget *ToolsWorkspace::productEditor() const { return state_->editor; }
void ToolsWorkspace::showProfiles() { emit productEditorRequested(); }
void ToolsWorkspace::retranslate(bool vietnamese) { state_->applyLanguage(vietnamese); }
