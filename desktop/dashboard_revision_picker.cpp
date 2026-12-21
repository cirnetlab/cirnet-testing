#include "dashboard_revision_picker.h"

#include "dashboard_icons.h"
#include "dashboard_process.h"
#include "dashboard_registry.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QPointer>
#include <QScreen>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>
#include <atomic>
#include <optional>
#include <utility>

namespace {
#ifdef Q_OS_WIN
constexpr auto pathCase = Qt::CaseInsensitive;
#else
constexpr auto pathCase = Qt::CaseSensitive;
#endif

bool exactCommit(const QString &sha)
{
    return sha.size() == 40 && std::all_of(sha.cbegin(), sha.cend(), [](QChar ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    });
}

QString pathKey(const QString &path)
{
    const auto local = QDir::fromNativeSeparators(path.trimmed());
    if (!QDir::isAbsolutePath(local) || local.startsWith("//") || local.contains(QChar::Null)) return {};
    return QDir::cleanPath(local);
}

struct Commit {
    QString sha, subject, date;
    qint64 time;
};

struct Catalog {
    QString head;
    QList<Commit> rows;
};

struct GitLog {
    QByteArray remainder;
    std::shared_ptr<Catalog> data = std::make_shared<Catalog>();

    void append(const QByteArray &chunk) {
        remainder.append(chunk);
        qsizetype start = 0;
        for (auto end = remainder.indexOf('\0', start); end >= 0; end = remainder.indexOf('\0', start)) {
            const QByteArrayView record(remainder.constData() + start, end - start);
            const auto second = record.indexOf('\t', 41);
            const auto third = second < 0 ? -1 : record.indexOf('\t', second + 1);
            if (record.size() > 40 && record[40] == '\t' && third > second) {
                const auto sha = QString::fromLatin1(record.first(40));
                if (exactCommit(sha))
                    data->rows.append({sha, QString::fromUtf8(record.sliced(third + 1)),
                        QString::fromLatin1(record.sliced(second + 1, third - second - 1)),
                        record.sliced(41, second - 41).toLongLong()});
            }
            start = end + 1;
        }
        remainder.remove(0, start);
    }
};

struct CacheEntry {
    QString path;
    qint64 recorded;
    std::shared_ptr<const Catalog> data;
};

QList<CacheEntry> &cache()
{
    static QList<CacheEntry> entries;
    return entries;
}

class CommitRows final : public QAbstractListModel {
public:
    explicit CommitRows(QObject *parent) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() || !catalog ? 0 : matches ? matches->size() : catalog->rows.size();
    }
    QVariant data(const QModelIndex &index, int role) const override {
        if (!index.isValid() || index.row() >= rowCount()) return {};
        const auto &commit = catalog->rows.at(matches ? matches->at(index.row()) : index.row());
        if (role == Qt::UserRole) return commit.sha;
        if (role == Qt::ToolTipRole) return commit.sha + '\n' + commit.subject + '\n' + commit.date;
        if (role != Qt::DisplayRole) return {};
        return (commit.sha == catalog->head ? QStringLiteral("HEAD · ") : QString{}) + commit.sha.left(12)
            + "  ·  " + commit.date + "  ·  " + commit.subject;
    }
    void replace(std::shared_ptr<const Catalog> source, std::optional<QList<int>> result = {}) {
        beginResetModel();
        catalog = std::move(source);
        matches = std::move(result);
        endResetModel();
    }
private:
    std::shared_ptr<const Catalog> catalog;
    std::optional<QList<int>> matches;
};

DashboardCommand readGit(const QString &repository, const QStringList &args)
{
    DashboardCommand command;
    command.program = dashboardLocalGit();
    command.directory = repository;
    command.arguments = QStringList{"--no-pager", "--no-optional-locks", "--no-replace-objects",
        "-c", "core.fsmonitor=false", "-C", repository} + args;
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto &key : environment.keys())
        if (key.startsWith("GIT_", Qt::CaseInsensitive)) environment.remove(key);
    environment.insert("GIT_TERMINAL_PROMPT", "0");
    environment.insert("GIT_NO_LAZY_FETCH", "1");
    environment.insert("GIT_ALLOW_PROTOCOL", "");
    command.environment = std::move(environment);
    command.loading = DashboardLoad::Background;
    command.timeoutMs = 15000;
    command.outputLimit = 16384;
    const bool gitAvailable = !command.program.isEmpty();
    command.preflight = [repository, gitAvailable] {
        return gitAvailable && QFileInfo(repository).isDir() && QFileInfo::exists(QDir(repository).filePath(".git"))
            ? QString{} : QStringLiteral("A local Git worktree is required.");
    };
    return command;
}

bool passed(const DashboardCommandResult &reply)
{
    return reply.failure == DashboardCommandResult::Failure::None && reply.exitCode == 0;
}
} // namespace

struct DashboardRevisionPicker::State final : QObject {
    State(DashboardRevisionPicker *owner, const char *editorName, bool vi)
        : widget(owner), vietnamese(vi)
    {
        auto *field = new QHBoxLayout(owner);
        field->setContentsMargins(0, 0, 0, 0);
        field->setSpacing(4);
        editor = new QLineEdit;
        editor->setObjectName(editorName);
        editor->setMinimumWidth(75);
        field->addWidget(editor, 1);
        button = new QToolButton;
        button->setObjectName(QString::fromLatin1(editorName) + "Dropdown");
        button->setProperty("revisionPickerControl", true);
        setDashboardDisclosureIcon(button, false);
        field->addWidget(button);

        popup = new QFrame(owner, Qt::Popup);
        popup->setObjectName("revisionPickerPopup");
        auto *layout = new QVBoxLayout(popup);
        layout->setContentsMargins(8, 8, 8, 8);
        layout->setSpacing(6);
        auto *bar = new QHBoxLayout;
        search = new QLineEdit;
        search->setClearButtonEnabled(true);
        search->setObjectName("revisionSearch");
        bar->addWidget(search, 1);
        refreshButton = new QToolButton;
        refreshButton->setObjectName("revisionRefresh");
        refreshButton->setProperty("revisionPickerControl", true);
        refreshButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
        bar->addWidget(refreshButton);
        layout->addLayout(bar);
        status = new QLabel;
        status->setObjectName("revisionPickerStatus");
        status->setWordWrap(true);
        layout->addWidget(status);
        view = new QListView;
        view->setObjectName("revisionCommitList");
        view->setUniformItemSizes(true);
        view->setMouseTracking(true);
        view->setLayoutMode(QListView::Batched);
        view->setBatchSize(256);
        view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        model = new CommitRows(view);
        view->setModel(model);
        layout->addWidget(view, 1);

        debounce.setSingleShot(true);
        debounce.setInterval(140);
        repositoryChanged.setSingleShot(true);
        repositoryChanged.setInterval(200);
        connect(&repositoryChanged, &QTimer::timeout, this, [this] { refresh(false); });
        connect(&debounce, &QTimer::timeout, this, [this] { filter(); });
        connect(search, &QLineEdit::textChanged, this, [this] {
            cancelFilter();
            debounce.start();
            updateStatus();
        });
        connect(button, &QToolButton::clicked, this, [this] { open(); });
        connect(refreshButton, &QToolButton::clicked, this, [this] { refresh(true); });
        connect(view, &QListView::clicked, this, [this](const QModelIndex &index) { choose(index); });
        connect(view, &QListView::activated, this, [this](const QModelIndex &index) { choose(index); });
        connect(view, &QListView::entered, view, &QListView::setCurrentIndex);
        search->installEventFilter(this);
        view->installEventFilter(this);
        popup->installEventFilter(this);
        editor->installEventFilter(this);
        localize();
    }

    ~State() override {
        cancelFilter();
        cancelRead();
    }

    QString text(const char *en, const char *vi) const { return QString::fromUtf8(vietnamese ? vi : en); }

    void localize() {
        editor->setPlaceholderText(text("Choose a commit or enter its full SHA", "Chọn commit hoặc nhập SHA đầy đủ"));
        button->setAccessibleName(text("Choose a commit", "Chọn commit"));
        button->setToolTip(button->accessibleName());
        search->setPlaceholderText(text("Search commit message or SHA", "Tìm nội dung commit hoặc SHA"));
        search->setAccessibleName(search->placeholderText());
        refreshButton->setText(text("Refresh", "Làm mới"));
        refreshButton->setAccessibleName(text("Refresh commit history", "Làm mới lịch sử commit"));
        refreshButton->setToolTip(refreshButton->accessibleName());
        view->setAccessibleName(text("Local commit history", "Lịch sử commit cục bộ"));
        updateStatus();
    }

    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == popup && event->type() == QEvent::Hide) setDashboardDisclosureIcon(button, false);
        if (event->type() == QEvent::KeyPress) {
            const auto *press = static_cast<QKeyEvent *>(event);
            const auto key = press->key();
            if (object == editor) {
                if (key != Qt::Key_Down || !(press->modifiers() & Qt::AltModifier)) return false;
                open();
                return true;
            }
            if (key == Qt::Key_Escape) {
                popup->hide();
                button->setFocus();
                return true;
            }
            if (object == search && key == Qt::Key_Down && model->rowCount()) {
                view->setCurrentIndex(model->index(0, 0));
                view->setFocus();
                return true;
            }
            if (object == search && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
                if (!debounce.isActive() && !searchToken && model->rowCount()) choose(model->index(0, 0));
                return true;
            }
        }
        return QObject::eventFilter(object, event);
    }

    void open() {
        const auto screen = widget->screen()->availableGeometry();
        const auto top = widget->mapToGlobal(QPoint(0, 0));
        const int width = qMin(qMax(430, widget->width()), screen.width());
        const int height = qMin(330, screen.height());
        const int below = top.y() + widget->height();
        const int y = below + height <= screen.bottom() + 1 ? below : top.y() - height;
        popup->setGeometry(qBound(screen.left(), top.x(), screen.right() - width + 1),
            qBound(screen.top(), y, screen.bottom() - height + 1), width, height);
        popup->setFont(widget->font());
        search->clear();
        filter();
        popup->show();
        setDashboardDisclosureIcon(button, true);
        search->setFocus();
        refresh(false);
    }

    void choose(const QModelIndex &index) {
        if (!popup->isVisible() || debounce.isActive() || searchToken) return;
        const auto sha = index.data(Qt::UserRole).toString();
        if (sha.isEmpty()) return;
        editor->setText(sha);
        popup->hide();
        editor->setFocus();
        emit widget->commitSelected(sha);
    }

    void updateStatus() {
        QString label;
        if (repository.isEmpty()) label = text("Select a local checkout.", "Chọn checkout cục bộ.");
        else if (loading) label = text("Reading local commits…", "Đang đọc commit cục bộ…");
        else if (failed) label = text("Unable to read local commits. Refresh to retry.", "Không đọc được commit cục bộ. Hãy làm mới để thử lại.");
        else if (searchToken || debounce.isActive()) label = text("Searching…", "Đang tìm…");
        else if (catalog && catalog->rows.isEmpty()) label = text("This checkout has no commits.", "Checkout này chưa có commit.");
        else if (catalog && !model->rowCount()) label = text("No matching commits.", "Không có commit phù hợp.");
        else if (catalog) label = (model->rowCount() == 1 ? text("%1 commit", "%1 commit") : text("%1 commits", "%1 commit"))
            .arg(QLocale().toString(model->rowCount()));
        status->setText(label);
    }

    void cancelRead() {
        ++generation;
        if (process) {
            process->cancel();
            process->deleteLater();
            process = nullptr;
        }
        loading = false;
    }

    bool setRepository(const QString &path) {
        const auto next = pathKey(path);
        if (next.compare(repository, pathCase) == 0) return false;
        cancelRead();
        cancelFilter();
        failed = false;
        repository = next;
        catalog.reset();
        model->replace({});
        {
            const QSignalBlocker block(search);
            search->clear();
        }
        repositoryChanged.stop();
        if (popup->isVisible() || widget->isVisible()) repositoryChanged.start();
        updateStatus();
        return true;
    }

    void cancelFilter() {
        debounce.stop();
        if (searchToken) *searchToken = true;
        searchToken.reset();
    }

    void filter() {
        cancelFilter();
        const auto query = search->text().trimmed();
        if (!catalog || query.isEmpty()) {
            model->replace(catalog);
            updateStatus();
            return;
        }
        const auto token = std::make_shared<std::atomic_bool>(false);
        searchToken = token;
        updateStatus();
        auto *watcher = new QFutureWatcher<QList<int>>(this);
        connect(watcher, &QFutureWatcher<QList<int>>::finished, this, [this, watcher, token] {
            watcher->deleteLater();
            if (searchToken != token) return;
            searchToken.reset();
            model->replace(catalog, watcher->result());
            updateStatus();
        });
        watcher->setFuture(QtConcurrent::run([source = catalog, query, token] {
            QList<int> result;
            for (int i = 0; i < source->rows.size() && !*token; ++i) {
                const auto &commit = source->rows.at(i);
                if (commit.sha.contains(query, Qt::CaseInsensitive) || commit.subject.contains(query, Qt::CaseInsensitive))
                    result.append(i);
            }
            return result;
        }));
    }

    void run(DashboardCommand command, std::function<void(const DashboardCommandResult &)> completed) {
        auto *read = new DashboardProcess(std::move(command), this);
        process = read;
        connect(read, &DashboardProcess::completed, this, [this, read, completed = std::move(completed)](const auto &reply) {
            process = nullptr;
            read->deleteLater();
            completed(reply);
        });
    }

    void refresh(bool force) {
        repositoryChanged.stop();
        if (repository.isEmpty() || (loading && !force)) { updateStatus(); return; }
        cancelRead();
        auto &entries = cache();
        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto current = std::find_if(entries.cbegin(), entries.cend(), [&](const auto &cached) {
            return cached.path.compare(repository, pathCase) == 0 && now - cached.recorded < 45000;
        });
        failed = false;
        if (!force && current != entries.cend()) {
            catalog = current->data;
            filter();
            return;
        }
        loading = true;
        updateStatus();
        run(readGit(repository, {"rev-parse", "--show-toplevel"}), [this](const auto &reply) {
            const auto root = QFileInfo(QString::fromUtf8(reply.output.trimmed())).canonicalFilePath();
            if (!passed(reply) || root.isEmpty() || root.compare(QFileInfo(repository).canonicalFilePath(), pathCase) != 0) {
                finish({});
                return;
            }
            run(readGit(repository, {"rev-parse", "--verify", "--quiet", "HEAD^{commit}"}), [this](const auto &headReply) {
                if (headReply.failure != DashboardCommandResult::Failure::None || (headReply.exitCode != 0 && headReply.exitCode != 1)) {
                    finish({});
                    return;
                }
                const auto head = QString::fromLatin1(headReply.output.trimmed());
                if (!head.isEmpty() && !exactCommit(head)) { finish({}); return; }
                loadHistory(head);
            });
        });
    }

    void loadHistory(const QString &head) {
        QStringList args{"log", "-z", "--all", "--no-show-signature", "--no-notes", "--no-color",
                         "--encoding=UTF-8", "--format=%H%x09%ct%x09%cs%x09%s"};
        if (!head.isEmpty()) args.append(head);
        args.append("--");
        auto command = readGit(repository, args);
        const auto log = std::make_shared<GitLog>();
        log->data->head = head;
        command.timeoutMs = 120000;
        // Read records as Git produces them, without buffering a second copy of the entire history.
        command.consumeOutput = [log](const auto &bytes) { log->append(bytes); };
        run(std::move(command), [this, log](const auto &reply) {
            if (!passed(reply)) { finish({}); return; }
            const auto current = generation;
            auto *sort = new QFutureWatcher<std::shared_ptr<const Catalog>>(this);
            connect(sort, &QFutureWatcher<std::shared_ptr<const Catalog>>::finished, this, [this, sort, current] {
                sort->deleteLater();
                if (generation == current) finish(sort->result());
            });
            sort->setFuture(QtConcurrent::run([log]() -> std::shared_ptr<const Catalog> {
                std::stable_sort(log->data->rows.begin(), log->data->rows.end(), [](const auto &a, const auto &b) {
                    return a.time > b.time;
                });
                return log->data;
            }));
        });
    }

    void finish(std::shared_ptr<const Catalog> result) {
        loading = false;
        failed = !result;
        if (result) {
            auto &entries = cache();
            entries.removeIf([this](const auto &entry) { return entry.path.compare(repository, pathCase) == 0; });
            entries.prepend({repository, QDateTime::currentMSecsSinceEpoch(), result});
            while (entries.size() > 4) entries.removeLast();
            catalog = std::move(result);
        }
        filter();
    }

    void checkCommit(const QString &sha, std::function<void(bool)> completed) {
        if (!exactCommit(sha) || repository.isEmpty()) { completed(false); return; }
        const auto binding = repository;
        auto *check = new DashboardProcess(readGit(binding, {"rev-parse", "--show-toplevel", sha + "^{commit}"}), this);
        connect(check, &DashboardProcess::completed, this, [this, check, binding, sha, completed = std::move(completed)](const auto &reply) {
            check->deleteLater();
            const auto lines = QString::fromUtf8(reply.output.trimmed()).split('\n');
            completed(passed(reply) && binding == repository && lines.size() == 2 && lines.last().trimmed() == sha
                && QFileInfo(lines.first().trimmed()).canonicalFilePath().compare(QFileInfo(binding).canonicalFilePath(), pathCase) == 0);
        });
    }

    DashboardRevisionPicker *widget;
    bool vietnamese, loading = false, failed = false;
    quint64 generation = 0;
    QString repository;
    QLineEdit *editor = nullptr, *search = nullptr;
    QToolButton *button = nullptr, *refreshButton = nullptr;
    QLabel *status = nullptr;
    QFrame *popup = nullptr;
    QListView *view = nullptr;
    CommitRows *model = nullptr;
    QPointer<DashboardProcess> process;
    QTimer debounce, repositoryChanged;
    std::shared_ptr<const Catalog> catalog;
    std::shared_ptr<std::atomic_bool> searchToken;
};

DashboardRevisionPicker::DashboardRevisionPicker(const char *editorName, bool vietnamese, QWidget *parent)
    : QWidget(parent), state_(std::make_unique<State>(this, editorName, vietnamese))
{
    setFocusProxy(state_->editor);
}

DashboardRevisionPicker::~DashboardRevisionPicker() = default;
QLineEdit *DashboardRevisionPicker::editor() const { return state_->editor; }
bool DashboardRevisionPicker::setRepository(const QString &path) { return state_->setRepository(path); }
void DashboardRevisionPicker::retranslate(bool vietnamese) { state_->vietnamese = vietnamese; state_->localize(); }
void DashboardRevisionPicker::refresh(bool force) { state_->refresh(force); }
void DashboardRevisionPicker::checkCommit(const QString &sha, std::function<void(bool)> completed) { state_->checkCommit(sha, std::move(completed)); }
