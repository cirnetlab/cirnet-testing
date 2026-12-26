#include "registry_controls.h"
namespace {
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
