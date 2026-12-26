#include "page_controls.h"

using namespace PageUi;
namespace PageUi {
QString checkpointIdentity(const QJsonObject &row)
{
    const auto family = text(row, "AgentFamily");
    const auto task = text(row, "TaskId");
    const auto checkpoint = text(row, "CheckpointId");
    if ((family != "codex" && family != "claude-code") || task.isEmpty() || checkpoint.isEmpty()) return {};
    return family + '@' + task + '@' + checkpoint;
}

QString checkpointFamily(const QJsonObject &row)
{
    return text(row, "AgentFamily") == "codex" ? QStringLiteral("Codex") : QStringLiteral("Claude Code");
}

QString checkpointTime(const QJsonValue &time, const Copy &copy)
{
    if (!time.isDouble() || time.toInteger() <= 0) return {};
    const QLocale locale(copy.vietnamese ? QLocale::Vietnamese : QLocale::English);
    return locale.toString(QDateTime::fromMSecsSinceEpoch(time.toInteger(), QTimeZone::systemTimeZone()),
                           QStringLiteral("dd MMM yyyy · HH:mm t"));
}

QString checkpointStatus(const Copy &copy, const QString &state)
{
    if (state == "PASS") return copy("Passed", "Đạt");
    if (state == "FAIL") return copy("Failed", "Không đạt");
    if (state == "stale") return copy("Stale", "Đã cũ");
    if (state == "verifying") return copy("Verifying", "Đang kiểm chứng");
    if (state == "not-inspected") return copy("Not inspected", "Chưa kiểm chứng");
    if (state == "NOT_RUN") return copy("Not run", "Chưa chạy");
    if (state == "not-ready") return copy("Not ready", "Chưa sẵn sàng");
    if (state == "authorized") return copy("Authorized", "Đã cấp quyền");
    if (state == "not-authorized") return copy("Not authorized", "Chưa cấp quyền");
    return statusText(copy, state);
}

void checkpointStatusLine(QVBoxLayout *layout, const Copy &copy, const QString &title, const QString &state)
{
    statusLine(layout, copy, title, state, checkpointStatus(copy, state));
}

void checkpointReadiness(QVBoxLayout *layout, const Copy &copy, const QJsonObject &result, const QString &overrideState = {})
{
    const auto show = [&](const QString &name, const QString &state) {
        checkpointStatusLine(layout, copy, name,
            !overrideState.isEmpty() ? overrideState : state.isEmpty() ? QStringLiteral("not-inspected") : state);
    };
    const auto matches = result.value("Git").toObject().value("Matches");
    const auto references = result.value("ReferenceProblems");
    const auto ready = result.value("Ready");
    const auto acceptance = result.value("AcceptanceReady");
    const auto authorization = result.value("CanContinue");
    show(copy("Checkpoint integrity", "Tính toàn vẹn"), text(result, "IntegrityStatus"));
    show(copy("Worktree and revision", "Worktree và revision"), matches.isBool() ? (matches.toBool() ? "PASS" : "FAIL") : "");
    show(copy("References", "Tham chiếu"), references.isArray()
        ? (references.toArray().isEmpty() ? "PASS" : "BLOCKED") : "");
    show(copy("Evidence", "Bằng chứng"), text(result, "EvidenceStatus"));
    show(copy("Technical readiness", "Khả năng kỹ thuật"), ready.isBool() ? (ready.toBool() ? "ready" : "BLOCKED") : "");
    show(copy("Acceptance readiness", "Khả năng nghiệm thu"),
        acceptance.isBool() ? (acceptance.toBool() ? "ready" : "not-ready") : "");
    show(copy("Continuation authorization", "Quyền tiếp tục"),
        authorization.isBool() ? (authorization.toBool() ? "authorized" : "not-authorized") : "");
}

void checkpointCopyField(QVBoxLayout *layout, const Copy &copy, const QString &name, const QString &value)
{
    if (value.isEmpty()) return;
    auto *row = new QHBoxLayout;
    auto *details = new QVBoxLayout;
    details->setSpacing(2);
    details->addWidget(label(name, "meta"));
    auto *content = label(value);
    content->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    details->addWidget(content);
    row->addLayout(details, 1);
    auto *button = new QPushButton(copy("Copy", "Sao chép"));
    button->setAccessibleName(copy("Copy %1", "Sao chép %1").arg(name));
    row->addWidget(button, 0, Qt::AlignTop);
    QObject::connect(button, &QPushButton::clicked, button, [value] { QApplication::clipboard()->setText(value); });
    layout->addLayout(row);
}

void checkpointReview(QVBoxLayout *layout, const Copy &copy, const QJsonObject &review)
{
    if (review.isEmpty()) return;
    checkpointStatusLine(layout, copy, copy("Recorded review", "Rà soát đã ghi"), text(review, "status"));
    field(layout, copy("Review origin", "Nguồn rà soát"), text(review, "origin"));
    field(layout, copy("Reviewed at", "Thời điểm rà soát"), checkpointTime(review.value("reviewedAtUnixMs"), copy));
    checkpointCopyField(layout, copy, copy("Review basis", "Cơ sở rà soát"), text(review, "basis"));
    const auto evidence = review.value("evidence").toObject();
    for (auto it = evidence.begin(); it != evidence.end(); ++it) {
        checkpointCopyField(layout, copy, copy("Evidence path", "Đường dẫn bằng chứng"), it.key());
        checkpointCopyField(layout, copy, "SHA-256", it.value().toString());
    }
}

void checkpointMetadata(QVBoxLayout *fields, const Copy &copy, const QString &repository, const QString &root,
                        const QJsonObject &row, const QJsonObject &result)
{
    const auto add = [&](const QString &name, const QString &value) { checkpointCopyField(fields, copy, name, value); };
    add(copy("Checkpoint ID", "Mã checkpoint"), text(row, "CheckpointId"));
    field(fields, copy("Agent identity", "Định danh tác nhân"), text(row, "AgentFamily"));
    add(copy("Worktree path", "Đường dẫn worktree"), QDir::toNativeSeparators(repository));
    add(copy("Discovery root", "Thư mục dò tìm"), QDir::toNativeSeparators(root));
    add(copy("Verified storage root", "Thư mục lưu đã kiểm chứng"), QDir::toNativeSeparators(text(result, "CheckpointRoot")));
    field(fields, copy("Saved at (UTC)", "Thời điểm lưu (UTC)"), savedTime(row.value("SavedAtUnixMs"), copy));
    field(fields, copy("Lifecycle", "Vòng đời"), text(result, "Lifecycle"));
    if (result.contains("CompletionStatus"))
        checkpointStatusLine(fields, copy, copy("Completion review", "Rà soát hoàn thành"), text(result, "CompletionStatus"));

    const auto references = result.value("References").toObject();
    const auto documents = references.value("documents").toArray();
    const auto related = references.value("relatedRepositories").toArray();
    const auto problems = result.value("ReferenceProblems").toArray();
    if (!documents.isEmpty() || !related.isEmpty() || !problems.isEmpty()) {
        auto *group = panel(fields, copy("References", "Tham chiếu"));
        for (const auto &value : documents) {
            const auto document = value.toObject();
            checkpointCopyField(group, copy, copy("Document path", "Đường dẫn tài liệu"), text(document, "path"));
            note(group, list(QJsonArray{document.value("kind"), document.value("repository")}));
            checkpointCopyField(group, copy, "Revision", text(document, "revision"));
            checkpointCopyField(group, copy, "SHA-256", text(document, "sha256"));
            divider(group);
        }
        for (const auto &value : related) {
            const auto binding = value.toObject();
            field(group, copy("Related repository", "Kho mã liên quan"), text(binding, "id"));
            field(group, copy("Recorded access", "Quyền đã ghi"), text(binding, "access"));
            checkpointCopyField(group, copy, "Revision", text(binding, "revision"));
            checkpointCopyField(group, copy, copy("Worktree path", "Đường dẫn worktree"), text(binding, "worktree"));
            divider(group);
        }
        for (const auto &problem : problems) note(group, problem.toString());
    }

    const auto git = result.value("Git").toObject();
    if (!git.isEmpty()) {
        auto *group = panel(fields, copy("Git comparison", "Đối chiếu Git"));
        for (const auto &[key, title] : QList<QPair<QString, QString>>{
                 {"Recorded", copy("Recorded Git state", "Trạng thái Git đã ghi")},
                 {"Current", copy("Git state at inspection", "Trạng thái Git lúc kiểm chứng")}}) {
            const auto snapshot = git.value(key).toObject();
            if (snapshot.isEmpty()) continue;
            group->addWidget(label(title, "panelTitle"));
            checkpointCopyField(group, copy, "HEAD", text(snapshot, "head"));
            field(group, copy("Branch", "Nhánh"), text(snapshot, "branch"));
            checkpointCopyField(group, copy, copy("Git directory", "Thư mục Git"), text(snapshot, "gitDirectory"));
            checkpointCopyField(group, copy, copy("Worktree path", "Đường dẫn worktree"), text(snapshot, "worktree"));
            checkpointCopyField(group, copy, copy("Common Git directory", "Thư mục Git chung"), text(snapshot, "repository"));
            field(group, copy("Index SHA-256", "SHA-256 chỉ mục"), text(snapshot, "indexSha256"));
            field(group, copy("Index entries SHA-256", "SHA-256 mục chỉ mục"), text(snapshot, "entriesSha256"));
            field(group, copy("Git metadata SHA-256", "SHA-256 metadata Git"), text(snapshot, "gitMetadataSha256"));
            for (const auto &[fieldKey, name] : QList<QPair<QString, QString>>{
                     {"staged", copy("Staged", "Đã stage")}, {"unstaged", copy("Unstaged", "Chưa stage")},
                     {"untracked", copy("Untracked", "Chưa theo dõi")}, {"unmerged", copy("Unmerged", "Chưa hợp nhất")}}) {
                checkpointCopyField(group, copy, name, list(snapshot.value(fieldKey), "\n"));
            }
        }
        const auto changes = git.value("Changes").toObject();
        field(group, copy("Changed Git fields", "Trường Git đã thay đổi"), list(changes.value("Fields")));
        const auto paths = changes.value("Files").toObject();
        for (const auto &[key, name] : QList<QPair<QString, QString>>{
                 {"added", copy("Added paths", "Đường dẫn đã thêm")}, {"modified", copy("Modified paths", "Đường dẫn đã sửa")},
                 {"removed", copy("Removed paths", "Đường dẫn đã xóa")}}) {
            QStringList names;
            for (auto it = paths.begin(); it != paths.end(); ++it)
                if (it.value() == key) names.append(it.key());
            checkpointCopyField(group, copy, name, names.join('\n'));
        }
    }

    const auto acceptance = result.value("Acceptance").toArray();
    if (!acceptance.isEmpty()) {
        auto *group = panel(fields, copy("Acceptance", "Nghiệm thu"));
        for (const auto &value : acceptance) {
            const auto criterion = value.toObject();
            if (criterion.isEmpty()) continue;
            checkpointStatusLine(group, copy, copy("Criterion", "Tiêu chí"), text(criterion, "Status"));
            checkpointCopyField(group, copy, copy("Criterion ID", "Mã tiêu chí"), text(criterion, "Id"));
            note(group, text(criterion, "Criterion"));
            field(group, copy("Checks", "Kiểm tra"), list(criterion.value("Checks")));
            checkpointStatusLine(group, copy, copy("Review status", "Trạng thái rà soát"), text(criterion, "ReviewStatus"));
            field(group, copy("Review origin", "Nguồn rà soát"), text(criterion, "ReviewOrigin"));
            field(group, copy("Reason", "Lý do"), text(criterion, "Reason"));
            checkpointReview(group, copy, criterion.value("RecordedReview").toObject());
        }
    }
    const auto completed = result.value("CompletedWork").toObject();
    if (!completed.isEmpty()) {
        auto *group = panel(fields, copy("Completed work", "Công việc đã hoàn tất"));
        checkpointStatusLine(group, copy, copy("Status", "Trạng thái"), text(completed, "Status"));
        field(group, copy("Review origin", "Nguồn rà soát"), text(completed, "ReviewOrigin"));
        field(group, copy("Notes origin", "Nguồn ghi chú"), text(completed, "NotesOrigin"));
        field(group, copy("Reason", "Lý do"), text(completed, "Reason"));
        checkpointReview(group, copy, completed.value("RecordedReview").toObject());
    }
    const auto reconciliation = result.value("ProgressReconciliation").toObject();
    if (!reconciliation.isEmpty()) {
        auto *group = panel(fields, copy("Progress reconciliation", "Đối chiếu tiến độ"));
        checkpointCopyField(group, copy, copy("Prior checkpoint ID", "Mã checkpoint trước"), text(reconciliation, "priorCheckpointId"));
        field(group, copy("Sections", "Các mục"), list(reconciliation.value("sections")));
        field(group, copy("Reason", "Lý do"), text(reconciliation, "reason"));
    }
}

class CheckpointWorkspace final : public QWidget {
public:
    CheckpointWorkspace(const QString &repository, QSettings &preferences, QWidget *parent,
                        std::function<void()> refresh, std::function<void(const QString &)> verify,
                        std::function<void()> settings, int freshnessMs)
        : QWidget(parent), repository_(repository), preferences_(preferences), verify_(std::move(verify)), freshnessMs_(freshnessMs)
    {
        setObjectName("checkpointWorkspace");
        auto *layout = stack(this, 8);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *toolbar = new DashboardControlRow;
        search_ = new QLineEdit;
        search_->setObjectName("checkpointSearch");
        search_->setClearButtonEnabled(true);
        search_->setMinimumWidth(170);
        search_->setMaximumWidth(320);
        searchIcon_ = search_->addAction(QIcon{}, QLineEdit::LeadingPosition);
        toolbar->addWidget(search_, 1);
        family_ = new DashboardComboBox;
        family_->setObjectName("checkpointAgentFamily");
        family_->addItem({}, QString{});
        family_->addItem("Codex", "codex");
        family_->addItem("Claude Code", "claude-code");
        toolbar->addWidget(family_);
        toolbar->addStretch();
        refresh_ = new QPushButton;
        refresh_->setObjectName("checkpointRefresh");
        toolbar->addWidget(refresh_);
        layout->addLayout(toolbar);
        connect(refresh_, &QPushButton::clicked, this, [refresh] { refresh(); });

        auto *source = new QHBoxLayout;
        status_ = label({}, "meta");
        count_ = new QLabel;
        count_->setObjectName("checkpointCount");
        source->addWidget(status_, 1);
        source->addWidget(count_, 0, Qt::AlignTop);
        layout->addLayout(source);
        settings_ = action(layout, {}, settings);
        settings_->setObjectName("checkpointSettings");

        split_ = new DashboardSplitter(Qt::Horizontal);
        split_->setObjectName("checkpointSplitter");
        split_->setChildrenCollapsible(false);
        list_ = new QListWidget;
        list_->setObjectName("checkpointList");
        list_->setWordWrap(true);
        list_->setTextElideMode(Qt::ElideRight);
        list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        split_->addWidget(list_);
        detail_ = new QScrollArea;
        detail_->setObjectName("checkpointDetail");
        detail_->setWidgetResizable(true);
        detail_->setFrameShape(QFrame::NoFrame);
        detail_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        split_->addWidget(detail_);
        layout->addWidget(split_, 1);
        fitSplit();
        connect(split_, &QSplitter::splitterMoved, this, [this] {
            const auto sizes = split_->sizes();
            const int total = sizes.value(0) + sizes.value(1);
            if (total > 0) preferences_.setValue(splitKey(), qRound(100.0 * sizes[0] / total));
        });
        connect(list_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
            const auto id = item ? item->data(Qt::UserRole).toString() : QString{};
            if (!id.isEmpty()) preferred_ = id;
            selected_ = id;
            renderDetail();
        });
        searchDelay_.setSingleShot(true);
        searchDelay_.setInterval(130);
        connect(search_, &QLineEdit::textChanged, this, [this] { searchDelay_.start(); });
        connect(&searchDelay_, &QTimer::timeout, this, &CheckpointWorkspace::renderList);
        connect(family_, &QComboBox::currentIndexChanged, this, &CheckpointWorkspace::renderList);
        freshness_.setSingleShot(true);
        freshness_.setTimerType(Qt::PreciseTimer);
        connect(&freshness_, &QTimer::timeout, this, [this] {
            scheduleExpiry();
            renderList();
        });
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive && isVisible() && !observations_.isEmpty()) {
                markStale();
                renderList();
            }
        });
        updateText();
        renderList();
    }

    void update(const QJsonObject &response, const QString &error, bool busy, bool vietnamese)
    {
        if (response == source_ && error == error_ && busy == busy_ && copy_.vietnamese == vietnamese) return;
        const auto old = source_;
        if ((busy && !busy_) || response != old || error != error_) markStale();
        source_ = response;
        error_ = error;
        busy_ = busy;
        copy_.vietnamese = vietnamese;
        const auto payload = read(section(response, "Task Continuity")).toObject();
        discovery_ = payload.value("discovery").toObject();
        checkpointRoot_ = text(payload, "checkpointRoot");
        updateText();
        candidates_.clear();
        order_.clear();
        for (const auto &value : discovery_.value("Candidates").toArray()) {
            auto row = value.toObject();
            const auto identity = checkpointIdentity(row);
            if (identity.isEmpty()) continue;
            if (candidates_.contains(identity)) row.insert("Ambiguous", true);
            else order_.append(identity);
            candidates_.insert(identity, row);
        }
        std::stable_sort(order_.begin(), order_.end(), [this](const QString &left, const QString &right) {
            return candidates_.value(left).value("SavedAtUnixMs").toInteger() >
                   candidates_.value(right).value("SavedAtUnixMs").toInteger();
        });
        for (auto it = observations_.begin(); it != observations_.end();) {
            if (!candidates_.contains(it.key())) it = observations_.erase(it);
            else ++it;
        }
        renderList();
    }

    void focus(const QString &identity)
    {
        if (identity.isEmpty()) return;
        const QSignalBlocker searchSignals(search_), familySignals(family_);
        search_->clear();
        family_->setCurrentIndex(0);
        preferred_ = identity;
        renderList();
    }

    bool begin(const QString &identity)
    {
        if (busy_ || !pending_.isEmpty() || !error_.isEmpty() || !candidates_.contains(identity)
            || discovery_.value("Status") == "BLOCKED" || candidates_.value(identity).value("Ambiguous").toBool()) return false;
        if (selected_ != identity) focus(identity);
        pending_ = identity;
        pendingInvalidated_ = false;
        errors_.remove(identity);
        renderList();
        return true;
    }

    void finish(const QJsonObject &response, const QString &error)
    {
        const auto identity = std::exchange(pending_, QString{});
        if (identity.isEmpty()) return;
        const auto source = section(response, "Task Continuity");
        const auto result = read(source).toObject().value("verification").toObject();
        if (error.isEmpty() && checkpointIdentity(result) == identity && candidates_.contains(identity)) {
            if (!pendingInvalidated_) {
                const auto current = result.value("Git").toObject().value("Current").toObject();
                if (!current.isEmpty()) {
                    // A newly observed Git snapshot can invalidate inspections of other checkpoints.
                    for (auto &observation : observations_) {
                        if (observation.result.value("Git").toObject().value("Current") != current)
                            observation.deadline.setRemainingTime(0);
                    }
                }
            }
            observations_.insert(identity, {result, QDateTime::currentDateTimeUtc(),
                QDeadlineTimer(pendingInvalidated_ ? 0 : freshnessMs_, Qt::PreciseTimer)});
        } else {
            if (observations_.contains(identity)) observations_[identity].deadline.setRemainingTime(0);
            errors_.insert(identity, !error.isEmpty() ? error
                : source.value("reason").toString(copy_("Checkpoint verification is unavailable. Refresh and verify again.",
                                                        "Không thể kiểm chứng checkpoint. Hãy làm mới rồi thử lại.")));
        }
        scheduleExpiry();
        renderList();
    }

    void expire()
    {
        pending_.clear();
        markStale();
        renderList();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (!split_) return;
        const auto direction = event->size().width() < 690 ? Qt::Vertical : Qt::Horizontal;
        if (split_->orientation() != direction) {
            split_->setOrientation(direction);
            fitSplit();
        }
    }

    void changeEvent(QEvent *event) override
    {
        QWidget::changeEvent(event);
        if (!refresh_) return;
        if (event->type() == QEvent::PaletteChange) updateIcons();
    }

private:
    struct Observation { QJsonObject result; QDateTime at; QDeadlineTimer deadline; };

    void updateIcons()
    {
        refresh_->setIcon(dashboardMenuIcon(DashboardGlyph::Refresh, *refresh_));
        searchIcon_->setIcon(dashboardMenuIcon(DashboardGlyph::Search, *search_));
    }

    void updateText()
    {
        search_->setPlaceholderText(copy_("Search checkpoints", "Tìm checkpoint"));
        search_->setAccessibleName(search_->placeholderText());
        family_->setItemText(0, copy_("All agents", "Mọi tác nhân"));
        family_->setAccessibleName(copy_("Agent family", "Nhóm tác nhân"));
        refresh_->setText(copy_("Refresh", "Làm mới"));
        settings_->setText(copy_("Open workspace settings", "Mở cài đặt workspace"));
        list_->setAccessibleName(copy_("Checkpoints", "Checkpoint"));
        updateIcons();
    }

    void markStale()
    {
        for (auto &observation : observations_) observation.deadline.setRemainingTime(0);
        pendingInvalidated_ = !pending_.isEmpty();
        freshness_.stop();
    }

    void scheduleExpiry()
    {
        qint64 earliest = freshnessMs_ + 1LL;
        for (const auto &observation : std::as_const(observations_)) {
            const auto remaining = observation.deadline.remainingTime();
            if (remaining > 0) earliest = qMin(earliest, remaining);
        }
        if (earliest <= freshnessMs_) freshness_.start(int(earliest));
        else freshness_.stop();
    }

    QString splitKey() const
    {
        return split_->orientation() == Qt::Horizontal ? "continuity/horizontalShare" : "continuity/verticalShare";
    }

    void fitSplit()
    {
        const int share = qBound(20, preferences_.value(splitKey(), 40).toInt(), 80);
        split_->setSizes({10 * share, 10 * (100 - share)});
    }

    QString state(const QString &identity) const
    {
        if (candidates_.value(identity).value("Ambiguous").toBool()) return copy_("Ambiguous identity", "Định danh trùng lặp");
        if (pending_ == identity) return copy_("Verifying…", "Đang kiểm chứng…");
        if (errors_.contains(identity)) return copy_("Verification blocked", "Kiểm chứng bị chặn");
        const auto found = observations_.constFind(identity);
        if (found == observations_.cend()) return copy_("Discovered · Not inspected", "Đã tìm thấy · Chưa kiểm chứng");
        if (found->deadline.hasExpired())
            return copy_("Inspection stale", "Kiểm chứng đã cũ");
        if (found->result.value("Ready") != true) return copy_("Technical checks blocked", "Kiểm tra kỹ thuật bị chặn");
        return found->result.value("CanContinue") == true
            ? copy_("Continuation authorized", "Được phép tiếp tục") : copy_("Technically ready · Recovery only", "Kỹ thuật sẵn sàng · Chỉ khôi phục");
    }

    void renderList()
    {
        QStringList visible;
        const auto query = search_->text().trimmed();
        const auto family = family_->currentData().toString();
        for (const auto &identity : std::as_const(order_)) {
            const auto row = candidates_.value(identity);
            if (!family.isEmpty() && text(row, "AgentFamily") != family) continue;
            if (!(identity + ' ' + checkpointFamily(row) + ' ' + QFileInfo(repository_).fileName())
                    .contains(query, Qt::CaseInsensitive)) continue;
            visible.append(identity);
        }

        const int scroll = list_->verticalScrollBar()->value();
        const QSignalBlocker paused(list_);
        for (int i = list_->count() - 1; i >= 0; --i)
            if (!visible.contains(list_->item(i)->data(Qt::UserRole).toString())) delete list_->takeItem(i);
        QListWidgetItem *selection = nullptr;
        for (int i = 0; i < visible.size(); ++i) {
            const auto &identity = visible.at(i);
            auto *item = list_->item(i);
            if (!item || item->data(Qt::UserRole).toString() != identity) {
                int existing = i + 1;
                while (existing < list_->count() && list_->item(existing)->data(Qt::UserRole) != identity) ++existing;
                item = existing < list_->count() ? list_->takeItem(existing) : new QListWidgetItem;
                item->setData(Qt::UserRole, identity);
                item->setIcon(dashboardMenuIcon(DashboardGlyph::Checkpoint, *list_));
                list_->insertItem(i, item);
            }
            const auto row = candidates_.value(identity);
            QStringList context{checkpointFamily(row), QFileInfo(repository_).fileName(),
                                checkpointTime(row.value("SavedAtUnixMs"), copy_)};
            context.removeAll({});
            const auto caption = text(row, "TaskId") + '\n' + context.join(" · ") + '\n' + state(identity);
            if (item->text() != caption) {
                item->setText(caption);
                item->setToolTip(caption);
            }
            if (identity == preferred_) selection = item;
        }
        if (!selection && !visible.isEmpty()) selection = list_->item(0);
        list_->setCurrentItem(selection);
        list_->verticalScrollBar()->setValue(scroll);
        selected_ = selection ? selection->data(Qt::UserRole).toString() : QString{};

        const auto envelope = section(source_, "Task Continuity");
        QString message = copy_("Local checkpoints · Read-only", "Checkpoint cục bộ · Chỉ đọc");
        if (busy_) message = source_.isEmpty() ? copy_("Discovering checkpoints…", "Đang tìm checkpoint…")
                                              : copy_("Refreshing checkpoints…", "Đang làm mới checkpoint…");
        else if (!error_.isEmpty()) message = source_.isEmpty() ? error_
            : copy_("Showing previous discovery · %1", "Đang hiển thị kết quả trước · %1").arg(error_);
        else if (envelope.value("status") == "BLOCKED") message = text(envelope, "reason");
        else if (discovery_.value("Status") == "BLOCKED") message = copy_("Discovery incomplete · ", "Dò tìm chưa đầy đủ · ")
            + list(discovery_.value("Blockers"));
        else if (candidates_.isEmpty() && !source_.isEmpty()) message = copy_("No eligible checkpoints in this worktree.",
                                                                             "Worktree này không có checkpoint đủ điều kiện.");
        else if (visible.isEmpty() && !candidates_.isEmpty())
            message = copy_("No checkpoints match the current filters.", "Không có checkpoint phù hợp với bộ lọc.");
        status_->setText(message);
        status_->setToolTip(text(source_, "observedUtc"));
        count_->setText(copy_("%1 of %2 checkpoints", "%1/%2 checkpoint").arg(visible.size()).arg(candidates_.size()));
        settings_->setVisible(!busy_ && (!error_.isEmpty() || envelope.value("status") == "BLOCKED"
                             || discovery_.value("Status") == "BLOCKED" || (candidates_.isEmpty() && !source_.isEmpty())));
        refresh_->setEnabled(!busy_ && pending_.isEmpty());
        renderDetail();
    }

    void renderDetail()
    {
        const auto row = candidates_.value(selected_);
        const auto observed = observations_.value(selected_);
        const bool stale = observed.at.isValid() && observed.deadline.hasExpired();
        const bool verifying = !selected_.isEmpty() && pending_ == selected_;
        const bool historical = observed.at.isValid() && (stale || verifying || errors_.contains(selected_));
        const auto error = errors_.value(selected_);
        const auto caption = state(selected_);
        const bool canVerify = !row.isEmpty() && pending_.isEmpty() && !busy_ && error_.isEmpty()
            && discovery_.value("Status") != "BLOCKED" && !row.value("Ambiguous").toBool();
        const QJsonObject view{{"identity", selected_}, {"row", row}, {"data", observed.result},
                              {"stale", stale}, {"verifying", verifying}, {"observedAt", observed.at.toMSecsSinceEpoch()},
                              {"state", caption}, {"error", error},
                              {"canVerify", canVerify}, {"vi", copy_.vietnamese}, {"storage", checkpointRoot_}};
        if (detail_->widget() && detailView_ == view) return;
        const bool same = detailView_.value("identity") == selected_;
        const int scroll = same ? detail_->verticalScrollBar()->value() : 0;
        const auto *oldToggle = detail_->findChild<QToolButton *>("checkpointTechnical");
        const bool expanded = same && oldToggle && oldToggle->isChecked();
        detailView_ = view;
        auto *surface = new QWidget;
        surface->setObjectName("checkpointDetailSurface");
        surface->setAttribute(Qt::WA_StyledBackground);
        auto *layout = stack(surface, 8);
        layout->setContentsMargins(14, 12, 14, 12);
        layout->setSizeConstraint(QLayout::SetMinimumSize);
        if (row.isEmpty()) {
            layout->addWidget(label(copy_("Checkpoint overview", "Tổng quan checkpoint"), "panelTitle"));
            note(layout, copy_("Select a checkpoint to inspect its recovery context.", "Chọn checkpoint để xem ngữ cảnh khôi phục."));
        } else {
            layout->addWidget(label(text(row, "TaskId"), "panelTitle"));
            QStringList subtitle{checkpointFamily(row), QFileInfo(repository_).fileName(), checkpointTime(row.value("SavedAtUnixMs"), copy_)};
            subtitle.removeAll({});
            note(layout, subtitle.join(" · "));
            auto *summary = panel(layout);
            statusLine(summary, copy_, caption, {});
            if (observed.at.isValid()) note(summary, copy_("Last inspection at %1", "Kiểm chứng gần nhất lúc %1")
                                            .arg(checkpointTime(observed.at.toMSecsSinceEpoch(), copy_)));
            if (!error.isEmpty()) note(summary, error);
            if (!historical && observed.result.value("RecoveryOnly").toBool())
                note(summary, copy_("Recovery only. This inspection does not authorize continuation.",
                                    "Chỉ khôi phục. Lần kiểm chứng này không cấp quyền tiếp tục."));
            if (historical) note(summary, copy_("Previous inspection results are historical. Verify to confirm current inputs.",
                                               "Kết quả kiểm chứng trước chỉ dùng để đối chiếu. Hãy kiểm chứng để xác nhận đầu vào hiện tại."));
            auto *verify = new QPushButton(copy_("Verify checkpoint", "Kiểm chứng checkpoint"));
            verify->setObjectName("verifyCheckpointCandidate");
            verify->setProperty("primary", true);
            verify->setIcon(dashboardMenuIcon(DashboardGlyph::Shield, *verify));
            verify->setEnabled(canVerify);
            summary->addWidget(verify, 0, Qt::AlignRight);
            connect(verify, &QPushButton::clicked, this, [this, identity = selected_] { verify_(identity); });

            const auto verification = observed.result;
            layout->addWidget(label(copy_("Recovery readiness", "Khả năng khôi phục"), "panelTitle"));
            const auto currentState = verifying ? QStringLiteral("verifying") : !error.isEmpty() ? QStringLiteral("BLOCKED")
                : stale ? QStringLiteral("stale") : QString{};
            auto *readiness = new QWidget;
            readiness->setObjectName("checkpointCurrentReadiness");
            checkpointReadiness(stack(readiness, 6), copy_, verification, currentState);
            layout->addWidget(readiness);
            if (historical) {
                divider(layout);
                auto *history = panel(layout, copy_("Previous inspection · Historical", "Lần kiểm chứng trước · Dữ liệu lịch sử"));
                checkpointReadiness(history, copy_, verification);
            }

            const auto blocks = verification.value("Blockers").toArray();
            if (!blocks.isEmpty()) {
                divider(layout);
                layout->addWidget(label(historical ? copy_("Previous blockers", "Trở ngại đã ghi trước đây")
                                                  : copy_("Blockers", "Trở ngại"), "panelTitle"));
                for (const auto &item : blocks) note(layout, item.toString());
            }
            const auto progress = text(verification, "Progress");
            if (!progress.isEmpty()) {
                divider(layout);
                field(layout, copy_("Saved progress", "Tiến độ đã lưu"), progress);
            }
            const auto checks = verification.value("Checks").toArray();
            if (!checks.isEmpty()) {
                divider(layout);
                layout->addWidget(label(historical ? copy_("Previous inspection checks", "Kiểm tra từ lần kiểm chứng trước")
                                                  : copy_("Recorded checks", "Kiểm tra đã ghi"), "panelTitle"));
                for (const auto &value : checks) {
                    const auto item = value.toObject();
                    checkpointStatusLine(layout, copy_, text(item, "Id"), text(item, "Status"));
                    note(layout, text(item, "Reason"));
                }
            }
            divider(layout);
            auto *toggle = new QToolButton;
            toggle->setObjectName("checkpointTechnical");
            toggle->setText(copy_("Technical metadata", "Thông tin kỹ thuật"));
            toggle->setCheckable(true);
            toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            toggle->setChecked(expanded);
            setDashboardDisclosureIcon(toggle, expanded);
            layout->addWidget(toggle, 0, Qt::AlignLeft);
            auto *metadata = new QWidget;
            auto *fields = stack(metadata, 6);
            fields->setContentsMargins(0, 2, 0, 0);
            const auto populate = [this, row, verification, fields, historical] {
                if (fields->count()) return;
                if (historical)
                    note(fields, copy_("Inspection metadata is historical.", "Thông tin kiểm chứng thuộc lần kiểm chứng trước."));
                checkpointMetadata(fields, copy_, repository_, checkpointRoot_, row, verification);
            };
            if (expanded) populate();
            metadata->setVisible(expanded);
            layout->addWidget(metadata);
            connect(toggle, &QToolButton::toggled, metadata, [metadata, toggle, populate](bool show) {
                if (show) populate();
                metadata->setVisible(show);
                setDashboardDisclosureIcon(toggle, show);
            });
        }
        layout->addStretch();
        detail_->setWidget(surface);
        if (scroll > 0) {
            const QPointer<QWidget> guard(surface);
            QTimer::singleShot(0, detail_, [this, guard, scroll] {
                if (guard && guard == detail_->widget()) detail_->verticalScrollBar()->setValue(scroll);
            });
        }
    }

    QString repository_;
    QSettings &preferences_;
    std::function<void(const QString &)> verify_;
    Copy copy_{false};
    QLineEdit *search_;
    QAction *searchIcon_;
    QPushButton *settings_, *refresh_ = nullptr;
    QComboBox *family_;
    QLabel *status_, *count_;
    QSplitter *split_ = nullptr;
    QListWidget *list_;
    QScrollArea *detail_;
    QTimer searchDelay_, freshness_;
    const int freshnessMs_;
    bool busy_ = false, pendingInvalidated_ = false;
    QJsonObject source_, discovery_, detailView_;
    QString checkpointRoot_, selected_, preferred_, pending_, error_;
    QStringList order_;
    QHash<QString, QJsonObject> candidates_;
    QHash<QString, Observation> observations_;
    QHash<QString, QString> errors_;
};

void continuityFixture(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy)
{
    auto *progress = panel(layout, copy("Isolated fixture progress", "Tiến độ dữ liệu thử cô lập"));
    const auto source = section(response, "Fixture progress");
    const auto result = read(source).toObject();
    if (result.isEmpty()) {
        unavailable(progress, copy, source);
        return;
    }
    field(progress, copy("Next fixture task", "Nhiệm vụ thử tiếp theo"), text(result, "nextTask"));
    for (const auto &item : result.value("tasks").toArray()) {
        const auto row = item.toObject();
        auto *task = panel(layout, text(row, "taskId"));
        badge(task, copy, text(row, "state"));
        note(task, text(row, "reason"));
        field(task, copy("Checkpoint ID", "Mã checkpoint"), text(row, "checkpointId"));
        field(task, copy("Freshness", "Độ hiện hành"), text(row, "freshness"));
        for (const auto &checkValue : row.value("evidence").toArray()) {
            const auto check = checkValue.toObject();
            statusLine(task, copy, text(check, "id"), text(check, "status"));
            note(task, text(check, "reason"));
        }
    }
}


}
QWidget *makeCheckpointWorkspace(const QString &repository, QSettings &preferences, QWidget *parent,
    std::function<void()> refresh, std::function<void(const QString &)> verify, std::function<void()> settings, int freshnessMs)
{
    return new CheckpointWorkspace(repository, preferences, parent, std::move(refresh), std::move(verify), std::move(settings), freshnessMs);
}

void updateCheckpointWorkspace(QWidget *workspace, const QJsonObject &response, const QString &error,
                               bool busy, bool vietnamese)
{
    if (auto *view = dynamic_cast<CheckpointWorkspace *>(workspace)) view->update(response, error, busy, vietnamese);
}

void focusCheckpoint(QWidget *workspace, const QString &identity)
{
    if (auto *view = dynamic_cast<CheckpointWorkspace *>(workspace)) view->focus(identity);
}

bool beginCheckpointInspection(QWidget *workspace, const QString &identity)
{
    if (auto *view = dynamic_cast<CheckpointWorkspace *>(workspace)) return view->begin(identity);
    return false;
}

void finishCheckpointInspection(QWidget *workspace, const QJsonObject &response, const QString &error)
{
    if (auto *view = dynamic_cast<CheckpointWorkspace *>(workspace)) view->finish(response, error);
}

void expireCheckpointInspections(QWidget *workspace)
{
    if (auto *view = dynamic_cast<CheckpointWorkspace *>(workspace)) view->expire();
}
