#include "page_controls.h"

using namespace PageUi;
namespace {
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

}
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
        evidence(layout, response, copy, navigate, openEvidenceProgress);
    if (key != "Evidence") layout->addStretch();
    return page;
}
