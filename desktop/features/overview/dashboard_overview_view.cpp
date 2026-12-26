#include "page_controls.h"

using namespace PageUi;
namespace {
class OverviewAction final : public QPushButton {
public:
    OverviewAction()
    {
        auto policy = sizePolicy();
        policy.setHorizontalPolicy(QSizePolicy::Expanding);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }

    QSize sizeHint() const override { return layout()->totalSizeHint(); }
    QSize minimumSizeHint() const override { return layout()->totalMinimumSize(); }
    int heightForWidth(int width) const override { return layout()->totalHeightForWidth(width); }
};

QLabel *outline(DashboardGlyph glyph, const QColor &color, int size)
{
    auto *icon = new QLabel;
    icon->setFixedSize(size, size);
    icon->setPixmap(dashboardOutlineIcon(glyph, color).pixmap(size, size));
    return icon;
}

QVBoxLayout *overviewPanel(QVBoxLayout *parent, const QString &title, DashboardGlyph glyph, const QColor &ink,
                           const QString &meta = {})
{
    auto *body = panel(parent);
    body->setSpacing(6);
    body->setContentsMargins(14, 10, 14, 10);
    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    header->addWidget(outline(glyph, ink, 23), 0, Qt::AlignVCenter);
    auto *caption = label(title, "overviewPanelTitle");
    caption->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    header->addWidget(caption, 1);
    if (!meta.isEmpty()) {
        auto *detail = label(meta, "meta");
        detail->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        header->addWidget(detail);
    }
    body->addLayout(header);
    return body;
}

void overviewRule(QVBoxLayout *layout)
{
    auto *rule = new QFrame;
    rule->setFixedHeight(1);
    rule->setObjectName("overviewRule");
    layout->addWidget(rule);
}

using OpenOverview = std::function<void(const OverviewLink &)>;

void overviewRow(QVBoxLayout *layout, const QString &title, const QString &description, const QString &command,
                 DashboardGlyph glyph, const QColor &ink, const QColor &accent, const OverviewLink &link,
                 const OpenOverview &open)
{
    overviewRule(layout);
    auto *button = new OverviewAction;
    button->setObjectName("overviewAction");
    button->setProperty("textAction", true);
    button->setProperty("route", link.route);
    button->setProperty("record", link.record);
    button->setProperty("repository", link.repository);
    button->setAccessibleName(title);
    button->setAccessibleDescription(QStringList{description, command}.join(" · "));
    auto *row = new QHBoxLayout(button);
    row->setContentsMargins(4, 3, 4, 3);
    row->setSpacing(9);
    row->addWidget(outline(glyph, ink, 23), 0, Qt::AlignVCenter);
    auto *summary = new QVBoxLayout;
    summary->setSpacing(2);
    summary->addWidget(label(title, "overviewActionTitle"));
    if (!description.isEmpty()) note(summary, description);
    row->addLayout(summary, 1);
    auto *caption = label(command, "overviewLink");
    caption->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    caption->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    row->addWidget(caption, 0, Qt::AlignRight | Qt::AlignVCenter);
    row->addWidget(outline(DashboardGlyph::Chevron, accent, 16), 0, Qt::AlignVCenter);
    for (auto *part : button->findChildren<QLabel *>()) part->setAttribute(Qt::WA_TransparentForMouseEvents);
    QObject::connect(button, &QPushButton::clicked, button, [open, link] { open(link); });
    layout->addWidget(button);
}

class OverviewTiles final : public QWidget {
public:
    explicit OverviewTiles(QVBoxLayout *layout) : grid_(new QGridLayout(this))
    {
        grid_->setContentsMargins(0, 0, 0, 0);
        grid_->setSpacing(12);
        layout->addWidget(this);
    }

    void add(const QString &title, const QString &value, DashboardGlyph glyph, const QColor &color,
             const QString &scope = {})
    {
        auto *card = new QFrame;
        card->setObjectName("panel");
        auto *row = new QHBoxLayout(card);
        row->setContentsMargins(13, 9, 13, 9);
        row->setSpacing(10);
        row->addWidget(outline(glyph, color, 30), 0, Qt::AlignVCenter);
        auto *figures = new QVBoxLayout;
        figures->setSpacing(0);
        figures->addWidget(label(title, "overviewKpiTitle"));
        auto *metric = label(value, "overviewMetric");
        metric->setAccessibleName(title + " · " + value + (scope.isEmpty() ? QString{} : " · " + scope));
        figures->addWidget(metric);
        if (!scope.isEmpty()) figures->addWidget(label(scope, "overviewKpiTitle"));
        row->addLayout(figures, 1);
        cards_.append(card);
        arrange();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        const int columns = event->size().width() >= 920 ? 4 : event->size().width() >= 420 ? 2 : 1;
        if (columns == columns_) return;
        columns_ = columns;
        arrange();
    }

private:
    void arrange()
    {
        while (auto *item = grid_->takeAt(0)) delete item;
        for (int i = 0; i < 4; ++i) grid_->setColumnStretch(i, i < columns_ ? 1 : 0);
        for (qsizetype i = 0; i < cards_.size(); ++i) grid_->addWidget(cards_.at(i), i / columns_, i % columns_);
    }

    QGridLayout *grid_;
    QList<QWidget *> cards_;
    int columns_ = 2;
};

QString metric(const Copy &copy, std::optional<int> value)
{
    return value ? copy.number(*value) : QStringLiteral("—");
}

QString commandFor(const OverviewLink &link, const Copy &copy)
{
    if (link.route == "Roadmap") return copy("Open plan", "Mở kế hoạch");
    if (link.route == "Continuity") return copy("Open Continuity", "Mở Tiếp nối");
    if (link.route == "Quality") return copy("Open Testing", "Mở Kiểm thử");
    if (link.route == "Benchmark") return copy("Open Benchmark", "Mở Đo kiểm");
    return copy("Open evidence", "Mở bằng chứng");
}

QString issueTitle(const OverviewIssue &issue, const Copy &copy)
{
    switch (issue.kind) {
    case OverviewIssueKind::PlanBlocked: return issue.subject.isEmpty()
        ? copy("Working plans unavailable", "Kế hoạch đang làm không khả dụng") : copy("Plan blocked", "Kế hoạch bị chặn");
    case OverviewIssueKind::VerificationFailed: return copy("Verification failed", "Kiểm chứng thất bại");
    case OverviewIssueKind::CriteriaFailed: return copy("Plan criteria failed verification", "Tiêu chí kế hoạch chưa đạt kiểm chứng");
    case OverviewIssueKind::CriteriaStale: return copy("Reverify %1 stale criteria", "Kiểm chứng lại %1 tiêu chí có bằng chứng cũ")
        .arg(copy.number(issue.count));
    case OverviewIssueKind::PerformanceRegression: return copy("Compatible benchmark regression", "Hiệu năng giảm so với mốc tương thích");
    case OverviewIssueKind::Prerequisite: return copy("Verification prerequisites missing", "Thiếu điều kiện kiểm chứng");
    case OverviewIssueKind::VerificationBlocked: return copy("Verification blocked", "Kiểm chứng bị chặn");
    case OverviewIssueKind::Baseline: return copy("Compatible benchmark baseline needed", "Cần mốc đo kiểm tương thích");
    case OverviewIssueKind::CheckpointReview: return copy("Checkpoint awaiting acceptance", "Checkpoint chờ nghiệm thu");
    case OverviewIssueKind::UnfinishedCheckpoint: return issue.count == 1
        ? copy("Unfinished checkpoint", "Checkpoint chưa hoàn tất")
        : copy("%1 unfinished checkpoints", "%1 checkpoint chưa hoàn tất").arg(copy.number(issue.count));
    }
    return {};
}

QString overviewTime(const QString &instant, const Copy &copy)
{
    const auto time = QDateTime::fromString(instant, Qt::ISODateWithMs).toLocalTime();
    if (!time.isValid()) return {};
    const QLocale locale(copy.vietnamese ? QLocale::Vietnamese : QLocale::English);
    return locale.toString(time.date(), QLocale::ShortFormat) + " " + time.toString("HH:mm:ss t");
}

QString observationText(const OverviewObservation &source, const Copy &copy)
{
    QString state;
    switch (source.state) {
    case OverviewReadState::Ready: state = copy("Observed", "Đã quan sát"); break;
    case OverviewReadState::Loading: state = copy("Loading", "Đang tải"); break;
    case OverviewReadState::Refreshing: state = copy("Refreshing", "Đang làm mới"); break;
    case OverviewReadState::Stale: state = copy("Stale", "Dữ liệu đã cũ"); break;
    case OverviewReadState::Incomplete: state = copy("Incomplete", "Chưa đầy đủ"); break;
    case OverviewReadState::Empty: state = copy("No records", "Chưa có hồ sơ"); break;
    case OverviewReadState::OutOfScope: state = copy("Outside selected scope", "Ngoài phạm vi đã chọn"); break;
    case OverviewReadState::NotConfigured: state = copy("Not configured", "Chưa cấu hình"); break;
    case OverviewReadState::Unavailable: state = copy("Unavailable", "Không khả dụng"); break;
    }
    const auto time = overviewTime(source.observedAt, copy);
    return time.isEmpty() ? state : state + " · " + time;
}

QString verificationName(const QString &type, const Copy &copy)
{
    if (type == "test") return copy("Testing", "Kiểm thử");
    if (type == "software-benchmark") return copy("Benchmark", "Đo kiểm");
    if (type == "analysis") return copy("Analysis", "Phân tích");
    return type;
}

void overviewQualityRow(QVBoxLayout *layout, DashboardGlyph glyph, const QString &name, const QString &state,
                        const QString &tone, const QColor &ink, const QColor &accent, const OverviewLink &destination,
                        const OverviewLink &evidence, const Copy &copy, const OpenOverview &open)
{
    overviewRule(layout);
    auto *container = new QWidget;
    container->setObjectName("overviewQualityRow");
    auto policy = container->sizePolicy();
    policy.setHeightForWidth(true);
    container->setSizePolicy(policy);
    auto *row = new DashboardControlRow(container);
    row->setContentsMargins(3, 0, 3, 0);
    row->setSpacing(8);
    row->addWidget(outline(glyph, ink, 20));
    if (destination.route.isEmpty()) {
        auto *title = label(name, "overviewActionTitle");
        title->setWordWrap(false);
        title->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        row->addWidget(title);
    } else {
        auto *go = new QPushButton(name);
        go->setObjectName("overviewQualityAction");
        go->setProperty("textAction", true);
        go->setProperty("route", destination.route);
        QObject::connect(go, &QPushButton::clicked, go, [open, destination] { open(destination); });
        row->addWidget(go);
    }
    row->addStretch();
    for (const auto &status : state.split(QStringLiteral(" · "), Qt::SkipEmptyParts)) {
        auto *badge = label(status, "overviewStatusBadge");
        badge->setProperty("severity", tone);
        badge->setWordWrap(false);
        badge->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        badge->setAlignment(Qt::AlignCenter);
        badge->setToolTip(status);
        row->addWidget(badge);
    }
    if (!evidence.route.isEmpty()) {
        auto *report = new QPushButton;
        report->setObjectName("overviewQualityEvidence");
        report->setProperty("textAction", true);
        report->setIcon(dashboardOutlineIcon(DashboardGlyph::Evidence, accent));
        report->setAccessibleName(copy("Open evidence for %1", "Mở bằng chứng cho %1").arg(name));
        report->setToolTip(report->accessibleName());
        QObject::connect(report, &QPushButton::clicked, report, [open, evidence] { open(evidence); });
        row->addWidget(report);
    }
    layout->addWidget(container);
}

void renderDevelopmentOverview(QVBoxLayout *layout, const DevelopmentOverview &model, const Copy &copy,
                               const QColor &ink, const QColor &accent, bool light, bool attentionExpanded, const OpenOverview &open)
{
    const QColor warning(light ? "#a55400" : "#ffd08a");
    const QColor greenInk(light ? "#087344" : "#81e0ac");
    const QColor redInk(light ? "#a62d38" : "#ffacb4");
    const QColor violet(light ? "#7046c9" : "#c7adff");
    const QColor staleInk(light ? "#a65c00" : "#edaf53");
    const QColor unverifiedInk(light ? "#78899f" : "#a1b0c4");
    const int issues = int(model.issues.size()) + model.additionalIssues;
    const QString knownIssues = copy.number(issues);
    const QString total = issues == 0 && model.incomplete ? QStringLiteral("—") : knownIssues;

    auto *tiles = new OverviewTiles(layout);
    tiles->add(copy("Needs attention", "Cần xử lý"), total, DashboardGlyph::Warning, warning);
    tiles->add(copy("Plans in progress", "Kế hoạch đang thực hiện"), metric(copy, model.activePlans), DashboardGlyph::Pulse, accent);
    tiles->add(copy("Currently verified plans", "Kế hoạch có kiểm chứng hiện hành"),
               metric(copy, model.verifiedPlans), DashboardGlyph::Verified, greenInk);
    tiles->add(copy("Unfinished checkpoints", "Checkpoint chưa hoàn tất"),
               metric(copy, model.checkpoints), DashboardGlyph::History, violet,
               copy("Testing workspace", "Không gian Testing"));

    const auto issueCount = model.incomplete
        ? (issues == 1 ? copy("1 known issue", "1 vấn đề đã ghi nhận")
                       : copy("%1 known issues", "%1 vấn đề đã ghi nhận").arg(knownIssues))
        : (issues == 1 ? copy("1 issue", "1 vấn đề") : copy("%1 issues", "%1 vấn đề").arg(knownIssues));
    auto *attention = overviewPanel(layout, copy("Needs Attention", "Cần xử lý"), DashboardGlyph::Warning, warning, issueCount);
    constexpr qsizetype visibleIssues = 4;
    auto *moreIssues = new QWidget;
    auto *overflow = stack(moreIssues, 6);
    for (qsizetype i = 0; i < model.issues.size(); ++i) {
        const auto &issue = model.issues.at(i);
        const bool critical = issue.kind <= OverviewIssueKind::PerformanceRegression;
        auto glyph = DashboardGlyph::Information;
        if (issue.kind == OverviewIssueKind::UnfinishedCheckpoint || issue.kind == OverviewIssueKind::CheckpointReview)
            glyph = DashboardGlyph::History;
        const auto status = issueTitle(issue, copy);
        const bool failedWorkload = issue.kind == OverviewIssueKind::VerificationFailed && !issue.subject.isEmpty();
        QStringList detail{failedWorkload ? status : issue.subject,
                           verificationName(issue.verificationType, copy), QFileInfo(issue.link.repository).fileName()};
        detail.removeAll(QString{});
        if (!issue.profile.isEmpty()) detail << copy("Profile %1", "Hồ sơ %1").arg(issue.profile.left(8));
        if (issue.kind == OverviewIssueKind::PerformanceRegression)
            detail << copy("Median %1% slower", "Trung vị chậm hơn %1%")
                .arg(QLocale(copy.vietnamese ? QLocale::Vietnamese : QLocale::English).toString(issue.changePercent));
        if (issue.kind == OverviewIssueKind::CriteriaFailed)
            detail << copy("%1 failed", "%1 chưa đạt").arg(copy.number(issue.count));
        if (!issue.detail.isEmpty()) detail << issue.detail;
        if (detail.isEmpty() && issue.kind == OverviewIssueKind::UnfinishedCheckpoint)
            detail << copy("Review saved checkpoints for this workspace.", "Xem checkpoint đã lưu của không gian làm việc này.");
        auto *section = i < visibleIssues ? attention : overflow;
        if (issue.related.isEmpty()) {
            overviewRow(section, failedWorkload ? issue.subject : status, detail.join(" · "), commandFor(issue.link, copy),
                        glyph, critical ? redInk : warning, accent, issue.link, open);
        } else {
            overviewRule(section);
            auto *row = new QHBoxLayout;
            row->addWidget(outline(glyph, warning, 23));
            auto *summary = new QVBoxLayout;
            summary->setSpacing(2);
            summary->addWidget(label(status, "overviewActionTitle"));
            const bool reverify = issue.kind == OverviewIssueKind::CriteriaStale;
            if (!reverify) note(summary, QStringList{QFileInfo(issue.link.repository).fileName(), issue.detail}.join(" · "));
            row->addLayout(summary, 1);
            auto *affected = new QPushButton(reverify ? copy("%1 plans", "%1 kế hoạch").arg(copy.number(issue.related.size()))
                                                     : copy("%1 workloads", "%1 phép kiểm").arg(copy.number(issue.count)));
            affected->setObjectName(reverify ? "overviewAffectedPlans" : "overviewAffectedWorkloads");
            affected->setProperty("textAction", true);
            auto *menu = new QMenu(affected);
            for (const auto &[name, link] : issue.related) {
                auto *action = menu->addAction(dashboardMenuIcon(DashboardGlyph::Chevron, *menu), name + " · " + commandFor(link, copy));
                QObject::connect(action, &QAction::triggered, affected, [open, link] { open(link); });
            }
            affected->setMenu(menu);
            row->addWidget(affected, 0, Qt::AlignVCenter);
            section->addLayout(row);
        }
    }
    if (overflow->count()) {
        attention->addWidget(moreIssues);
        auto *more = new QToolButton;
        more->setObjectName("overviewMoreIssues");
        more->setCheckable(true);
        more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        const auto toggle = [more, moreIssues, copy, remaining = model.issues.size() - visibleIssues](bool expanded) {
            moreIssues->setVisible(expanded);
            more->setText(expanded ? copy("Show fewer issues", "Thu gọn danh sách")
                : copy("Show %1 more issues", "Hiện thêm %1 vấn đề").arg(copy.number(remaining)));
            setDashboardDisclosureIcon(more, expanded);
        };
        QObject::connect(more, &QToolButton::toggled, more, toggle);
        more->setChecked(attentionExpanded);
        toggle(attentionExpanded);
        attention->addWidget(more, 0, Qt::AlignLeft);
    } else {
        delete moreIssues;
    }
    if (model.additionalIssues)
        openPage(attention, copy("More verification issues in Reports && Evidence →", "Xem thêm lỗi trong Báo cáo && Bằng chứng →"),
            [open](const QString &) { open({"Evidence", {}, {}}); }, "Evidence");
    if (model.incomplete) {
        const bool loading = model.planRead.state == OverviewReadState::Loading || model.verificationRead.state == OverviewReadState::Loading
            || model.checkpointRead.state == OverviewReadState::Loading;
        const bool refreshing = model.planRead.state == OverviewReadState::Refreshing || model.verificationRead.state == OverviewReadState::Refreshing
            || model.checkpointRead.state == OverviewReadState::Refreshing;
        note(attention, loading ? copy("Loading observations…", "Đang tải dữ liệu…")
            : refreshing ? copy("Refreshing observations…", "Đang làm mới dữ liệu…")
            : copy("Issue count covers the available current sources. See coverage in the toolbar.",
                   "Số vấn đề chỉ tính nguồn hiện hành khả dụng. Xem phạm vi trên thanh công cụ."));
    } else if (model.issues.isEmpty())
        note(attention, copy("No open issues in the available sources.", "Không có vấn đề mở trong các nguồn hiện có."));

    auto *columns = new ResponsivePair(layout);
    auto *progress = overviewPanel(columns->left(), copy("Development verification", "Kiểm chứng phát triển"), DashboardGlyph::Layers, ink);
    const auto progressLine = [&](const OverviewProgress &value, bool headline) {
        const auto fraction = copy("%1 / %2", "%1 / %2").arg(copy.number(value.passed), copy.number(value.total));
        auto *heading = new QHBoxLayout;
        heading->setSpacing(8);
        if (headline) {
            auto *metricLabel = label(fraction, "overviewProgressMetric");
            metricLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
            heading->addWidget(metricLabel);
            heading->addWidget(label(copy("criteria passed", "tiêu chí đã đạt"), "overviewActionTitle"), 1);
        } else {
            heading->addWidget(label(value.title, "overviewActionTitle"), 1);
            auto *count = label(fraction);
            count->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
            heading->addWidget(count, 0, Qt::AlignRight);
        }
        progress->addLayout(heading);
        if (value.total <= 0) return;
        auto *bar = new QHBoxLayout;
        const auto percent = copy.number(qRound(100.0 * value.passed / value.total)) + "%";
        const QList<Bar> segments{{double(value.passed), greenInk}, {double(value.failed), redInk},
                                  {double(value.stale), staleInk}, {double(value.unverified), unverifiedInk}};
        const auto description = copy("%1 passed · %2 failed · %3 stale · %4 unverified",
                                      "%1 đạt · %2 chưa đạt · %3 đã cũ · %4 chưa kiểm chứng")
            .arg(copy.number(value.passed), copy.number(value.failed), copy.number(value.stale), copy.number(value.unverified));
        auto *measure = new MeasureBar(segments, value.total, description, headline ? 13 : 8);
        measure->setObjectName(headline ? "overviewCriteriaBar" : "overviewRoadmapBar");
        bar->addWidget(measure, 1);
        auto *percentage = label(percent, "meta");
        percentage->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
        bar->addWidget(percentage, 0, Qt::AlignRight);
        progress->addLayout(bar);
    };
    if (model.progress && model.progress->total > 0) {
        note(progress, copy("Criteria from approved plans in the planning ledger.",
                            "Tiêu chí thuộc các kế hoạch đã duyệt trong sổ kế hoạch."));
        progressLine(*model.progress, true);
        const auto &counts = *model.progress;
        auto *legend = new QGridLayout;
        legend->setHorizontalSpacing(12);
        legend->setVerticalSpacing(4);
        const std::array<QString, 4> names{copy("Passed", "Đạt"), copy("Failed", "Chưa đạt"),
                                          copy("Stale", "Đã cũ"), copy("Unverified", "Chưa kiểm chứng")};
        const std::array<int, 4> values{counts.passed, counts.failed, counts.stale, counts.unverified};
        const std::array<QColor, 4> colors{greenInk, redInk, staleInk, unverifiedInk};
        for (int i = 0; i < int(names.size()); ++i) {
            auto *entry = new QHBoxLayout;
            entry->setSpacing(6);
            auto *dot = new QWidget;
            dot->setFixedSize(8, 8);
            dot->setStyleSheet(QStringLiteral("background: %1; border-radius: 4px;").arg(colors.at(i).name()));
            entry->addWidget(dot, 0, Qt::AlignVCenter);
            entry->addWidget(label(names.at(i)), 1);
            auto *value = label(copy.number(values.at(i)), "overviewActionTitle");
            value->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
            entry->addWidget(value);
            legend->addLayout(entry, i / 2, i % 2);
        }
        legend->setColumnStretch(0, 1);
        legend->setColumnStretch(1, 1);
        progress->addLayout(legend);
    } else if (model.progress) {
        note(progress, copy("No approved criteria in this scope.", "Phạm vi này chưa có tiêu chí đã duyệt."));
    } else {
        note(progress, observationText(model.planRead, copy));
    }
    for (qsizetype i = 0; i < qMin<qsizetype>(2, model.roadmaps.size()); ++i) {
        overviewRule(progress);
        progressLine(model.roadmaps.at(i), false);
    }
    overviewRule(progress);
    openPage(progress, copy("Roadmap && Plans →", "Lộ trình && Kế hoạch →"),
        [open](const QString &) { open({"Roadmap", {}, {}}); }, "Roadmap");

    auto *engineering = overviewPanel(columns->right(), copy("Engineering quality", "Chất lượng kỹ thuật"), DashboardGlyph::Shield, ink);
    const bool failure = model.testsFailed.value_or(0) > 0;
    const bool passing = model.testsPassed.value_or(0) > 0;
    const bool stale = model.verificationRead.state == OverviewReadState::Stale;
    const auto unavailable = copy("Unavailable", "Không khả dụng");
    QStringList testingResults;
    if (failure) testingResults << copy("%1 failed", "%1 thất bại").arg(metric(copy, model.testsFailed));
    if (model.testsBlocked.value_or(0) > 0)
        testingResults << copy("%1 blocked", "%1 bị chặn").arg(metric(copy, model.testsBlocked));
    if (passing) testingResults << copy("%1 passing", "%1 đạt").arg(metric(copy, model.testsPassed));
    const auto noVerification = model.verificationRead.state == OverviewReadState::Empty ? unavailable
        : observationText(model.verificationRead, copy);
    const auto testState = !testingResults.isEmpty() ? testingResults.join(" · ")
        : model.testsPassed && model.testsFailed ? copy("No result", "Chưa có kết quả") : noVerification;
    const auto last = copy("Last observed · ", "Lần quan sát trước · ");
    overviewQualityRow(engineering, DashboardGlyph::Testing, copy("Testing", "Kiểm thử"), stale ? last + testState : testState,
                      failure ? "critical" : model.testsBlocked.value_or(0) ? "warning" : passing ? "positive" : "", ink, accent,
                      {"Quality", {}, model.repository}, model.testEvidence, copy, open);
    QStringList benchmarkResults;
    const auto addResult = [&](const std::optional<int> &amount, const QString &caption) {
        if (amount.value_or(0) > 0) benchmarkResults << caption.arg(metric(copy, amount));
    };
    addResult(model.benchmarkFailures, copy("%1 failed", "%1 thất bại"));
    addResult(model.benchmarkBlocked, copy("%1 blocked", "%1 bị chặn"));
    addResult(model.benchmarkRegressions, copy("%1 regressions", "%1 suy giảm đã xác nhận"));
    addResult(model.benchmarkSlower, copy("%1 slower readings", "%1 phép đo chậm hơn"));
    addResult(model.benchmarkMissingBaselines, copy("%1 need baseline", "%1 thiếu mốc"));
    addResult(model.benchmarks, copy("%1 measured", "%1 đã đo"));
    const auto benchmarkState = !benchmarkResults.isEmpty() ? benchmarkResults.join(" · ")
        : model.benchmarks ? copy("No measurement", "Chưa có phép đo") : noVerification;
    overviewQualityRow(engineering, DashboardGlyph::Benchmark, copy("Benchmark", "Đo kiểm"),
        stale ? last + benchmarkState : benchmarkState,
        model.benchmarkFailures.value_or(0) ? "critical"
            : model.benchmarkRegressions.value_or(0) || model.benchmarkBlocked.value_or(0) || model.benchmarkNeedsBaseline ? "warning" : "",
        ink, accent, {"Benchmark", {}, model.repository}, model.benchmarkEvidence, copy, open);
    if (model.ownerAccepted)
        overviewQualityRow(engineering, DashboardGlyph::Person, copy("Owner acceptance", "Chủ sở hữu nghiệm thu"),
        (*model.ownerAccepted ? copy("Accepted", "Đã nghiệm thu") : copy("Pending", "Đang chờ"))
            + (model.repository.isEmpty() && !model.acceptanceRead.repository.isEmpty()
                ? " · " + QFileInfo(model.acceptanceRead.repository).fileName() : QString{}),
        model.ownerAccepted.value_or(false) ? "positive" : "", ink, accent, {}, model.acceptanceEvidence, copy, open);
    overviewRule(engineering);
    openPage(engineering, copy("Reports && Evidence →", "Báo cáo && Bằng chứng →"),
        [open](const QString &) { open({"Evidence", {}, {}}); }, "Evidence");

    auto *recent = overviewPanel(layout, copy("Recent activity", "Hoạt động gần đây"), DashboardGlyph::List, ink);
    if (model.activity.isEmpty())
        note(recent, model.progress ? copy("No development updates recorded.", "Chưa ghi nhận cập nhật phát triển.")
                                    : copy("Development activity unavailable.", "Hoạt động phát triển không khả dụng."));
    for (const auto &event : model.activity) {
        const bool recordedVerification = event.status == "verified";
        const bool verified = recordedVerification && event.currentlyVerified && model.planRead.state != OverviewReadState::Stale;
        auto detail = event.summary.isEmpty() ? statusText(copy, event.status) : event.summary;
        const auto time = overviewTime(event.recordedAt, copy);
        if (!time.isEmpty()) detail = time + " · " + detail;
        if (recordedVerification)
            detail = (verified ? copy("Applicable verification", "Kiểm chứng còn áp dụng")
                               : copy("Historical verification", "Kiểm chứng lịch sử")) + " · " + detail;
        else if (!event.currentPlanRevision)
            detail = copy("Previous plan revision", "Phiên bản kế hoạch trước") + " · " + detail;
        overviewRow(recent, event.title, detail, copy("View progress", "Xem tiến độ"),
                    verified ? DashboardGlyph::Verified : recordedVerification ? DashboardGlyph::History : DashboardGlyph::Progress,
                    verified ? greenInk : recordedVerification ? unverifiedInk : accent,
                    accent, event.link, open);
    }

}
}
QStringList overviewCoverageLines(const DevelopmentOverview &model, bool vietnamese)
{
    const Copy copy{vietnamese};
    const auto line = [&](const QString &name, const OverviewObservation &source, const QString &scope, const QString &status = {}) {
        QStringList segments{name, scope, status.isEmpty() ? observationText(source, copy) : status, source.reason};
        segments.removeAll(QString{});
        return segments.join(" · ");
    };
    const auto selected = QFileInfo(model.repository).fileName();
    QString owner;
    if (model.ownerAccepted)
        owner = *model.ownerAccepted ? copy("Accepted", "Đã nghiệm thu") : copy("Pending", "Đang chờ");
    else if (model.acceptanceRead.state == OverviewReadState::Empty)
        owner = copy("No acceptance recorded", "Chưa ghi nhận nghiệm thu");
    else if (model.acceptanceRead.state == OverviewReadState::OutOfScope)
        owner = copy("Out of scope", "Ngoài phạm vi");
    if (!owner.isEmpty() && !model.acceptanceRead.observedAt.isEmpty())
        owner += " · " + overviewTime(model.acceptanceRead.observedAt, copy);
    QStringList lines{
        line(copy("Planning ledger", "Sổ kế hoạch"), model.planRead, model.repository.isEmpty()
            ? copy("All ledger repositories", "Mọi kho mã trong sổ") : selected),
        line(copy("Verification", "Kiểm chứng"), model.verificationRead, model.repository.isEmpty()
            ? copy("Validated repository revisions", "Revision kho mã đã xác minh") : selected),
        line(copy("Prerequisites", "Điều kiện kiểm chứng"), model.capabilityRead, model.repository.isEmpty()
            ? copy("Observed bindings in scope", "Liên kết đã quan sát trong phạm vi") : selected),
        line(copy("Checkpoints", "Checkpoint"), model.checkpointRead,
            (model.checkpointsLimitedScope ? copy("Limited scope", "Phạm vi giới hạn") + " · " : QString{})
                + copy("Testing workspace", "Không gian Testing") + " · " + QFileInfo(model.checkpointRead.repository).fileName()),
        line(copy("Owner evidence", "Bằng chứng nghiệm thu"), model.acceptanceRead,
            QFileInfo(model.acceptanceRead.repository).fileName(), owner)
    };
    if (model.registryRead)
        lines.prepend(line(copy("Repository discovery", "Dò tìm kho mã"), *model.registryRead,
                           QDir::toNativeSeparators(model.registryRead->repository)));
    if (model.capabilityBindings.size() > 1)
        for (const auto &binding : model.capabilityBindings)
            lines.append(line(copy("Prerequisites", "Điều kiện kiểm chứng"), binding, QFileInfo(binding.repository).fileName()));
    return lines;
}

QString overviewRefreshTime(const QDateTime &started, bool vietnamese)
{
    const Copy copy{vietnamese};
    return started.isValid() ? copy("Overview refresh started %1", "Bắt đầu làm mới tổng quan lúc %1")
        .arg(overviewTime(started.toString(Qt::ISODateWithMs), copy)) : copy("Waiting for observations", "Đang chờ dữ liệu quan sát");
}

QWidget *makeDevelopmentOverview(const DevelopmentOverview &model, bool vietnamese, const QColor &ink,
                                 const QColor &accent, bool light, bool attentionExpanded, const OpenOverview &open)
{
    const Copy copy{vietnamese};
    auto *page = new QWidget;
    page->setAccessibleName(copy("Development Overview", "Tổng quan phát triển"));
    auto *layout = stack(page, 14);
    layout->setContentsMargins(1, 1, 3, 12);
    renderDevelopmentOverview(layout, model, copy, ink, accent, light, attentionExpanded, open);
    layout->addStretch();
    return page;
}
