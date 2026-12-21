#include "dashboard_pages.h"
#include "dashboard_typography.h"

#include <QBoxLayout>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QJsonArray>
#include <QLabel>
#include <QList>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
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

void attentionRow(QVBoxLayout *layout, const QString &title, const QString &description,
                  const QString &severity, const QString &route, const QString &id, const Details &open)
{
    auto *button = new OverviewAction;
    auto *row = new QHBoxLayout(button);
    row->setContentsMargins(8, 6, 8, 6);
    auto *summary = new QVBoxLayout;
    summary->setSpacing(3);
    auto *heading = label(title, "overviewActionTitle");
    heading->setProperty("severity", severity);
    summary->addWidget(heading);
    if (!description.isEmpty()) note(summary, description);
    row->addLayout(summary, 1);
    auto *arrow = label(QStringLiteral("›"), "overviewActionArrow");
    arrow->setFixedWidth(20);
    arrow->setAlignment(Qt::AlignCenter);
    row->addWidget(arrow);
    for (auto *part : button->findChildren<QLabel *>()) part->setAttribute(Qt::WA_TransparentForMouseEvents);
    button->setObjectName("overviewAction");
    button->setProperty("textAction", true);
    button->setProperty("route", route);
    button->setProperty("record", id);
    button->setAccessibleName(title);
    button->setAccessibleDescription(description);
    button->setMinimumHeight(32);
    QObject::connect(button, &QPushButton::clicked, button, [open, route, id] { open(route, id); });
    layout->addWidget(button);
}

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
const QColor amber("#dba456");
const QColor red("#cf6d71");
const QColor slate("#7e91aa");

void developmentOverview(QVBoxLayout *layout, const QHash<QString, QJsonObject> &observations,
                         const Copy &copy, const Details &open)
{
    const auto planSource = section(observations.value("WorkingPlans"), "Working plans");
    const auto plans = read(planSource).toObject();
    const auto activity = observations.value("Activity");
    const auto quality = activity.value("summary").toObject();
    const auto checkpointSource = section(observations.value("Continuity"), "Task Continuity");
    const auto checkpoints = read(checkpointSource).toObject();
    const auto discovery = checkpoints.value("discovery").toObject();
    const auto candidates = discovery.value("Candidates").toArray();
    const auto planMetrics = plans.value("planMetrics").toArray();
    const auto progress = plans.value("progress").toArray();
    const auto issues = quality.value("currentIssues").toArray();
    const bool partial = activity.value("truncated").toBool() || activity.value("unreadable").toInt() > 0;

    auto *attention = panel(layout, copy("Needs Attention", "Cần xử lý"));
    attention->parentWidget()->setProperty("overviewAttention", true);
    const auto add = [&](const QString &title, const QString &description, const QString &severity,
                         const QString &route, const QString &id = {}) {
        attentionRow(attention, title, description, severity, route, id, open);
    };

    if (planSource.value("status") == "BLOCKED")
        add(copy("Working plans unavailable", "Kế hoạch đang làm không khả dụng"),
            text(planSource, "reason"), "critical", "Roadmap");
    const auto blocked = std::find_if(planMetrics.cbegin(), planMetrics.cend(), [](const auto &item) {
        return item.toObject().value("state") == "blocked";
    });
    if (blocked != planMetrics.cend()) {
        const auto plan = (*blocked).toObject();
        const auto id = text(plan, "id");
        const auto event = std::find_if(progress.cbegin(), progress.cend(), [id](const auto &item) {
            return item.toObject().value("planId") == id;
        });
        const auto reason = event == progress.cend() ? QString{} : list((*event).toObject().value("blockers"));
        const auto title = text(plan, "title");
        add(plans.value("blockedPlans").toInt() == 1 ? copy("Plan blocked", "Kế hoạch bị chặn")
                : copy("%1 blocked plans", "%1 kế hoạch bị chặn").arg(number(copy, plans.value("blockedPlans"))),
            reason.isEmpty() ? title : title + " · " + reason, "critical", "Roadmap", id);
    }
    const auto failedPlan = std::find_if(planMetrics.cbegin(), planMetrics.cend(), [](const auto &item) {
        return item.toObject().value("criteriaFailed").toInt() > 0;
    });
    if (failedPlan != planMetrics.cend()) {
        const auto plan = (*failedPlan).toObject();
        add(copy("Plan criteria failed verification", "Tiêu chí kế hoạch chưa đạt kiểm chứng"),
            text(plan, "title"), "critical", "Roadmap", text(plan, "id"));
    }
    for (const auto *status : {"FAIL", "BLOCKED"}) {
        for (const auto &value : issues) {
            const auto issue = value.toObject();
            if (issue.value("status") != QLatin1String(status)) continue;
            const bool failed = issue.value("status") == "FAIL";
            add(failed ? copy("Verification failed", "Kiểm chứng thất bại")
                       : copy("Verification blocked", "Kiểm chứng bị chặn"),
                text(issue, "checkId"), failed ? "critical" : "warning", "Evidence", text(issue, "runId"));
        }
    }
    const auto capabilities = observations.value("Capabilities").value("result").toObject().value("capabilities").toArray();
    const auto unavailableCheck = std::find_if(capabilities.cbegin(), capabilities.cend(), [](const auto &item) {
        const auto capability = item.toObject();
        return capability.value("availability") == "BLOCKED" && capability.value("integration") == "native";
    });
    if (unavailableCheck != capabilities.cend()) {
        const auto capability = (*unavailableCheck).toObject();
        add(copy("Verification prerequisites missing", "Thiếu điều kiện kiểm chứng"), text(capability, "reason"),
            "warning", capability.value("kind") == "software-benchmark" ? "Benchmark" : "Quality");
    }
    if (quality.value("currentBenchmarkNeedsBaseline").toBool() && !partial)
        add(copy("Compatible benchmark baseline needed", "Cần mốc đo kiểm tương thích"),
            copy("Record comparable measurements to evaluate performance.", "Ghi các phép đo tương thích để đánh giá hiệu năng."),
            "warning", "Benchmark");
    if (checkpointSource.value("status") == "BLOCKED" || discovery.value("Status") == "BLOCKED") {
        const auto reason = discovery.isEmpty() ? text(checkpointSource, "reason") : list(discovery.value("Blockers"));
        add(copy("Checkpoint discovery blocked", "Không thể tìm checkpoint"), reason, "warning", "Continuity");
    }
    if (!candidates.isEmpty()) {
        add(candidates.size() == 1 ? copy("Unfinished checkpoint", "Checkpoint chưa hoàn tất")
                : copy("%1 unfinished checkpoints", "%1 checkpoint chưa hoàn tất").arg(copy.number(candidates.size())),
            copy("Review saved task continuity.", "Xem checkpoint công việc đã lưu."), "warning", "Continuity");
    }
    const auto verification = checkpoints.value("verification").toObject();
    if (verification.value("AcceptanceReady").toBool())
        add(copy("Checkpoint awaiting acceptance", "Checkpoint chờ nghiệm thu"), text(verification, "TaskId"),
            "warning", "Continuity");
    const auto review = std::find_if(planMetrics.cbegin(), planMetrics.cend(), [](const auto &item) {
        const auto plan = item.toObject();
        return plan.value("state") == "verified" && plan.value("criteriaTotal").toInt() > 0
            && plan.value("criteriaPassed") == plan.value("criteriaTotal");
    });
    if (review != planMetrics.cend())
        add(copy("Review technical evidence", "Rà soát bằng chứng kỹ thuật"), text((*review).toObject(), "title"),
            "warning", "Roadmap", text((*review).toObject(), "id"));
    if (quality.value("currentFailures").toInt() + quality.value("currentBlocked").toInt() > issues.size())
        openPage(attention, copy("See more verification issues →", "Xem thêm vấn đề kiểm chứng →"),
            [open](const QString &route) { open(route, {}); }, "Evidence");
    if (plans.isEmpty() || quality.isEmpty() || discovery.isEmpty() || partial) {
        note(attention, copy("Some sources are loading, unavailable, or incomplete.",
                             "Một số nguồn đang tải, không khả dụng hoặc chưa đầy đủ."));
    } else if (attention->count() == 1) {
        note(attention, copy("No open issues in the current observations.", "Không có vấn đề mở trong dữ liệu hiện tại."));
    }

    auto *columns = new ResponsivePair(layout);
    auto *development = panel(columns->left(), copy("Development progress", "Tiến độ phát triển"));
    if (!plans.isEmpty()) {
        field(development, copy("Plans in progress", "Kế hoạch đang thực hiện"), number(copy, plans.value("activePlans")));
        field(development, copy("Technically verified", "Đã kiểm chứng kỹ thuật"), number(copy, plans.value("technicallyVerifiedPlans")));
        const auto showProgress = [&](const QString &title, const QJsonObject &group) {
            const auto total = group.value("criteriaTotal").toInt();
            if (total <= 0) return;
            const int passed = group.value("criteriaPassed").toInt();
            const auto fraction = copy("%1 / %2 passed", "Đạt %1 / %2").arg(copy.number(passed), copy.number(total));
            field(development, title, fraction);
            development->addWidget(new MeasureBar({{double(passed), blue}}, total, title + " · " + fraction));
        };
        showProgress(copy("Approved plan criteria", "Tiêu chí của kế hoạch đã duyệt"), plans);
        int groups = 0;
        for (const auto &value : plans.value("roadmapProgress").toArray()) {
            const auto group = value.toObject();
            if (group.value("kind") != "roadmap" || group.value("criteriaTotal").toInt() <= 0) continue;
            showProgress(text(group, "title"), group);
            if (++groups == 2) break;
        }
    } else {
        note(development, copy("Working plan data unavailable.", "Chưa có dữ liệu kế hoạch đang làm việc."));
    }
    openPage(development, copy("Open Roadmap && Plans →", "Mở Lộ trình && Kế hoạch →"),
        [open](const QString &route) { open(route, {}); }, "Roadmap");

    auto *engineering = panel(columns->right(), copy("Engineering quality", "Chất lượng kỹ thuật"));
    field(engineering, copy("Passing test workloads · selected revision", "Phép kiểm thử đạt · revision đã chọn"),
        number(copy, quality.value("currentTestsPassed")));
    field(engineering, copy("Unresolved verification failures", "Lỗi kiểm chứng chưa xử lý"),
        number(copy, quality.value("currentFailures")));
    field(engineering, copy("Benchmark history · selected repository", "Lịch sử đo kiểm · kho mã đang chọn"),
        quality.isEmpty() ? copy("Unavailable", "Không khả dụng")
        : !quality.value("baselineAvailable").toBool() ? copy("Insufficient data", "Chưa đủ dữ liệu")
        : copy("Comparable measurements available", "Có phép đo tương thích"));
    openPage(engineering, copy("Open Reports && Evidence →", "Mở Báo cáo && Bằng chứng →"),
        [open](const QString &route) { open(route, {}); }, "Evidence");
    openPage(engineering, copy("Open Testing →", "Mở Kiểm thử →"),
        [open](const QString &route) { open(route, {}); }, "Quality");

    auto *recent = panel(layout, copy("Recent development activity", "Hoạt động phát triển gần đây"));
    if (progress.isEmpty())
        note(recent, plans.isEmpty() ? copy("Activity unavailable.", "Hoạt động không khả dụng.")
                                    : copy("No development updates recorded.", "Chưa ghi nhận cập nhật phát triển."));
    else {
        const auto event = progress.first().toObject();
        statusLine(recent, copy, text(event, "planId"), text(event, "status"));
        note(recent, text(event, "summary"));
    }
    openPage(recent, copy("Open Progress && Changelog →", "Mở Tiến độ && Nhật ký →"),
        [open](const QString &route) { open(route, {}); }, "Progress");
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

void distribution(QVBoxLayout *target, const QJsonObject &source, const Copy &copy)
{
    const auto data = read(source).toObject();
    if (!data.value("tasks").isArray()) {
        unavailable(target, copy, source);
        return;
    }

    const auto tasks = data.value("tasks").toArray();
    if (tasks.isEmpty()) {
        note(target, copy("No staged tasks.", "Chưa có nhiệm vụ trong bản đã ghim."));
        return;
    }

    const std::array<QString, 7> states {
        "accepted", "ready", "in-review", "blocked", "completion-unverified", "continuity", "cancelled"
    };
    const std::array<QColor, 7> colors {green, blue, blue.lighter(133), red, amber, QColor("#9068c5"), slate};
    std::array<int, 7> counts {};
    for (const auto &item : tasks) {
        const auto task = item.toObject();
        const auto state = text(task, "state");
        if (task.value("accepted").toBool()) {
            ++counts[0];
        } else {
            const auto position = std::find(states.cbegin() + 1, states.cend(), state);
            if (position != states.cend())
                ++counts[std::distance(states.cbegin(), position)];
        }
    }
    QList<Bar> segments;
    QStringList descriptions;
    int classified = 0;
    for (size_t i = 0; i < counts.size(); ++i) {
        if (!counts[i])
            continue;
        classified += counts[i];
        descriptions.append(copy("%1 · %2", "%1 · %2").arg(statusText(copy, states[i]), copy.number(counts[i])));
        segments.append({double(counts[i]), colors[i]});
    }
    if (classified < tasks.size()) {
        descriptions.append(copy("Other · %1", "Khác · %1").arg(copy.number(tasks.size() - classified)));
        segments.append({double(tasks.size() - classified), slate.darker(150)});
    }
    const auto summary = descriptions.join(QStringLiteral("     "));
    target->addWidget(new MeasureBar(segments, tasks.size(), summary, 13));
    note(target, summary);
    const auto acceptance = copy("%1 of %2 staged tasks accepted", "%1/%2 nhiệm vụ đã được nghiệm thu")
        .arg(copy.number(counts[0]), copy.number(tasks.size()));
    note(target, acceptance);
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

void briefBenchmark(QVBoxLayout *layout, const QJsonObject &source, const Copy &copy, const Navigate &navigate)
{
    const auto domains = read(source).toObject().value("domains").toObject();
    const auto software = domains.value("softwarePerformance").toObject();
    const auto agent = domains.value("agentBenchmark").toObject();
    const auto samples = benchmarkSamples(software);
    const auto softwareStatus = text(software, "measurementStatus");
    if (software.isEmpty() && agent.isEmpty()) {
        unavailable(layout, copy, source);
    } else {
        if (!samples.isEmpty()) {
            badge(layout, copy, softwareStatus);
            note(layout, copy("Component search · median batch latency", "Tìm linh kiện · độ trễ trung vị mỗi lô"));
            showComparison(layout, samples.first(), copy);
            const auto provenance = software.value("provenance").toObject();
            revisionNote(layout, {
                {copy("Software baseline", "Revision cơ sở phần mềm"),
                    text(provenance.value("baseline").toObject(), "revision")},
                {copy("Software candidate", "Revision ứng viên phần mềm"),
                    text(provenance.value("candidate").toObject(), "revision")}
            });
        } else {
            statusLine(layout, copy, copy("Software performance", "Hiệu năng phần mềm"),
                softwareStatus.isEmpty() ? text(software, "status") : softwareStatus);
            note(layout, text(software, "reason"));
        }
        if (!agent.isEmpty()) {
            const auto mode = text(agent, "mode");
            statusLine(layout, copy, copy("Agent benchmark", "Đo kiểm agent"), mode.isEmpty() ? text(agent, "status") : mode);
            if (agent.value("observedNativeCalls").isDouble())
                note(layout, copy("%1 native calls observed", "Quan sát được %1 lượt gọi native")
                    .arg(number(copy, agent.value("observedNativeCalls"))));
        }
    }
    openPage(layout, copy("Open benchmarks →", "Mở đo kiểm →"), navigate, "Benchmark");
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

void overview(QVBoxLayout *layout, const QHash<QString, QJsonObject> &responses,
              const Copy &copy, const Navigate &navigate, const Details &details)
{
    const auto response = responses.value("Overview");
    const auto validation = section(response, "Validation");
    const auto stats = read(validation).toObject();
    auto *band = new QWidget;
    auto *bandLayout = new QHBoxLayout(band);
    bandLayout->setContentsMargins(0, 0, 0, 0);
    bandLayout->setSpacing(12);
    const std::array<const char *, 3> keys {"recordCount", "taskCount", "readyCount"};
    const std::array<QString, 3> captions {copy("Managed records", "Hồ sơ quản lý"),
        copy("Tracked tasks", "Nhiệm vụ theo dõi"), copy("Ready tasks", "Nhiệm vụ sẵn sàng")};
    const std::array<QColor, 3> metricAccents {slate, blue, green};
    for (size_t i = 0; i < keys.size(); ++i) {
        auto *card = new QFrame;
        card->setObjectName("panel");
        auto *tile = new QHBoxLayout(card);
        tile->setContentsMargins(16, 10, 16, 10);
        tile->setSpacing(11);
        auto *accent = new QFrame;
        accent->setFixedSize(3, 30);
        accent->setStyleSheet("background: " + metricAccents[i].name() + "; border-radius: 1px;");
        tile->addWidget(accent, 0, Qt::AlignVCenter);
        auto *content = new QVBoxLayout;
        content->setSpacing(2);
        content->addWidget(label(captions[i], "statLabel"));
        content->addWidget(label(number(copy, stats.value(keys[i])), "metric"));
        tile->addLayout(content, 1);
        bandLayout->addWidget(card, 1);
    }
    layout->addWidget(band);

    if (stats.isEmpty() && !validation.isEmpty())
        unavailable(layout, copy, validation);

    auto *primary = new ResponsivePair(layout);
    auto *tasks = panel(primary->left(), copy("Task distribution", "Phân bố nhiệm vụ"));
    distribution(tasks, section(response, "Execution"), copy);
    openPage(tasks, copy("Open tasks →", "Mở nhiệm vụ →"), navigate, "Tasks");

    const auto roadmapResponse = responses.value("Roadmap");
    const auto milestoneSource = section(roadmapResponse, "Milestones");
    const auto milestones = read(milestoneSource);
    if (!milestoneSource.isEmpty()) {
        divider(tasks);
        if (milestones.isArray()) {
            note(tasks, copy("Staged milestones · %1", "Mốc trong bản đã ghim · %1")
                .arg(copy.number(milestones.toArray().size())));
            for (const auto &item : milestones.toArray()) {
                const auto entry = item.toObject();
                const auto accepted = entry.value("acceptedCount");
                const auto linked = entry.value("tasks").toArray().size();
                if (!accepted.isDouble() || linked == 0)
                    continue;
                const auto record = entry.value("milestone").toObject().value("record").toObject();
                const auto summary = copy("%1 of %2 linked tasks accepted", "%1/%2 nhiệm vụ liên kết đã nghiệm thu")
                    .arg(number(copy, accepted), copy.number(linked));
                field(tasks, text(record, "title"), summary);
                tasks->addWidget(new MeasureBar({{accepted.toDouble(), green}}, linked, summary));
                break;
            }
        } else
            unavailable(tasks, copy, milestoneSource);
        openPage(tasks, copy("Open roadmap →", "Mở lộ trình →"), navigate, "Roadmap");
    }

    auto *checks = panel(primary->right(), copy("Checks and acceptance", "Kiểm tra và nghiệm thu"));
    const auto reportSource = section(response, "Quality verdict");
    const auto report = read(reportSource).toObject();
    if (report.isEmpty())
        unavailable(checks, copy, reportSource);
    else {
        verdict(checks, report, copy);
        revisionNote(checks, {{copy("Quality candidate", "Revision ứng viên kiểm tra"), text(report, "candidate")}});
    }
    note(checks, copy("Quality history unavailable in the selected source.", "Nguồn đã chọn chưa có lịch sử chất lượng."));
    openPage(checks, copy("Open quality checks →", "Mở kiểm tra chất lượng →"), navigate, "Quality");

    auto *benchmark = panel(layout, copy("Benchmark snapshot", "Kết quả đo kiểm"));
    briefBenchmark(benchmark, section(responses.value("Evidence"), "Evidence report"), copy, navigate);

    const auto tracked = read(section(response, "Execution")).toObject().value("tasks");
    if (tracked.isArray()) {
        QList<QJsonObject> blocked;
        for (const auto &item : tracked.toArray()) {
            const auto task = item.toObject();
            if (task.value("state") == "blocked" && !task.value("blockers").toArray().isEmpty())
                blocked.append(task);
        }
        auto *blockers = panel(layout, copy("Outstanding blockers", "Vướng mắc đang chờ xử lý"));
        note(blockers, copy("%1 tasks with recorded blockers", "%1 nhiệm vụ có vướng mắc được ghi")
            .arg(copy.number(blocked.size())));
        for (qsizetype index = 0; index < qMin<qsizetype>(3, blocked.size()); ++index) {
            const auto task = blocked.at(index);
            field(blockers, text(task, "id"), task.value("blockers").toArray().first().toString());
        }
        if (!blocked.isEmpty())
            openPage(blockers, copy("Inspect task blockers →", "Xem vướng mắc trong nhiệm vụ →"), navigate, "Tasks");
    }

    const auto project = read(section(response, "Project")).toObject();
    const auto legacy = project.value("legacyReference").toObject();
    if (!legacy.isEmpty()) {
        auto *progress = panel(layout, copy("Project reference", "Tài liệu dự án"));
        openDetails(progress, copy("Read recorded project state →", "Đọc trạng thái dự án đã ghi →"),
            details, "Document", text(legacy, "id"));
    }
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
                if (!identity.isEmpty())
                    details("Continuity", identity);
            });
        verify->setObjectName("verifyCheckpointCandidate");
        verify->setEnabled(selection->currentIndex() >= 0);
        QObject::connect(selection, &QComboBox::currentIndexChanged, verify, [verify](int index) {
            verify->setEnabled(index >= 0);
        });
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
        overview(layout, responses, copy, navigate, details);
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

QWidget *makeDevelopmentOverview(const QHash<QString, QJsonObject> &observations, bool vietnamese, const Details &open)
{
    auto *page = new QWidget;
    page->setAccessibleName(Copy{vietnamese}("Development Overview", "Tổng quan phát triển"));
    auto *layout = stack(page, 12);
    layout->setContentsMargins(14, 12, 14, 12);
    developmentOverview(layout, observations, Copy{vietnamese}, open);
    layout->addStretch();
    return page;
}

QWidget *makeDashboardHistory(bool vietnamese, const Navigate &navigate)
{
    const Copy copy{vietnamese};
    auto *page = new QWidget;
    auto *layout = stack(page, 12);
    layout->setContentsMargins(14, 12, 14, 12);
    auto *history = panel(layout, copy("Historical records", "Hồ sơ lịch sử"));
    note(history, copy("Browse read-only tasks and archived project documents from the pinned commit.",
                       "Xem nhiệm vụ và tài liệu dự án lưu trữ từ commit đã ghim ở chế độ chỉ đọc."));
    openPage(history, copy("Open Historical Tasks →", "Mở Nhiệm vụ lịch sử →"), navigate, "Tasks");
    openPage(history, copy("Open Archive →", "Mở Lưu trữ →"), navigate, "Archive");
    layout->addStretch();
    return page;
}
