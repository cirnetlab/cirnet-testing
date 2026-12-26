#include "page_controls.h"

using namespace PageUi;
namespace PageUi {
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

}
