#include "dashboard_pages.h"
#include "dashboard_typography.h"
#include "dashboard_icons.h"
#include "dashboard_overview.h"

#include <QBoxLayout>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QJsonArray>
#include <QLabel>
#include <QMenu>
#include <QList>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QToolButton>
#include <QResizeEvent>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace {

using Navigate = std::function<void(const QString &)>;
using Details = std::function<void(const QString &, const QString &)>;

struct Copy {
    bool vietnamese;

    QString operator()(const char *english, const char *vietnamese) const
    {
        return QString::fromUtf8(this->vietnamese ? vietnamese : english);
    }

    QString number(qint64 value) const
    {
        return QLocale(vietnamese ? QLocale::Vietnamese : QLocale::English).toString(value);
    }
};

QString text(const QJsonObject &object, const char *key)
{
    return object.value(key).toString();
}

QString number(const Copy &copy, const QJsonValue &value)
{
    const auto count = value.toInteger(-1);
    return count >= 0 ? copy.number(count) : QStringLiteral("—");
}

QString list(const QJsonValue &value)
{
    QStringList items;
    for (const auto &item : value.toArray()) {
        if (item.isString())
            items.append(item.toString());
    }
    return items.join(QStringLiteral(", "));
}

QJsonObject section(const QJsonObject &response, const QString &id)
{
    const auto sections = response.value("sections").toArray();
    for (const auto &item : sections) {
        const auto object = item.toObject();
        if (object.value("id") == id)
            return object;
    }
    if (sections.size() == 1 && sections.first().toObject().value("status") != "PASS")
        return sections.first().toObject();
    return {};
}

QJsonValue read(const QJsonObject &section)
{
    if (section.value("status") != "PASS")
        return {};
    const auto payload = section.value("data");
    const auto object = payload.toObject();
    if (object.contains("schemaVersion") && object.contains("result"))
        return object.value("result");
    return payload;
}

QVBoxLayout *stack(QWidget *widget, int spacing = 10)
{
    auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(spacing);
    return layout;
}

QLabel *label(const QString &value, const char *role = nullptr)
{
    auto *result = new QLabel(value);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    result->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    auto policy = QSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    result->setSizePolicy(policy);
    if (role)
        result->setObjectName(role);
    return result;
}

QVBoxLayout *panel(QVBoxLayout *parent, const QString &title = {})
{
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    auto *layout = stack(frame, 7);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setAlignment(Qt::AlignTop);
    if (!title.isEmpty())
        layout->addWidget(label(title, "panelTitle"));
    parent->addWidget(frame);
    return layout;
}

void note(QVBoxLayout *layout, const QString &message)
{
    if (!message.isEmpty())
        layout->addWidget(label(message, "meta"));
}

void revisionNote(QVBoxLayout *layout,
                  std::initializer_list<std::pair<QString, QString>> revisions)
{
    QStringList captions;
    QStringList fullRevisions;
    for (const auto &[name, revision] : revisions) {
        if (revision.isEmpty())
            continue;
        const auto caption = name + " ";
        captions.append(caption + (revision.size() > 12 ? revision.left(12) + QStringLiteral("…") : revision));
        fullRevisions.append(caption + revision);
    }
    if (captions.isEmpty())
        return;
    auto *provenance = label(captions.join(QStringLiteral("  ·  ")), "meta");
    provenance->setToolTip(fullRevisions.join("\n"));
    provenance->setAccessibleName(fullRevisions.join(QStringLiteral(" · ")));
    layout->addWidget(provenance);
}

void field(QVBoxLayout *layout, const QString &name, const QString &value)
{
    if (value.isEmpty())
        return;
    auto *group = new QVBoxLayout;
    group->setSpacing(2);
    group->addWidget(label(name, "meta"));
    auto *content = label(value);
    content->setTextInteractionFlags(Qt::TextSelectableByMouse);
    group->addWidget(content);
    layout->addLayout(group);
}

void divider(QVBoxLayout *layout)
{
    auto *line = new QFrame;
    line->setObjectName("panelDivider");
    line->setFixedHeight(1);
    line->setStyleSheet("background: palette(mid); border: 0;");
    layout->addWidget(line);
}

QString severity(const QString &value)
{
    const auto key = value.toUpper();
    if (key == "PASS" || key == "AVAILABLE" || key == "MATCHED" || key == "MEASURED"
        || key == "READY" || key == "COMPATIBLE" || key == "ACCEPTED")
        return "positive";
    if (key == "BLOCKED" || key == "FAIL" || key == "BINDING-MISMATCH" || key == "PROBE-FAILED")
        return "critical";
    if (key == "AMBIGUOUS" || key == "NOT_RUN" || key == "UNAVAILABLE" || key == "IN-REVIEW"
        || key == "COMPLETION-UNVERIFIED" || key == "PREVIEW")
        return "warning";
    return "neutral";
}

QString statusText(const Copy &copy, const QString &value)
{
    if (value == "completion-unverified")
        return copy("Completion unverified", "Chưa kiểm chứng hoàn thành");
    if (value == "in-review")
        return copy("In review", "Đang rà soát");
    if (value == "blocked" || value == "BLOCKED")
        return copy("Blocked", "Bị chặn");
    if (value == "cancelled")
        return copy("Cancelled", "Đã hủy");
    if (value == "ready")
        return copy("Ready", "Sẵn sàng");
    if (value == "accepted")
        return copy("Accepted", "Đã nghiệm thu");
    if (value == "continuity")
        return copy("Resume required", "Cần tiếp tục qua Continuity");
    if (value == "awaiting-review")
        return copy("Awaiting review", "Đang chờ rà soát");
    if (value == "verification-pending")
        return copy("Verification pending", "Đang chờ kiểm chứng");
    if (value == "verification-failed")
        return copy("Verification failed", "Kiểm chứng thất bại");
    if (value == "matched")
        return copy("Matched", "Khớp");
    if (value == "binding-mismatch")
        return copy("Mismatch", "Không khớp");
    if (value == "available" || value == "AVAILABLE")
        return copy("Available", "Khả dụng");
    if (value == "unavailable" || value == "UNAVAILABLE")
        return copy("Unavailable", "Chưa khả dụng");
    if (value == "NOT_RUN")
        return copy("NOT_RUN · Not run", "NOT_RUN · Chưa chạy");
    if (value == "AMBIGUOUS")
        return copy("Selection required", "Cần chọn checkpoint");
    if (value == "NONE")
        return copy("No checkpoint", "Chưa có checkpoint");
    if (value == "PREVIEW")
        return copy("Preview", "Xem trước");
    return value.isEmpty() ? QStringLiteral("—") : value;
}

void badge(QVBoxLayout *layout, const Copy &copy, const QString &value)
{
    if (value.isEmpty())
        return;
    auto *result = label(statusText(copy, value), "badge");
    result->setWordWrap(false);
    result->setProperty("severity", severity(value));
    result->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    layout->addWidget(result, 0, Qt::AlignLeft);
}

void unavailable(QVBoxLayout *layout, const Copy &copy, const QJsonObject &source)
{
    if (source.value("status") != "PASS")
        badge(layout, copy, text(source, "status"));
    const auto reason = text(source, "reason");
    note(layout, reason.isEmpty() ? copy("No observation available.", "Chưa có dữ liệu quan sát.") : reason);
}

void statusLine(QVBoxLayout *layout, const Copy &copy, const QString &title, const QString &state)
{
    auto *widget = new QWidget;
    auto *row = new QHBoxLayout(widget);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    row->addWidget(label(title), 1);
    if (!state.isEmpty()) {
        auto *value = label(statusText(copy, state), "badge");
        value->setWordWrap(false);
        value->setProperty("severity", severity(state));
        value->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        row->addWidget(value, 0, Qt::AlignRight | Qt::AlignVCenter);
    }
    layout->addWidget(widget);
}

QPushButton *action(QVBoxLayout *layout, const QString &caption, const std::function<void()> &callback)
{
    if (!callback)
        return nullptr;
    auto *button = new QPushButton(caption);
    button->setObjectName("textAction");
    button->setCursor(Qt::PointingHandCursor);
    QObject::connect(button, &QPushButton::clicked, button, callback);
    layout->addWidget(button, 0, Qt::AlignLeft);
    return button;
}

void openPage(QVBoxLayout *layout, const QString &caption, const Navigate &navigate, const QString &page)
{
    if (navigate)
        action(layout, caption, [navigate, page] { navigate(page); });
}

void openDetails(QVBoxLayout *layout, const QString &caption, const Details &details,
                 const QString &query, const QString &record)
{
    if (details && !record.isEmpty())
        action(layout, caption, [details, query, record] { details(query, record); });
}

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

class ResponsivePair final : public QWidget {
public:
    explicit ResponsivePair(QVBoxLayout *parent, int leftWeight = 1)
    {
        columns_ = new QBoxLayout(QBoxLayout::TopToBottom, this);
        columns_->setContentsMargins(0, 0, 0, 0);
        columns_->setSpacing(14);
        for (size_t i = 0; i < layouts_.size(); ++i) {
            auto *widget = new QWidget;
            layouts_[i] = stack(widget, 14);
            columns_->addWidget(widget, i == 0 ? leftWeight : 1);
        }
        parent->addWidget(this);
    }

    QVBoxLayout *left() const { return layouts_[0]; }
    QVBoxLayout *right() const { return layouts_[1]; }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        columns_->setDirection(event->size().width() >= 700
            ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    }

private:
    QBoxLayout *columns_;
    std::array<QVBoxLayout *, 2> layouts_;
};

struct Bar {
    double value;
    QColor color;
};

class MeasureBar final : public QWidget {
public:
    MeasureBar(QList<Bar> segments, double scale, const QString &description, int height = 9)
        : segments_(std::move(segments)), scale_(scale)
    {
        setFixedHeight(height);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(description);
        setToolTip(description);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF track(rect());
        QPainterPath outline;
        outline.addRoundedRect(track, height() / 2.0, height() / 2.0);
        painter.setClipPath(outline);
        QColor background = palette().color(QPalette::Text);
        background.setAlpha(34);
        painter.fillRect(track, background);
        if (scale_ <= 0)
            return;
        double x = 0;
        for (const auto &segment : segments_) {
            const double width = std::clamp(segment.value / scale_, 0.0, 1.0) * track.width();
            painter.fillRect(QRectF(x, 0, width, track.height()), segment.color);
            x += width;
        }
    }

private:
    QList<Bar> segments_;
    double scale_;
};

const QColor blue("#5285ec");
const QColor green("#31a789");
const QColor red("#cf6d71");
const QColor slate("#7e91aa");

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
QString savedTime(const QJsonValue &value, const Copy &copy)
{
    if (!value.isDouble() || value.toInteger() <= 0)
        return {};
    const auto timestamp = QDateTime::fromMSecsSinceEpoch(value.toInteger()).toUTC();
    return copy("%1 UTC", "%1 UTC").arg(timestamp.toString("yyyy-MM-dd HH:mm:ss"));
}

QString acceptanceStatus(const QJsonObject &acceptance, const Copy &copy)
{
    if (acceptance.value("ownerAccepted").toBool())
        return copy("Owner accepted", "Chủ sở hữu đã nghiệm thu");
    if (acceptance.value("readyForOwnerAcceptance").toBool())
        return copy("Ready for owner acceptance", "Sẵn sàng để chủ sở hữu nghiệm thu");
    if (acceptance.value("readyForIndependentReview").toBool())
        return copy("Ready for independent review", "Sẵn sàng để rà soát độc lập");
    if (acceptance.value("state") == "technical-checks-outstanding")
        return copy("Technical checks outstanding", "Còn kiểm tra kỹ thuật chưa đạt");
    return text(acceptance, "state");
}

void verdict(QVBoxLayout *layout, const QJsonObject &data, const Copy &copy)
{
    const auto technical = data.value("technical").toObject();
    const auto acceptance = data.value("acceptance").toObject();
    statusLine(layout, copy, copy("Technical verdict", "Kết quả kỹ thuật"), text(technical, "technicalVerdict"));
    const auto state = acceptanceStatus(acceptance, copy);
    if (!state.isEmpty())
        field(layout, copy("Acceptance readiness", "Mức sẵn sàng nghiệm thu"), state);
    const auto outstanding = list(technical.value("outstanding"));
    if (!outstanding.isEmpty())
        field(layout, copy("Outstanding checks", "Kiểm tra còn thiếu"), outstanding);
}

struct BenchmarkSample {
    QString workload;
    qint64 items;
    double baseline;
    double candidate;
    double speedup;
};

QList<BenchmarkSample> benchmarkSamples(const QJsonObject &software)
{
    QList<BenchmarkSample> samples;
    if (software.value("measurementStatus") != "MEASURED" || software.value("unit") != "ms")
        return samples;

    for (const auto &item : software.value("search").toArray()) {
        const auto run = item.toObject();
        const auto comparison = run.value("comparison").toObject();
        if (comparison.value("status") != "COMPATIBLE")
            continue;
        const auto batch = [&](const char *lane) {
            return run.value(lane).toObject().value("batch").toObject().value("p50Ms").toDouble(-1.0);
        };
        const double baseline = batch("baseline");
        const double candidate = batch("candidate");
        if (!std::isfinite(baseline) || baseline < 0.0 || !std::isfinite(candidate) || candidate < 0.0)
            continue;
        samples.append({text(run, "workload"), run.value("itemCount").toInteger(-1),
            baseline, candidate, comparison.value("batchMedianSpeedup").toDouble(-1.0)});
    }
    return samples;
}

QString decimal(const Copy &copy, double value, int places)
{
    const QLocale locale(copy.vietnamese ? QLocale::Vietnamese : QLocale::English);
    return locale.toString(value, 'f', places);
}

QString sampleTitle(const BenchmarkSample &sample, const Copy &copy)
{
    if (sample.items > 0 && !sample.workload.isEmpty())
        return copy("%1 · %2 items", "%1 · %2 mục").arg(sample.workload, copy.number(sample.items));
    return sample.workload;
}

void showComparison(QVBoxLayout *layout, const BenchmarkSample &sample, const Copy &copy)
{
    const double scale = std::max(sample.baseline, sample.candidate);
    const auto title = sampleTitle(sample, copy);
    const auto axis = copy("Scale 0–%1 ms", "Thang đo 0–%1 ms").arg(decimal(copy, scale, 4));
    note(layout, title.isEmpty() ? axis : title + "  ·  " + axis);
    const auto baseline = copy("Baseline · %1 ms", "Đường cơ sở · %1 ms").arg(decimal(copy, sample.baseline, 4));
    const auto candidate = copy("Candidate · %1 ms", "Bản ứng viên · %1 ms").arg(decimal(copy, sample.candidate, 4));
    const auto lane = [&](const QString &caption, double value, const QColor &color) {
        auto *group = new QVBoxLayout;
        group->setSpacing(3);
        note(group, caption);
        group->addWidget(new MeasureBar({{value, color}}, scale, caption + " · " + axis));
        layout->addLayout(group);
    };
    lane(baseline, sample.baseline, slate);
    lane(candidate, sample.candidate, blue);
    if (std::isfinite(sample.speedup) && sample.speedup > 0.0)
        note(layout, copy("Owner-reported speedup · %1×", "Hệ số tăng tốc do chủ sở hữu báo cáo · %1×")
            .arg(decimal(copy, sample.speedup, 2)));
}

void workingPlans(QVBoxLayout *layout, const QJsonObject &source, const Copy &copy)
{
    const auto data = read(source).toObject();
    if (data.isEmpty()) {
        unavailable(layout, copy, source);
        return;
    }
    note(layout, copy("Staged working records · %1 approved plans", "Hồ sơ đang chuẩn bị · %1 kế hoạch đã duyệt")
        .arg(number(copy, data.value("approvedPlans"))));
    const auto progress = data.value("progress").toArray();
    if (progress.isEmpty()) {
        note(layout, copy("No development updates recorded.", "Chưa ghi nhận cập nhật phát triển."));
        return;
    }
    for (const auto &entry : progress) {
        const auto row = entry.toObject();
        divider(layout);
        statusLine(layout, copy, text(row, "planId"), text(row, "status"));
        note(layout, text(row, "summary"));
        note(layout, text(row, "recordedAt"));
        field(layout, copy("Recorded blockers", "Vướng mắc đã ghi"), list(row.value("blockers")));
        for (const auto &observation : row.value("evidence").toArray()) {
            const auto item = observation.toObject();
            statusLine(layout, copy, text(item, "criterionId"), text(item, "result"));
            note(layout, text(item, "observation"));
            field(layout, copy("Recorded artifact", "Tệp bằng chứng đã ghi"), text(item, "artifact"));
            field(layout, "SHA-256", text(item, "sha256"));
            note(layout, item.value("applicable").toBool()
                ? copy("Contributor observation · matches the current criterion basis",
                       "Quan sát do người thực hiện ghi · khớp cơ sở tiêu chí hiện tại")
                : copy("Contributor observation · historical basis",
                       "Quan sát do người thực hiện ghi · cơ sở lịch sử"));
        }
    }
}

void fixtureOverview(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy,
                     const Navigate &navigate, const Details &details)
{
    auto *summary = panel(layout, copy("Isolated fixture", "Fixture cô lập"));
    const auto validation = section(response, "Validation");
    const auto values = read(validation).toObject();
    if (values.isEmpty()) unavailable(summary, copy, validation);
    else {
        field(summary, copy("Managed records", "Hồ sơ quản lý"), number(copy, values.value("recordCount")));
        field(summary, copy("Tracked tasks", "Nhiệm vụ theo dõi"), number(copy, values.value("taskCount")));
        field(summary, copy("Ready tasks", "Nhiệm vụ sẵn sàng"), number(copy, values.value("readyCount")));
    }
    openPage(summary, copy("Open tasks →", "Mở nhiệm vụ →"), navigate, "Tasks");
    openPage(summary, copy("Open roadmap →", "Mở lộ trình →"), navigate, "Roadmap");
    openPage(summary, copy("Open continuity →", "Mở Tiếp nối →"), navigate, "Continuity");
    const auto legacy = read(section(response, "Project")).toObject().value("legacyReference").toObject();
    openDetails(summary, copy("Read recorded project state →", "Đọc trạng thái dự án đã ghi →"),
                details, "Document", text(legacy, "id"));
}

void worktree(QVBoxLayout *layout, const QJsonObject &source, const Copy &copy)
{
    const auto data = read(source).toObject();
    if (data.isEmpty()) {
        unavailable(layout, copy, source);
        return;
    }
    auto status = text(data, "status");
    if (status.isEmpty() && data.value("pinnedAtHead").isBool())
        status = data.value("pinnedAtHead").toBool() ? "matched" : "binding-mismatch";
    badge(layout, copy, status);
    field(layout, copy("Worktree", "Thư mục làm việc"), text(data, "path"));
    field(layout, copy("Selected revision", "Revision đã chọn"), text(data, "requestedRevision"));
    field(layout, copy("Observed HEAD", "HEAD quan sát"), text(data, "head"));
    field(layout, copy("Origin", "Nguồn Git"), list(data.value("origin")));
}

void repositories(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy)
{
    if (response.value("mode") != "fixture") {
        worktree(panel(layout, copy("Testing worktree", "Thư mục Testing")),
                 section(response, "Selected Rules worktree"), copy);
        return;
    }
    auto *bindings = panel(layout, copy("Fixture repository bindings", "Liên kết kho thử nghiệm"));
    const auto source = section(response, "Bindings");
    const auto data = read(source).toObject();
    if (!data.value("repositories").isArray()) {
        unavailable(bindings, copy, source);
        return;
    }
    const auto entries = data.value("repositories").toArray();
    if (entries.isEmpty())
        note(bindings, copy("No repository bindings are staged at this revision.", "Revision này chưa có liên kết kho."));
    bool first = true;
    for (const auto &entry : entries) {
        const auto binding = entry.toObject();
        if (!first)
            divider(bindings);
        first = false;
        statusLine(bindings, copy, text(binding, "id"), text(binding, "verification"));
        field(bindings, copy("Binding", "Liên kết"), text(binding, "binding"));
        field(bindings, copy("Revision", "Revision"), text(binding, "revision"));
        field(bindings, copy("Origin", "Nguồn Git"), text(binding, "origin"));
        field(bindings, copy("Local path", "Đường dẫn cục bộ"), text(binding, "localPath"));
    }
}

void recordRow(QVBoxLayout *layout, const QJsonObject &record, const Copy &copy)
{
    auto title = text(record, "title");
    const auto id = text(record, "id");
    if (title.isEmpty())
        title = id;
    statusLine(layout, copy, title, text(record, "status"));
    const auto source = text(record.value("source").toObject(), "path");
    if (!source.isEmpty())
        note(layout, source);
}

void referenceRows(QVBoxLayout *layout, const QJsonObject &source, const Copy &copy, const QString &empty)
{
    const auto value = read(source);
    if (!value.isArray()) {
        unavailable(layout, copy, source);
        return;
    }
    const auto entries = value.toArray();
    if (entries.isEmpty())
        note(layout, empty);
    bool first = true;
    for (const auto &item : entries) {
        const auto entry = item.toObject();
        if (!first)
            divider(layout);
        first = false;
        recordRow(layout, entry.value("record").toObject(), copy);
        note(layout, list(entry.value("sections")));
    }
}

void roadmap(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Details &details)
{
    const auto source = section(response, "Roadmap");
    auto *summary = panel(layout, copy("Staged roadmap", "Lộ trình trong bản đã ghim"));
    const auto data = read(source).toObject();
    if (!data.value("records").isArray()) {
        unavailable(summary, copy, source);
    } else {
        const auto entries = data.value("records").toArray();
        if (entries.isEmpty())
            note(summary, copy("No structured roadmap is staged at this revision.",
                "Revision này chưa có lộ trình có cấu trúc."));
        for (const auto &item : entries) {
            const auto entry = item.toObject();
            recordRow(summary, entry.value("roadmap").toObject(), copy);
        }
        const auto legacy = data.value("legacyReference").toObject();
        if (!legacy.isEmpty()) {
            note(summary, text(legacy, "title"));
            openDetails(summary, copy("Read the recorded roadmap →", "Đọc lộ trình đã ghi →"),
                details, "Document", text(legacy, "id"));
        }
    }

    const auto milestoneSource = section(response, "Milestones");
    const auto milestoneValue = read(milestoneSource);
    auto *milestones = panel(layout, copy("Milestones", "Các mốc"));
    if (!milestoneValue.isArray()) {
        unavailable(milestones, copy, milestoneSource);
    } else {
        const auto entries = milestoneValue.toArray();
        if (entries.isEmpty())
            note(milestones, copy("No staged milestones.", "Chưa có mốc trong bản đã ghim."));
        QList<QJsonObject> ordered;
        for (const auto &item : entries)
            ordered.append(item.toObject());
        std::stable_sort(ordered.begin(), ordered.end(), [](const QJsonObject &a, const QJsonObject &b) {
            return text(a, "order").toLongLong() < text(b, "order").toLongLong();
        });
        bool first = true;
        for (const auto &entry : ordered) {
            const auto milestone = entry.value("milestone").toObject();
            if (!first)
                divider(milestones);
            first = false;
            recordRow(milestones, milestone.value("record").toObject(), copy);
            const auto taskValue = entry.value("tasks");
            const auto accepted = entry.value("acceptedCount");
            if (taskValue.isArray() && accepted.isDouble()) {
                const auto count = taskValue.toArray().size();
                const auto progress = copy("%1 of %2 linked tasks accepted", "%1/%2 nhiệm vụ liên kết được nghiệm thu")
                    .arg(number(copy, accepted), copy.number(count));
                note(milestones, progress);
                if (count > 0)
                    milestones->addWidget(new MeasureBar({{accepted.toDouble(), green}}, count, progress));
            }
            const auto inReview = entry.value("inReviewCount");
            if (inReview.isDouble())
                note(milestones, copy("%1 in review", "%1 đang rà soát").arg(number(copy, inReview)));
            field(milestones, copy("Dependencies", "Phụ thuộc"), list(entry.value("dependencies")));
            field(milestones, copy("Linked tasks", "Nhiệm vụ liên kết"), list(taskValue));
            QStringList specifications;
            for (const auto &spec : entry.value("specifications").toArray())
                specifications.append(text(spec.toObject(), "id"));
            field(milestones, copy("Specifications", "Đặc tả"), specifications.join(", "));
        }
    }
    auto *planning = new ResponsivePair(layout);
    referenceRows(panel(planning->left(), copy("Specifications", "Đặc tả")),
        section(response, "Specifications"), copy,
        copy("No staged specifications.", "Chưa có đặc tả trong bản đã ghim."));
    referenceRows(panel(planning->right(), copy("Plans", "Kế hoạch")),
        section(response, "Plans"), copy,
        copy("No staged plans.", "Chưa có kế hoạch trong bản đã ghim."));
}

void checkRow(QVBoxLayout *layout, const Copy &copy, const QJsonObject &check)
{
    statusLine(layout, copy, text(check, "Id"), text(check, "Status"));
    note(layout, text(check, "Reason"));
}

void checkpointDetails(QVBoxLayout *layout, const Copy &copy, const QJsonObject &verification)
{
    auto *checkpoint = panel(layout, copy("Selected checkpoint", "Checkpoint đã chọn"));
    statusLine(checkpoint, copy, text(verification, "TaskId"), text(verification, "Status"));
    field(checkpoint, copy("Agent family", "Nhóm tác nhân"), text(verification, "AgentFamily"));
    field(checkpoint, copy("Checkpoint ID", "Mã checkpoint"), text(verification, "CheckpointId"));
    field(checkpoint, copy("Saved at", "Thời điểm lưu"), savedTime(verification.value("SavedAtUnixMs"), copy));
    field(checkpoint, copy("Lifecycle", "Vòng đời"), text(verification, "Lifecycle"));
    statusLine(checkpoint, copy, copy("Integrity", "Tính toàn vẹn"), text(verification, "IntegrityStatus"));
    statusLine(checkpoint, copy, copy("Evidence", "Bằng chứng"), text(verification, "EvidenceStatus"));
    statusLine(checkpoint, copy, copy("Completion review", "Rà soát hoàn thành"), text(verification, "CompletionStatus"));
    if (verification.value("RecoveryOnly").toBool())
        note(checkpoint, copy("Recovery only", "Chỉ khôi phục"));
    if (verification.value("CanContinue").isBool()) {
        note(checkpoint, verification.value("CanContinue").toBool()
            ? copy("Continuation authorized by this observation.", "Quan sát này xác nhận quyền tiếp tục.")
            : copy("Continuation unavailable from this checkpoint.", "Checkpoint này chưa cho phép tiếp tục."));
    }

    auto *health = new ResponsivePair(layout);
    auto *blockers = panel(health->left(), copy("Blockers", "Trở ngại"));
    const auto blocked = verification.value("Blockers");
    if (blocked.isArray() && blocked.toArray().isEmpty())
        note(blockers, copy("No blockers reported.", "Không có trở ngại được báo cáo."));
    for (const auto &blocker : blocked.toArray())
        note(blockers, blocker.toString());

    auto *checks = panel(health->right(), copy("Recorded checks", "Kiểm tra đã ghi"));
    const auto entries = verification.value("Checks").toArray();
    if (entries.isEmpty())
        note(checks, copy("No check observations available.", "Chưa có quan sát kiểm tra."));
    for (const auto &entry : entries)
        checkRow(checks, copy, entry.toObject());

    const auto acceptance = verification.value("Acceptance").toArray();
    if (!acceptance.isEmpty()) {
        auto *criteria = panel(layout, copy("Acceptance criteria", "Tiêu chí nghiệm thu"));
        for (const auto &entry : acceptance) {
            const auto item = entry.toObject();
            statusLine(criteria, copy, text(item, "Criterion"), text(item, "Status"));
            note(criteria, text(item, "Reason"));
        }
    }

    const auto git = verification.value("Git").toObject();
    if (!git.isEmpty()) {
        auto *gitPanel = panel(layout, copy("Checkpoint Git state", "Trạng thái Git của checkpoint"));
        if (git.value("Matches").isBool())
            badge(gitPanel, copy, git.value("Matches").toBool() ? "matched" : "binding-mismatch");
        field(gitPanel, copy("Recorded HEAD", "HEAD đã ghi"), text(git.value("Recorded").toObject(), "head"));
        field(gitPanel, copy("Observed HEAD", "HEAD quan sát"), text(git.value("Current").toObject(), "head"));
        const auto files = git.value("Changes").toObject().value("Files").toObject();
        for (auto it = files.constBegin(); it != files.constEnd(); ++it)
            statusLine(gitPanel, copy, it.key(), it.value().toString());
    }

    const auto progress = text(verification, "Progress");
    if (!progress.isEmpty()) {
        auto *notes = panel(layout, copy("Saved progress notes", "Ghi chú tiến độ đã lưu"));
        auto *content = label(progress);
        content->setTextInteractionFlags(Qt::TextSelectableByMouse);
        notes->addWidget(content);
    }
}

void checkpointSelector(QVBoxLayout *layout, const Copy &copy, const QJsonObject &discovery,
                        const QString &selected, const Details &details)
{
    if (discovery.isEmpty())
        return;
    badge(layout, copy, text(discovery, "Status"));
    for (const auto &blocker : discovery.value("Blockers").toArray())
        note(layout, blocker.toString());

    const auto candidates = discovery.value("Candidates").toArray();
    if (candidates.isEmpty())
        return;

    auto *familyFilter = new DashboardComboBox;
    familyFilter->setObjectName("checkpointAgentFamily");
    familyFilter->setAccessibleName(copy("Agent family", "Nhóm tác nhân"));
    familyFilter->addItem(copy("All agents", "Mọi tác nhân"), QString{});
    familyFilter->addItem("Codex", "codex");
    familyFilter->addItem("Claude Code", "claude-code");
    layout->addWidget(familyFilter);
    auto *selection = new DashboardComboBox;
    selection->setAccessibleName(copy("Eligible checkpoint task", "Nhiệm vụ có checkpoint đủ điều kiện"));
    selection->setObjectName("checkpointCandidate");
    selection->setPlaceholderText(copy("Select a checkpoint task", "Chọn nhiệm vụ có checkpoint"));
    layout->addWidget(selection);
    const auto populate = [selection, familyFilter, candidates, selected] {
        selection->clear();
        int selectedIndex = -1;
        const auto filter = familyFilter->currentData().toString();
        for (const auto &entry : candidates) {
            const auto item = entry.toObject();
            const auto id = text(item, "TaskId");
            const auto checkpoint = text(item, "CheckpointId");
            const auto family = text(item, "AgentFamily");
            if (id.isEmpty() || checkpoint.isEmpty() || (!filter.isEmpty() && family != filter)) continue;
            const auto identity = family.isEmpty() ? id + "@" + checkpoint : family + "@" + id + "@" + checkpoint;
            selection->addItem(id + (family.isEmpty() ? QString{} : QStringLiteral("  ·  ") + family), identity);
            selection->setItemData(selection->count() - 1, checkpoint, Qt::ToolTipRole);
            selection->setItemData(selection->count() - 1, item.value("Ambiguous").toBool(), Qt::UserRole + 1);
            if (identity == selected) selectedIndex = selection->count() - 1;
        }
        if (selectedIndex < 0 && selection->count() == 1) selectedIndex = 0;
        selection->setCurrentIndex(selectedIndex);
    };
    QObject::connect(familyFilter, &QComboBox::currentIndexChanged, selection, populate);
    populate();

    if (details) {
        auto *verify = action(layout, copy("Verify selected checkpoint →", "Kiểm chứng checkpoint đã chọn →"),
            [selection, details] {
                const auto identity = selection->currentData().toString();
                if (!identity.isEmpty() && !selection->currentData(Qt::UserRole + 1).toBool())
                    details("Continuity", identity);
            });
        verify->setObjectName("verifyCheckpointCandidate");
        const auto update = [verify, selection, copy] {
            const bool ambiguous = selection->currentData(Qt::UserRole + 1).toBool();
            verify->setEnabled(selection->currentIndex() >= 0 && !ambiguous);
            verify->setToolTip(ambiguous ? copy("This checkpoint is present in multiple stores.", "Checkpoint này có ở nhiều vùng lưu trữ.") : QString{});
        };
        update();
        QObject::connect(selection, &QComboBox::currentIndexChanged, verify, update);
    }
}

void continuity(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Navigate &navigate, const Details &details)
{
    if (response.value("mode") == "fixture") {
        auto *progress = panel(layout, copy("Isolated fixture progress", "Tiến độ dữ liệu thử cô lập"));
        const auto source = section(response, "Fixture progress");
        const auto result = read(source).toObject();
        if (result.isEmpty()) {
            unavailable(progress, copy, source);
        } else {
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
        return;
    }
    const auto source = section(response, "Task Continuity");
    const auto data = read(source).toObject();
    auto *discovery = panel(layout, copy("Checkpoint discovery", "Tìm checkpoint"));
    if (data.isEmpty()) {
        unavailable(discovery, copy, source);
        if (source.value("status") == "BLOCKED" && navigate) {
            auto *configure = new QPushButton(copy("Open workspace settings", "Mở cài đặt workspace"));
            configure->setObjectName("checkpointSettings");
            discovery->addWidget(configure, 0, Qt::AlignLeft);
            QObject::connect(configure, &QPushButton::clicked, configure, [navigate] { navigate("Settings"); });
        }
        return;
    }
    const auto verification = data.value("verification").toObject();
    const auto selection = data.value("discovery").toObject();
    field(discovery, copy("Repository", "Kho mã"), text(data, "repository"));
    field(discovery, copy("Checkpoint storage", "Nơi lưu checkpoint"), text(data, "checkpointRoot"));
    const auto verifiedIdentity = QStringList{text(verification, "AgentFamily"), text(verification, "TaskId"),
        text(verification, "CheckpointId")}.join("@");
    checkpointSelector(discovery, copy, selection, verifiedIdentity, details);
    if (selection.value("Status") == "NONE" || selection.value("Status") == "BLOCKED") {
        note(discovery, copy("Check local storage in Settings or select the evidence profile for this worktree.",
                             "Kiểm tra nơi lưu cục bộ trong Cài đặt hoặc chọn hồ sơ bằng chứng cho worktree này."));
        if (navigate) action(discovery, copy("Open workspace settings", "Mở cài đặt workspace"), [navigate] { navigate("Settings"); });
    }
    if (!verification.isEmpty())
        checkpointDetails(layout, copy, verification);
}

void evidenceChecks(QVBoxLayout *layout, const Copy &copy, const QJsonObject &report)
{
    const auto checks = report.value("checks").toArray();
    if (checks.isEmpty()) {
        note(layout, copy("No bound check observations.", "Chưa có quan sát kiểm tra được liên kết."));
        return;
    }
    bool first = true;
    for (const auto &item : checks) {
        const auto check = item.toObject();
        if (!first)
            divider(layout);
        first = false;
        statusLine(layout, copy, text(check, "id"), text(check, "originalVerdict"));
        const auto applicability = text(check, "applicability");
        const auto criteria = list(check.value("criterionIds"));
        if (!applicability.isEmpty())
            note(layout, copy("Applicability · %1", "Phạm vi áp dụng · %1").arg(applicability));
        if (!criteria.isEmpty())
            note(layout, copy("Criteria · %1", "Tiêu chí · %1").arg(criteria));
        note(layout, text(check, "reason"));
        field(layout, copy("Provenance", "Nguồn gốc"), text(check, "provenance"));
        statusLine(layout, copy, copy("Review status", "Trạng thái rà soát"), text(check, "reviewStatus"));
        if (check.value("required").isBool())
            note(layout, check.value("required").toBool() ? copy("Required", "Bắt buộc") : copy("Unchanged obligation", "Nghĩa vụ không đổi"));
        note(layout, text(check, "selectionReason"));
    }
}

void qualityImpact(QVBoxLayout *layout, const Copy &copy, const QJsonObject &source)
{
    const auto data = read(source).toObject();
    if (data.isEmpty()) {
        unavailable(layout, copy, source);
        return;
    }
    field(layout, copy("Baseline revision", "Revision cơ sở"), text(data, "baseline"));
    field(layout, copy("Candidate revision", "Revision ứng viên"), text(data, "candidate"));
    field(layout, copy("Affected components", "Thành phần bị ảnh hưởng"), list(data.value("affectedComponents")));
    const auto changes = data.value("changes").toArray();
    if (data.value("changes").isArray())
        note(layout, copy("%1 changed paths", "%1 đường dẫn thay đổi").arg(copy.number(changes.size())));
    for (const auto &item : changes) {
        const auto change = item.toObject();
        statusLine(layout, copy, text(change, "path"), text(change, "status"));
    }

    const auto required = data.value("requiredChecks").toArray();
    if (data.value("requiredChecks").isArray())
        note(layout, copy("%1 required checks", "%1 kiểm tra bắt buộc").arg(copy.number(required.size())));
    for (const auto &item : required) {
        const auto check = item.toObject();
        field(layout, text(check, "id"), text(check, "reason"));
    }
    const auto unresolved = data.value("unresolvedImpact").toArray();
    if (!unresolved.isEmpty()) {
        note(layout, copy("%1 paths with unresolved impact", "%1 đường dẫn có tác động chưa xác định")
            .arg(copy.number(unresolved.size())));
        for (const auto &item : unresolved) {
            const auto issue = item.toObject();
            field(layout, text(issue, "path"), text(issue, "reason"));
        }
    }
}

void qualityTools(QVBoxLayout *layout, const Copy &copy, const QJsonObject &source)
{
    const auto data = read(source).toObject();
    if (!data.value("tools").isArray()) {
        unavailable(layout, copy, source);
        return;
    }
    const auto tools = data.value("tools").toArray();
    if (tools.isEmpty())
        note(layout, copy("No tool observations returned.", "Chưa có quan sát công cụ."));
    bool first = true;
    for (const auto &item : tools) {
        const auto tool = item.toObject();
        if (!first)
            divider(layout);
        first = false;
        statusLine(layout, copy, text(tool, "id"), text(tool, "availability"));
        note(layout, text(tool, "version"));
        note(layout, list(tool.value("capabilities")));
        note(layout, text(tool, "reason"));
    }
}

void quality(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Navigate &navigate)
{
    auto *summary = panel(layout, copy("Quality verdict", "Kết quả chất lượng"));
    const auto source = section(response, "Quality report");
    const auto report = read(source).toObject();
    if (report.isEmpty()) {
        unavailable(summary, copy, source);
    } else {
        verdict(summary, report, copy);
        auto *assessments = new ResponsivePair(layout);
        auto *checks = panel(assessments->left(), copy("Check assessments", "Đánh giá các kiểm tra"));
        auto *observations = panel(assessments->right(), copy("Tests, coverage and diagnostics", "Kiểm thử, độ bao phủ và chẩn đoán"));
        const auto testing = report.value("domains").toObject().value("testingAndCodeQuality").toObject();
        const auto artifact = testing.value("normalized").toObject();
        const auto normalized = artifact.value("normalized").toObject();
        if (normalized.isEmpty()) {
            note(observations, copy("No normalized test, coverage or diagnostic artifact is bound.",
                                    "Chưa gắn bằng chứng chuẩn hoá cho kiểm thử, độ bao phủ hay chẩn đoán."));
        } else {
            field(observations, copy("Tool", "Công cụ"), text(normalized, "tool"));
            badge(observations, copy, text(normalized, "status"));
            const auto counts = normalized.value("counts").toObject();
            if (counts.value("total").isDouble())
                note(observations, copy("%1 passed · %2 failed · %3 total", "%1 đạt · %2 lỗi · %3 tổng cộng")
                    .arg(number(copy, counts.value("passed")), number(copy, counts.value("failed")),
                         number(copy, counts.value("total"))));
            for (const auto &item : normalized.value("coverage").toArray()) {
                const auto row = item.toObject();
                if (row.value("unit") == "percent" && row.value("value").isDouble())
                    field(observations, text(row, "kind") + (row.contains("dataset")
                              ? " · " + number(copy, row.value("dataset")) : QString{}),
                          copy("%1% coverage · %2 of %3", "Bao phủ %1% · %2/%3")
                              .arg(decimal(copy, row.value("value").toDouble(), 2), number(copy, row.value("covered")),
                                   number(copy, row.value("total"))));
            }
            const auto diagnostics = normalized.value("diagnostics").toArray();
            if (normalized.value("diagnostics").isArray())
                note(observations, copy("%1 diagnostics", "%1 mục chẩn đoán").arg(copy.number(diagnostics.size())));
            const auto visible = qMin<qsizetype>(20, diagnostics.size());
            for (qsizetype index = 0; index < visible; ++index) {
                const auto row = diagnostics.at(index).toObject();
                field(observations, text(row, "severity"), text(row, "message"));
                note(observations, text(row, "path"));
            }
            if (visible < diagnostics.size())
                note(observations, copy("Showing the first 20 diagnostics. See the bound artifact for the full list.",
                                        "Hiển thị 20 mục đầu. Xem tệp đã gắn để đọc toàn bộ chẩn đoán."));
            const auto original = artifact.value("originalArtifact").toObject();
            field(observations, copy("Original artifact", "Tệp bằng chứng gốc"), text(original, "path"));
            field(observations, "SHA-256", text(original, "sha256"));
        }
        evidenceChecks(checks, copy, report);
        openPage(summary, copy("Open evidence →", "Mở bằng chứng →"), navigate, "Evidence");
    }
    qualityImpact(panel(layout, copy("Impact plan", "Kế hoạch theo tác động")), copy, section(response, "Impact plan"));
    qualityTools(panel(layout, copy("Tool observations", "Quan sát công cụ")), copy, section(response, "Tools"));
}


void artifact(QVBoxLayout *layout, const QJsonObject &data, const QString &name)
{
    if (data.isEmpty())
        return;
    field(layout, name, text(data, "path"));
    field(layout, "SHA-256", text(data, "sha256"));
}

void softwareBenchmark(QVBoxLayout *layout, const Copy &copy, const QJsonObject &software)
{
    const auto state = text(software, "measurementStatus");
    badge(layout, copy, state.isEmpty() ? text(software, "status") : state);
    note(layout, text(software, "reason"));
    field(layout, copy("Workload", "Khối lượng thử"), text(software, "workload"));
    field(layout, copy("Captured UTC", "Thời điểm đo UTC"), text(software, "capturedAtUtc"));

    const auto samples = benchmarkSamples(software);
    if (samples.isEmpty())
        note(layout, copy("No compatible batch p50 measurements available.", "Chưa có số đo p50 tương thích theo lô."));
    else
        note(layout, copy("Median batch latency · milliseconds", "Độ trễ trung vị mỗi lô · mili giây"));
    for (const auto &sample : samples) {
        divider(layout);
        showComparison(layout, sample, copy);
    }
    for (const auto &item : software.value("search").toArray()) {
        const auto run = item.toObject();
        const auto comparison = run.value("comparison").toObject();
        if (comparison.value("status") == "COMPATIBLE")
            continue;
        divider(layout);
        statusLine(layout, copy, text(run, "workload"), text(comparison, "status"));
        note(layout, text(comparison, "reason"));
    }

    if (software.value("status").isString())
        statusLine(layout, copy, copy("Quality verdict", "Kết quả chất lượng"), text(software, "status"));
    const auto runs = software.value("repetitions").toObject();
    if (runs.value("search").isDouble())
        note(layout, copy("Search repetitions · %1", "Số lần lặp tìm kiếm · %1")
            .arg(number(copy, runs.value("search"))));
    const auto method = software.value("methodology").toObject();
    field(layout, copy("Batch methodology", "Phương pháp đo theo lô"), text(method, "queryBatch"));
    if (method.value("indexConstructionIncludedInQueries").isBool())
        note(layout, method.value("indexConstructionIncludedInQueries").toBool()
            ? copy("Query timing includes index construction.", "Thời gian truy vấn gồm thời gian lập chỉ mục.")
            : copy("Index construction is timed separately.", "Thời gian lập chỉ mục được đo riêng."));
    for (const auto &limitation : software.value("limitations").toArray())
        note(layout, limitation.toString());
    note(layout, copy("Historical series unavailable in this report.", "Báo cáo này chưa có chuỗi dữ liệu theo thời gian."));
}

void benchmarkSource(QVBoxLayout *layout, const Copy &copy, const QJsonObject &software)
{
    const auto source = software.value("provenance").toObject();
    field(layout, copy("Software baseline revision", "Revision cơ sở của phần mềm"),
        text(source.value("baseline").toObject(), "revision"));
    field(layout, copy("Software candidate revision", "Revision ứng viên của phần mềm"),
        text(source.value("candidate").toObject(), "revision"));
    const auto env = software.value("environment").toObject();
    QStringList platform;
    for (const auto key : {"os", "cpu", "node"}) {
        const auto value = text(env, key);
        if (!value.isEmpty())
            platform.append(value);
    }
    field(layout, copy("Run environment", "Môi trường đo"), platform.join(" · "));
    const auto report = software.value("artifacts").toObject().value("ownerReport").toObject();
    artifact(layout, report, copy("Owner report", "Báo cáo của chủ sở hữu"));
}

void agentBenchmark(QVBoxLayout *layout, const Copy &copy, const QJsonObject &agent)
{
    badge(layout, copy, text(agent, "mode"));
    statusLine(layout, copy, copy("Execution outcome", "Kết quả thực thi"), text(agent, "status"));
    note(layout, text(agent, "reason"));
    field(layout, copy("Session", "Phiên"), text(agent, "session"));
    field(layout, copy("Source revision", "Revision nguồn"), text(agent, "sourceRevision"));
    field(layout, copy("Source kind", "Loại nguồn"), text(agent, "sourceKind"));
    field(layout, copy("Requested model", "Mô hình được yêu cầu"), text(agent, "modelRequested"));
    if (agent.value("plannedRoleCalls").isDouble())
        field(layout, copy("Planned role calls", "Lượt gọi vai trò dự kiến"), number(copy, agent.value("plannedRoleCalls")));
    if (agent.value("observedRoleCalls").isDouble())
        field(layout, copy("Observed role calls", "Lượt gọi vai trò quan sát được"), number(copy, agent.value("observedRoleCalls")));
    if (agent.value("observedNativeCalls").isDouble())
        field(layout, copy("Observed native calls", "Lượt gọi native quan sát được"), number(copy, agent.value("observedNativeCalls")));
    const auto cases = agent.value("cases").toArray();
    if (cases.isEmpty())
        return;
    for (const auto &item : cases) {
        const auto testcase = item.toObject();
        statusLine(layout, copy, text(testcase, "id"), text(testcase, "status"));
    }
}

void benchmark(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Navigate &navigate)
{
    const auto source = section(response, "Benchmark evidence");
    const auto result = read(source).toObject();
    if (result.isEmpty()) {
        auto *software = panel(layout, copy("Software performance", "Hiệu năng phần mềm"));
        unavailable(software, copy, source);
        return;
    }

    auto *comparison = new ResponsivePair(layout, 2);
    comparison->right()->setAlignment(Qt::AlignTop);
    auto *software = panel(comparison->left(), copy("Software performance", "Hiệu năng phần mềm"));
    const auto measured = result.value("software").toObject();
    if (measured.isEmpty())
        unavailable(software, copy, {});
    else
        softwareBenchmark(software, copy, measured);

    const auto agent = result.value("agent").toObject();
    auto *agentPanel = panel(comparison->right(), copy("Agent benchmark", "Đo kiểm agent"));
    if (agent.isEmpty())
        unavailable(agentPanel, copy, {});
    else
        agentBenchmark(agentPanel, copy, agent);

    auto *provenance = panel(comparison->right(), copy("Benchmark provenance", "Nguồn gốc đo kiểm"));
    if (!measured.isEmpty())
        benchmarkSource(provenance, copy, measured);
    field(provenance, copy("Quality baseline revision", "Revision cơ sở của báo cáo chất lượng"), text(result, "baseline"));
    field(provenance, copy("Quality candidate revision", "Revision ứng viên của báo cáo chất lượng"), text(result, "candidate"));
    const auto manifest = agent.value("artifacts").toObject().value("manifest").toObject();
    artifact(provenance, manifest, copy("Agent manifest", "Manifest của agent"));
    openPage(provenance, copy("Open evidence →", "Mở bằng chứng →"), navigate, "Evidence");
}

void evidence(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Navigate &navigate)
{
    auto *observations = panel(layout, copy("Development evidence", "Bằng chứng phát triển"));
    workingPlans(observations, section(response, "Working plans"), copy);
    openPage(observations, copy("Open progress and changelog →", "Mở tiến độ và nhật ký →"), navigate, "Progress");

    auto *summary = panel(layout, copy("Evidence coverage", "Phạm vi bằng chứng"));
    const auto source = section(response, "Evidence report");
    const auto report = read(source).toObject();
    if (report.isEmpty()) {
        unavailable(summary, copy, source);
        return;
    }

    verdict(summary, report, copy);
    field(summary, copy("Baseline revision", "Revision cơ sở"), text(report, "baseline"));
    field(summary, copy("Candidate revision", "Revision ứng viên"), text(report, "candidate"));

    const auto domains = report.value("domains").toObject();
    const auto testing = domains.value("testingAndCodeQuality").toObject();
    const auto claim = testing.value("verifiedClaim").toObject();
    if (!claim.isEmpty()) {
        auto *claimPanel = panel(layout, copy("Claim report", "Báo cáo kiểm chứng tuyên bố"));
        badge(claimPanel, copy, text(claim, "reportStatus"));
        note(claimPanel, text(claim, "reason"));
        field(claimPanel, copy("Evidence ID", "Mã bằng chứng"), text(claim, "evidenceId"));
        field(claimPanel, copy("Checkpoint ID", "Mã checkpoint"), text(claim, "checkpointId"));
        const auto outcome = claim.value("claim").toObject();
        statusLine(claimPanel, copy, copy("Claim outcome", "Kết quả kiểm chứng"), text(outcome, "status"));
        field(claimPanel, copy("Source revision", "Revision nguồn"), text(outcome, "revision"));
        for (const auto &item : outcome.value("stages").toArray()) {
            const auto stage = item.toObject();
            statusLine(claimPanel, copy, text(stage, "id"), text(stage, "status"));
            note(claimPanel, text(stage, "reason"));
        }
    }

    const auto software = domains.value("softwarePerformance").toObject();
    const auto agent = domains.value("agentBenchmark").toObject();
    if (!software.isEmpty() || !agent.isEmpty()) {
        auto *sources = panel(layout, copy("Benchmark observations", "Quan sát đo kiểm"));
        if (!software.isEmpty()) {
            const auto state = text(software, "measurementStatus");
            statusLine(sources, copy, copy("Software performance", "Hiệu năng phần mềm"),
                state.isEmpty() ? text(software, "status") : state);
            artifact(sources, software.value("artifacts").toObject().value("ownerReport").toObject(),
                copy("Owner report", "Báo cáo của chủ sở hữu"));
        }
        if (!agent.isEmpty()) {
            statusLine(sources, copy, copy("Agent benchmark", "Đo kiểm agent"), text(agent, "mode"));
            statusLine(sources, copy, copy("Agent execution", "Thực thi agent"), text(agent, "status"));
            artifact(sources, agent.value("artifacts").toObject().value("manifest").toObject(),
                copy("Agent manifest", "Manifest của agent"));
        }
        openPage(sources, copy("Open benchmarks →", "Mở đo kiểm →"), navigate, "Benchmark");
    }

    auto *checks = panel(layout, copy("Bound check evidence", "Bằng chứng kiểm tra được liên kết"));
    evidenceChecks(checks, copy, report);
}

} // namespace

QWidget *makeDashboardPage(
    const QString &key,
    const QHash<QString, QJsonObject> &responses,
    bool vietnamese,
    const std::function<void(const QString &query)> &navigate,
    const std::function<void(const QString &query, const QString &record)> &details)
{
    auto *page = new QWidget;
    auto *layout = stack(page, 14);
    const Copy copy{vietnamese};
    const auto response = responses.value(key);
    if (key == "Overview")
        fixtureOverview(layout, response, copy, navigate, details);
    else if (key == "Repositories")
        repositories(layout, response, copy);
    else if (key == "Roadmap")
        roadmap(layout, response, copy, details);
    else if (key == "Continuity")
        continuity(layout, response, copy, navigate, details);
    else if (key == "Quality")
        quality(layout, response, copy, navigate);
    else if (key == "Benchmark")
        benchmark(layout, response, copy, navigate);
    else if (key == "Evidence")
        evidence(layout, response, copy, navigate);
    layout->addStretch();
    return page;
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
