#include "dashboard_pages.h"
#include "dashboard_typography.h"
#include "dashboard_icons.h"
#include "dashboard_overview.h"

#include <QApplication>
#include <QBoxLayout>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTimeZone>
#include <QMenu>
#include <QPointer>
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

QString list(const QJsonValue &value, const QString &separator = QStringLiteral(", "))
{
    QStringList items;
    for (const auto &item : value.toArray()) {
        if (item.isString())
            items.append(item.toString());
    }
    return items.join(separator);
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
    if (value == "NOT_CONFIGURED")
        return copy("Not configured", "Chưa cấu hình");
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

void statusLine(QVBoxLayout *layout, const Copy &copy, const QString &title, const QString &state,
                const QString &caption = {}, const char *titleRole = nullptr)
{
    auto *widget = new QWidget;
    auto *row = new QHBoxLayout(widget);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    row->addWidget(label(title, titleRole), 1);
    if (!state.isEmpty()) {
        auto *value = label(caption.isEmpty() ? statusText(copy, state) : caption, "badge");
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

        split_ = new QSplitter(Qt::Horizontal);
        split_->setObjectName("checkpointSplitter");
        split_->setChildrenCollapsible(false);
        split_->setHandleWidth(9);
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
        field(layout, copy("Recorded source revision", "Revision nguồn đã ghi"), text(check, "sourceRevision"));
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

class EvidenceRows final : public QStyledItemDelegate {
public:
    enum Role { Identity = Qt::UserRole, Title, Context, Verdict, When };
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return {0, (index.data(When).toString().isEmpty() ? 2 : 3) * option.fontMetrics.height() + 18};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto cell = option;
        initStyleOption(&cell, index);
        const auto icon = std::exchange(cell.icon, QIcon{});
        cell.text.clear();
        cell.showDecorationSelected = true;
        const auto *style = cell.widget ? cell.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, cell.widget);

        painter->save();
        painter->setClipRect(cell.rect);
        const auto area = cell.rect.adjusted(11, 0, -11, 0);
        const int line = cell.fontMetrics.height();
        const auto when = index.data(When).toString();
        const int top = area.center().y() - (when.isEmpty() ? 2 : 3) * line / 2;
        const QRect glyph(area.left(), area.center().y() - 8, 16, 16);
        const auto foreground = cell.palette.color(QPalette::Text);
        icon.paint(painter, glyph);

        const auto verdict = index.data(Verdict).toString();
        const int pillWidth = qMin(area.width() / 3, cell.fontMetrics.horizontalAdvance(verdict) + 14);
        const int right = verdict.isEmpty() ? area.right() : area.right() - pillWidth - 8;
        const int left = glyph.right() + 10;
        const int width = qMax(0, right - left + 1);
        auto titleFont = cell.font;
        titleFont.setWeight(QFont::DemiBold);
        painter->setFont(titleFont);
        painter->setPen(foreground);
        painter->drawText(QRect(left, top, width, line), Qt::AlignVCenter,
            QFontMetrics(titleFont).elidedText(index.data(Title).toString(), Qt::ElideRight, width));
        auto secondary = foreground;
        secondary.setAlpha(185);
        painter->setFont(cell.font);
        painter->setPen(secondary);
        painter->drawText(QRect(left, top + line, width, line), Qt::AlignVCenter,
            cell.fontMetrics.elidedText(index.data(Context).toString(), Qt::ElideRight, width));
        if (!when.isEmpty())
            painter->drawText(QRect(left, top + 2 * line, qMax(0, area.right() - left), line), Qt::AlignVCenter,
                cell.fontMetrics.elidedText(when, Qt::ElideRight, qMax(0, area.right() - left)));
        if (!verdict.isEmpty() && pillWidth > 12) {
            const QRect pill(area.right() - pillWidth + 1, area.center().y() - (line + 4) / 2, pillWidth, line + 4);
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(cell.palette.brush(QPalette::AlternateBase));
            painter->drawRoundedRect(pill, 5, 5);
            painter->setPen(foreground);
            painter->drawText(pill, Qt::AlignCenter, cell.fontMetrics.elidedText(verdict, Qt::ElideRight, pillWidth - 8));
        }
        painter->restore();
    }
};

class EvidenceSplit final : public QSplitter {
public:
    using QSplitter::QSplitter;

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QSplitter::resizeEvent(event);
        const auto direction = event->size().width() < 580 ? Qt::Vertical : Qt::Horizontal;
        if (initialized_ && orientation() == direction) return;
        initialized_ = true;
        setOrientation(direction);
        const bool stacked = direction == Qt::Vertical;
        setMinimumHeight(stacked ? 500 : 330);
        setStretchFactor(0, stacked ? 0 : 1);
        setStretchFactor(1, 1);
        const int span = stacked ? qMax(height(), minimumHeight()) : width();
        const int listSize = stacked ? qMin(230, span * 2 / 5) : span * 2 / 5;
        setSizes({listSize, span - listSize});
    }

private:
    bool initialized_ = false;
};

struct EvidenceRow {
    QJsonObject entry, observation;
    bool bound;
};

using EvidenceProgress = std::function<void(const QString &, const QString &)>;

void evidenceList(QVBoxLayout *layout, QList<EvidenceRow> rows, bool comparison, const Copy &copy,
                  const Details &details = {}, const EvidenceProgress &openProgress = {})
{
    const auto applicability = [copy](const EvidenceRow &row, bool compact = false) {
        const auto &item = row.observation;
        if (row.bound) return text(item, "applicability");
        if (item.value("applicable") == true)
            return compact ? copy("Current basis", "Khớp cơ sở")
                           : copy("Matches the current criterion basis", "Khớp cơ sở tiêu chí hiện tại");
        if (text(item, "basisStatus") == "stale")
            return compact ? copy("Historical", "Lịch sử")
                           : copy("Historical · basis changed", "Lịch sử · cơ sở đã đổi");
        return compact ? copy("Unverified", "Chưa xác minh")
                       : copy("Current applicability unverified", "Chưa xác minh hiệu lực hiện tại");
    };

    const auto title = comparison ? copy("Bound checks", "Kiểm tra liên kết") : copy("Criterion observations", "Quan sát tiêu chí");
    if (rows.isEmpty()) {
        auto *empty = panel(layout, title);
        note(empty, copy("No evidence entries available.", "Chưa có mục bằng chứng khả dụng."));
        return;
    }
    auto *split = new EvidenceSplit(Qt::Horizontal);
    split->setObjectName(comparison ? "qualityComparisonSplit" : "qualityEvidenceSplit");
    split->setChildrenCollapsible(false);
    split->setHandleWidth(10);
    auto *master = new QFrame;
    master->setObjectName("panel");
    auto *listBody = stack(master, 8);
    listBody->setContentsMargins(13, 12, 13, 11);
    const auto count = copy.number(rows.size());
    statusLine(listBody, copy, title, count, count, "panelTitle");
    auto *listView = new QListWidget;
    listView->setObjectName(comparison ? "qualityComparisonList" : "qualityEvidenceList");
    listView->setAccessibleName(title);
    listView->setFrameShape(QFrame::NoFrame);
    listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    listView->setUniformItemSizes(true);
    listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    listView->setItemDelegate(new EvidenceRows(listView));
    listView->setMinimumHeight(128);
    listBody->addWidget(listView, 1);
    split->addWidget(master);

    auto *reader = new QFrame;
    reader->setObjectName("panel");
    auto *readerBody = stack(reader);
    readerBody->setContentsMargins(3, 3, 3, 3);
    auto *detail = new QScrollArea;
    detail->setObjectName("qualityEvidenceDetail");
    detail->setWidgetResizable(true);
    detail->setFrameShape(QFrame::NoFrame);
    detail->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    readerBody->addWidget(detail);
    split->addWidget(reader);
    layout->addWidget(split, 1);

    const auto context = [copy](const EvidenceRow &row) {
        return row.bound ? copy("Bound check", "Kiểm tra liên kết") : text(row.entry, "planId");
    };
    const auto evidenceIcon = dashboardMenuIcon(DashboardGlyph::Evidence, *listView);
    for (const auto &row : rows) {
        const auto &item = row.observation;
        const auto id = text(item, row.bound ? "id" : "criterionId");
        const auto result = text(item, row.bound ? "originalVerdict" : "result");
        const auto description = QStringList{context(row), applicability(row, true)}.join("  ·  ");
        const auto revision = text(row.entry, "planRevision");
        const auto revisionText = row.entry.value("planRevision").isDouble()
            ? copy("Revision %1", "Phiên bản %1").arg(copy.number(row.entry.value("planRevision").toInt())) : revision;
        const auto recorded = text(row.entry, "recordedAt");
        QStringList timing;
        if (!revisionText.isEmpty()) timing.append(revisionText);
        if (!recorded.isEmpty()) timing.append(recorded);
        const auto stamp = timing.join(" · ");
        const auto accessible = QStringList{id, result, context(row), applicability(row), stamp}.join(" · ");
        auto *line = new QListWidgetItem(evidenceIcon, accessible, listView);
        line->setData(EvidenceRows::Title, id);
        line->setData(EvidenceRows::Context, description);
        line->setData(EvidenceRows::Verdict, result);
        line->setData(EvidenceRows::When, stamp);
        const auto progressId = text(row.entry, "progressId");
        const QJsonArray identity = row.bound
            ? QJsonArray{true, row.entry.value("baseline"), row.entry.value("candidate"), id}
            : progressId.isEmpty() ? QJsonArray{false, row.entry.value("planId"), row.entry.value("planRevision"), recorded, id}
                                   : QJsonArray{false, row.entry.value("planId"), progressId, id};
        line->setData(EvidenceRows::Identity, QJsonDocument(identity).toJson(QJsonDocument::Compact));
        line->setData(Qt::AccessibleTextRole, accessible);
        line->setToolTip("<qt>" + accessible.toHtmlEscaped() + "</qt>");
    }

    const auto render = [detail, applicability, context, copy, details, openProgress, rows = std::move(rows)](int index) {
        auto *surface = new QWidget;
        surface->setObjectName("qualityEvidenceSurface");
        auto *body = stack(surface, 10);
        body->setContentsMargins(15, 13, 15, 14);
        if (index >= 0 && index < rows.size()) {
            const auto &row = rows.at(index);
            const auto &item = row.observation;
            note(body, row.bound ? context(row) : copy("Criterion observation", "Quan sát tiêu chí"));
            statusLine(body, copy, text(item, row.bound ? "id" : "criterionId"),
                text(item, row.bound ? "originalVerdict" : "result"), {}, "panelTitle");
            if (!row.bound) note(body, context(row));

            const auto scope = applicability(row);
            const auto reason = text(item, "basisReason");
            if (!scope.isEmpty() || !reason.isEmpty()) {
                auto *callout = new QFrame;
                callout->setObjectName("qualityEvidenceApplicability");
                auto *fields = stack(callout, 3);
                fields->setContentsMargins(10, 8, 10, 8);
                field(fields, copy("Applicability", "Phạm vi áp dụng"), scope);
                note(fields, reason);
                body->addWidget(callout);
            }
            note(body, text(item, "reason"));
            if (row.bound) {
                field(body, copy("Criteria", "Tiêu chí"), list(item.value("criterionIds")));
                statusLine(body, copy, copy("Review status", "Trạng thái rà soát"), text(item, "reviewStatus"));
                if (item.value("required").isBool())
                    note(body, item.value("required").toBool() ? copy("Required", "Bắt buộc") : copy("Unchanged obligation", "Nghĩa vụ không đổi"));
                note(body, text(item, "selectionReason"));
            } else {
                field(body, copy("Recorded plan revision", "Phiên bản kế hoạch khi ghi"),
                    row.entry.value("planRevision").isDouble() ? copy.number(row.entry.value("planRevision").toInt()) : QString{});
                field(body, copy("Recorded at (UTC)", "Ngày ghi (UTC)"), text(row.entry, "recordedAt"));
                note(body, text(item, "observation"));
                const auto planId = text(row.entry, "planId");
                if (!planId.isEmpty() && (details || openProgress)) {
                    const auto progressId = text(row.entry, "progressId");
                    auto *links = new DashboardControlRow;
                    const auto addLink = [links](const QString &caption, DashboardGlyph glyph, const auto &open) {
                        auto *button = new QPushButton(caption);
                        button->setObjectName("textAction");
                        button->setIcon(dashboardMenuIcon(glyph, *button));
                        QObject::connect(button, &QPushButton::clicked, button, open);
                        links->addWidget(button);
                    };
                    if (openProgress)
                        addLink(copy("Progress && Changelog", "Tiến độ và nhật ký"), DashboardGlyph::Progress,
                            [openProgress, planId, progressId] { openProgress(planId, progressId); });
                    if (details)
                        addLink(copy("Roadmap && Plans", "Lộ trình và kế hoạch"), DashboardGlyph::Calendar,
                            [details, planId] { details("Roadmap", planId); });
                    body->addLayout(links);
                }
            }

            auto *technical = new QWidget(surface);
            auto *fields = stack(technical, 8);
            if (row.bound) {
                field(fields, copy("Provenance", "Nguồn gốc"), text(item, "provenance"));
                field(fields, copy("Recorded source revision", "Revision nguồn đã ghi"), text(item, "sourceRevision"));
            } else {
                field(fields, copy("Artifact", "Hiện vật"), text(item, "artifact"));
                field(fields, "SHA-256", text(item, "sha256"));
                const auto provenance = item.value("provenance").toObject();
                field(fields, copy("Reported revision", "Revision đã báo cáo"), text(provenance, "reportedRevision"));
                field(fields, copy("Artifact availability", "Khả dụng của hiện vật"), text(provenance, "artifactAvailability"));
            }
            technical->hide();
            if (fields->count()) {
                divider(body);
                auto *toggle = new QToolButton;
                toggle->setObjectName("qualityEvidenceTechnical");
                toggle->setText(copy("Technical metadata", "Thông tin kỹ thuật"));
                toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                toggle->setCheckable(true);
                setDashboardDisclosureIcon(toggle, false);
                body->addWidget(toggle, 0, Qt::AlignLeft);
                body->addWidget(technical);
                QObject::connect(toggle, &QToolButton::toggled, technical, [technical, toggle](bool expanded) {
                    technical->setVisible(expanded);
                    setDashboardDisclosureIcon(toggle, expanded);
                });
            }
        }
        body->addStretch();
        detail->setWidget(surface);
        detail->verticalScrollBar()->setValue(0);
    };
    QObject::connect(listView, &QListWidget::currentRowChanged, detail, render);
    listView->setCurrentRow(0);
}

void evidence(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Navigate &navigate,
              const Details &details, const EvidenceProgress &openProgress)
{
    const auto working = section(response, "Working plans");
    const auto ledger = read(working).toObject();
    const auto source = section(response, "Evidence report");
    const auto report = read(source).toObject();
    const bool unconfigured = text(source, "availability") == "not-configured";

    auto *toolbar = new DashboardControlRow;
    auto *selector = new DashboardComboBox;
    selector->setObjectName("qualityEvidenceSourceSelector");
    selector->setAccessibleName(copy("Evidence source", "Nguồn bằng chứng"));
    selector->addItem(copy("Recorded criterion evidence", "Bằng chứng tiêu chí đã ghi"), "criteria");
    selector->addItem(unconfigured ? copy("Quality comparison · Not configured", "So sánh chất lượng · Chưa cấu hình")
                                   : copy("Quality comparison", "So sánh chất lượng"), "comparison");
    toolbar->addWidget(selector);
    toolbar->addStretch();
    layout->addLayout(toolbar);

    auto *recordedPage = new QWidget;
    auto *comparisonPage = new QWidget;
    layout->addWidget(recordedPage, 1);
    layout->addWidget(comparisonPage, 1);
    comparisonPage->hide();
    QObject::connect(selector, &QComboBox::currentIndexChanged, comparisonPage,
        [recordedPage, comparisonPage](int index) {
            recordedPage->setVisible(index == 0);
            comparisonPage->setVisible(index == 1);
        });

    auto *recorded = stack(recordedPage, 14);
    auto *scope = panel(recorded);
    const auto workingStatus = text(working, "status");
    const bool hasObservations = workingStatus == "PASS";
    const bool partial = ledger.value("progressTruncated").toBool();
    statusLine(scope, copy, copy("Evidence coverage", "Phạm vi bằng chứng"),
        hasObservations ? (partial ? QStringLiteral("PREVIEW") : QStringLiteral("AVAILABLE"))
                        : (workingStatus.isEmpty() ? QStringLiteral("UNAVAILABLE") : workingStatus),
        partial ? copy("Partial coverage", "Phạm vi một phần") : QString{}, "panelTitle");
    note(scope, copy("Source · Development ledger", "Nguồn · Sổ quản lý phát triển"));
    if (hasObservations)
        note(scope, copy("Up to 6 recent progress records and 8 observations per record.",
                         "Tối đa 6 bản ghi tiến độ gần đây và 8 quan sát mỗi bản ghi."));
    else if (!text(working, "reason").isEmpty()) note(scope, text(working, "reason"));
    QList<EvidenceRow> criteria;
    for (const auto &event : ledger.value("progress").toArray()) {
        const auto entry = event.toObject();
        for (const auto &observation : entry.value("evidence").toArray())
            criteria.append({entry, observation.toObject(), false});
    }
    const bool hasCriteria = !criteria.isEmpty();
    evidenceList(recorded, std::move(criteria), false, copy, details, openProgress);
    if (!hasCriteria) recorded->addStretch();

    layout = stack(comparisonPage, 14);
    auto *summary = panel(layout);
    const auto reportStatus = text(source, "status");
    statusLine(summary, copy, copy("Quality comparison report", "Báo cáo so sánh chất lượng"),
        unconfigured ? QStringLiteral("NOT_CONFIGURED") : !report.isEmpty() ? QStringLiteral("AVAILABLE")
            : reportStatus.isEmpty() ? QStringLiteral("UNAVAILABLE") : reportStatus,
        {}, "panelTitle");
    note(summary, copy("Source · Evidence profile", "Nguồn · Hồ sơ bằng chứng"));
    if (unconfigured) {
        note(summary, copy("Provide an evidence profile with an exact quality baseline revision.",
                           "Chọn hồ sơ bằng chứng có revision cơ sở chất lượng chính xác."));
        openPage(summary, copy("Open evidence profile settings", "Mở cài đặt hồ sơ bằng chứng"), navigate, "Settings");
    } else if (report.isEmpty()) {
        const auto reason = text(source, "reason");
        note(summary, reason.isEmpty() ? copy("No quality comparison report available.", "Chưa có báo cáo so sánh chất lượng.") : reason);
    } else {
        const auto repository = text(report, "repository");
        if (!repository.isEmpty()) field(summary, copy("Repository", "Kho mã"), repository);
        verdict(summary, report, copy);
        field(summary, copy("Baseline revision", "Revision cơ sở"), text(report, "baseline"));
        field(summary, copy("Candidate revision", "Revision ứng viên"), text(report, "candidate"));
    }
    if (report.isEmpty()) {
        layout->addStretch();
        return;
    }
    QList<EvidenceRow> checks;
    const QJsonObject pair{{"baseline", report.value("baseline")}, {"candidate", report.value("candidate")}};
    for (const auto &check : report.value("checks").toArray())
        checks.append({pair, check.toObject(), true});
    const bool hasChecks = !checks.isEmpty();
    evidenceList(layout, std::move(checks), true, copy);
    if (!hasChecks) layout->addStretch();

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

}

} // namespace

QWidget *makeDashboardPage(
    const QString &key,
    const QHash<QString, QJsonObject> &responses,
    bool vietnamese,
    const std::function<void(const QString &query)> &navigate,
    const std::function<void(const QString &query, const QString &record)> &details,
    const std::function<void(const QString &plan, const QString &progress)> &openEvidenceProgress)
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
        continuityFixture(layout, response, copy);
    else if (key == "Quality")
        quality(layout, response, copy, navigate);
    else if (key == "Benchmark")
        benchmark(layout, response, copy, navigate);
    else if (key == "Evidence")
        evidence(layout, response, copy, navigate, details, openEvidenceProgress);
    if (key != "Evidence") layout->addStretch();
    return page;
}

void restoreQualityEvidenceSelection(const QWidget *previous, QWidget *content)
{
    const auto *oldSource = previous->findChild<QComboBox *>("qualityEvidenceSourceSelector");
    auto *newSource = content->findChild<QComboBox *>("qualityEvidenceSourceSelector");
    if (oldSource && newSource)
        newSource->setCurrentIndex(qMax(0, newSource->findData(oldSource->currentData())));
    for (const auto *name : {"qualityEvidenceList", "qualityComparisonList"}) {
        const auto *oldList = previous->findChild<QListWidget *>(name);
        auto *newList = content->findChild<QListWidget *>(name);
        if (!oldList || !oldList->currentItem() || !newList) continue;
        const auto identity = oldList->currentItem()->data(EvidenceRows::Identity);
        for (int row = 0; row < newList->count(); ++row) {
            if (newList->item(row)->data(EvidenceRows::Identity) != identity) continue;
            newList->setCurrentRow(row);
            const int position = oldList->verticalScrollBar()->value();
            QTimer::singleShot(0, newList, [newList, position] {
                auto *scroll = newList->verticalScrollBar();
                scroll->setValue(position);
                const auto *item = newList->currentItem();
                if (item && !newList->viewport()->rect().intersects(newList->visualItemRect(item)))
                    newList->scrollToItem(item);
            });
            break;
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
