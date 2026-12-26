#include "activity_values.h"
void DashboardActivity::buildReportViewer()
{
    auto *viewer = new QWidget;
    viewer->setObjectName("activityReportViewer");
    auto *layout = new QVBoxLayout(viewer);
    layout->setContentsMargins(14, 12, 14, 12);
    auto *header = new DashboardControlRow;
    reportBack_ = new QPushButton;
    reportBack_->setObjectName("activityBackToReports");
    reportCopy_ = new QPushButton;
    reportExport_ = new QPushButton;
    reportExport_->setIcon(dashboardMenuIcon(DashboardGlyph::Save, *reportExport_));
    connect(reportExport_, &QPushButton::clicked, this, [this] { exportSelection(reportExport_); });
    header->addWidget(reportBack_);
    header->addStretch();
    header->addWidget(reportCopy_);
    header->addWidget(reportExport_);
    layout->addLayout(header);
    reportTitle_ = new QLabel;
    reportTitle_->setObjectName("activityReportTitle");
    reportTitle_->setTextFormat(Qt::PlainText);
    reportTitle_->setWordWrap(true);
    reportMeta_ = new QLabel;
    reportMeta_->setObjectName("meta");
    reportMeta_->setTextFormat(Qt::PlainText);
    reportMeta_->setWordWrap(true);
    layout->addWidget(reportTitle_);
    layout->addWidget(reportMeta_);
    reportTabs_ = new QTabWidget;
    reportTabs_->setObjectName("activityReportSections");
    reportTabs_->setUsesScrollButtons(true);
    for (int i = 0; i < 4; ++i) {
        auto *section = new QWidget;
        auto *body = new QVBoxLayout(section);
        body->setContentsMargins(8, 8, 8, 8);
        if (i == 1) {
            auto *controls = new DashboardControlRow;
            baseline_ = new DashboardComboBox;
            baseline_->setObjectName("activityBaseline");
            baseline_->setMaximumWidth(275);
            baselineRefresh_ = new QPushButton;
            baselineRefresh_->setObjectName("activityFindBaselines");
            compare_ = new QPushButton;
            compare_->setObjectName("activityCompare");
            controls->addWidget(baselineRefresh_);
            controls->addWidget(baseline_, 1);
            controls->addWidget(compare_);
            body->addLayout(controls);
            baselineStatus_ = new QLabel;
            baselineStatus_->setObjectName("activityBaselineStatus");
            baselineStatus_->setTextFormat(Qt::PlainText);
            baselineStatus_->setWordWrap(true);
            body->addWidget(baselineStatus_);
            connect(baselineRefresh_, &QPushButton::clicked, this, &DashboardActivity::findBaselines);
            connect(baseline_, &QComboBox::currentIndexChanged, this, [this] {
                if (!comparison_.isEmpty()) {
                    comparison_ = {};
                    baselineStatus_->setText(text("Baseline changed. Compare again.", "Mốc cơ sở đã đổi. Hãy so sánh lại."));
                    renderReport();
                }
                updateActions();
            });
            connect(compare_, &QPushButton::clicked, this, [this] { command("Compare"); });
        }
        auto *reader = new QTextBrowser;
        reader->setOpenLinks(false);
        reader->setOpenExternalLinks(false);
        reader->setReadOnly(true);
        body->addWidget(reader, 1);
        reportSections_.append(reader);
        reportTabs_->addTab(section, QString{});
    }
    detail_ = new DashboardCodeView;
    detail_->setObjectName("activityDetail");
    detail_->setReadOnly(true);
    detail_->setTabChangesFocus(true);
    reportTabs_->addTab(detail_, QString{});
    layout->addWidget(reportTabs_, 1);
    pages_->addWidget(viewer);
    connect(reportBack_, &QPushButton::clicked, this, [this] {
        pages_->setCurrentIndex(0);
        table_->setFocus(Qt::BacktabFocusReason);
    });
    connect(reportCopy_, &QPushButton::clicked, this, [this] {
        const auto id = displayedReport_.value("runId").toString();
        if (!id.isEmpty()) QApplication::clipboard()->setText(id);
    });
}

QString DashboardActivity::runType(const QString &kind) const
{
    if (kind == "test") return text("Testing", "Kiểm thử");
    if (kind == "analysis") return text("Analysis", "Phân tích");
    if (kind == "software-benchmark") return text("Benchmark", "Đo kiểm");
    return kind;
}

void DashboardActivity::renderReport()
{
    if (!reportTabs_ || displayedReport_.isEmpty()) return;
    const auto &row = displayedReport_;
    const auto &details = reportDetails_;
    const auto runId = row.value("runId").toString();
    const auto value = [&](const char *key) {
        return details.contains(key) ? summaryValue(details, key) : summaryValue(row, key);
    };
    const auto stamp = [](const QString &date) {
        const auto time = activityTime(date);
        return time.isValid() ? time.toUTC().toString("yyyy-MM-dd HH:mm:ss 'UTC'") : date;
    };
    const auto field = [](const QString &label, const QString &value) {
        return value.isEmpty() ? QString{} : QStringLiteral("<p><b>%1</b><br>%2</p>")
            .arg(label.toHtmlEscaped(), value.toHtmlEscaped().replace("\n", "<br>"));
    };
    const auto jsonField = [](const QJsonValue &value) {
        if (value.isObject()) return pretty(value.toObject());
        if (value.isArray()) return QString::fromUtf8(QJsonDocument(value.toArray()).toJson());
        return QString{};
    };
    const auto group = [&](const QString &label, const QString &body) {
        return body.isEmpty() ? QString{} : QStringLiteral("<h3>%1</h3>%2").arg(label.toHtmlEscaped(), body);
    };
    const auto set = [this](int section, const QString &html, const QString &fallback) {
        auto *reader = reportSections_.at(section);
        const int scroll = reader->verticalScrollBar()->value();
        if (html.isEmpty()) reader->setPlainText(fallback);
        else reader->setHtml(html);
        reader->verticalScrollBar()->setValue(scroll);
    };
    reportTitle_->setText(value("checkId"));
    reportMeta_->setText(QStringList{QFileInfo(value("repository")).fileName(), runType(value("kind")), stamp(value("startedAt"))}.join("  ·  "));
    const auto execution = value("state");
    const bool active = execution == "Running" || execution == "Cancelling";
    QString overview = field(text("Execution state", "Trạng thái thực thi"), execution);
    if (!active && row.value("completed").toBool(!row.value("reportPath").toString().isEmpty()))
        overview += field(text("Recorded technical result", "Kết quả kỹ thuật đã ghi"), value("status"));
    overview += field(text("Duration (ms)", "Thời lượng (ms)"), value("durationMs"));
    overview += field(text("Completed (UTC)", "Hoàn tất (UTC)"), stamp(value("completedAt")));
    overview += field(text("Run ID", "ID lượt chạy"), runId.left(12) + "…");
    overview += field(text("Reason", "Lý do"), value("reason"));
    if (!reportError_.isEmpty()) overview += field(text("Report availability", "Khả dụng của báo cáo"), reportError_);
    set(0, overview, {});

    QString results;
    const auto counts = details.value("counts").toObject();
    for (const auto &name : counts.keys())
        results += field(name, summaryValue(counts, name));
    const auto measure = details.value("benchmark").toObject();
    QString stats;
    stats += field(text("Measurement status", "Trạng thái phép đo"), summaryValue(measure, "measurementStatus"));
    stats += field(text("Workload", "Phép kiểm"), summaryValue(measure, "workload"));
    stats += field(text("Methodology", "Phương pháp đo"), summaryValue(measure, "methodology"));
    struct Metric { QString key, name, unit; };
    const QList<Metric> metrics{
        {"minMs", text("Minimum", "Nhỏ nhất"), "ms"}, {"meanMs", text("Mean", "Trung bình"), "ms"},
        {"medianMs", text("Median (p50)", "Trung vị (p50)"), "ms"}, {"p90Ms", "p90", "ms"},
        {"p95Ms", "p95", "ms"}, {"p99Ms", "p99", "ms"}, {"maxMs", text("Maximum", "Lớn nhất"), "ms"},
        {"totalMs", text("Total", "Tổng"), "ms"}, {"rangeMs", text("Range", "Khoảng biến thiên"), "ms"},
        {"standardDeviationMs", text("Standard deviation", "Độ lệch chuẩn"), "ms"},
        {"varianceMs2", text("Variance", "Phương sai"), QStringLiteral("ms²")},
        {"coefficientVariationPercent", text("Coefficient of variation", "Hệ số biến thiên"), "%"},
        {"throughput", text("Throughput", "Thông lượng"), {}},
        {"sampleCount", text("Samples", "Số mẫu"), {}}, {"warmupCount", text("Warm-ups", "Số lượt khởi động"), {}}
    };
    const auto cells = [](const QStringList &values, const QString &tag) {
        QString row = "<tr>";
        for (const auto &value : values) row += "<" + tag + " align='left'>" + value.toHtmlEscaped() + "</" + tag + ">";
        return row + "</tr>";
    };
    const auto metricTable = [&](const QStringList &headings, const QString &rows) {
        return rows.isEmpty() ? QString{} : "<table cellspacing='0' cellpadding='6' width='100%'>"
            + cells(headings, "th") + rows + "</table>";
    };
    QString measurementRows;
    for (const auto &metric : metrics) {
        if (!measure.value(metric.key).isDouble()) continue;
        const auto unit = metric.key == "throughput" ? summaryValue(measure, "throughputUnit") : metric.unit;
        measurementRows += cells({metric.name, summaryValue(measure, metric.key), unit}, "td");
    }
    stats += metricTable({text("Metric", "Chỉ số"), text("Value", "Giá trị"), text("Unit", "Đơn vị")}, measurementRows);
    const auto samples = [](const QJsonArray &values) {
        QStringList numbers;
        for (const auto &sample : values)
            if (sample.isDouble()) numbers << QString::number(sample.toDouble(), 'g', 8);
        return numbers.join(", ");
    };
    stats += field(text("Recorded samples (ms)", "Mẫu đã ghi (ms)"), samples(measure.value("samplesMs").toArray()));
    results += group(text("Measurement", "Phép đo"), stats);
    QString steps;
    for (const auto &item : details.value("steps").toArray()) {
        const auto step = item.toObject();
        QStringList entries;
        for (const auto &key : {"status", "exitCode", "durationMs", "reason"}) {
            const auto data = summaryValue(step, key);
            if (!data.isEmpty()) entries << QString::fromLatin1(key) + " · " + data;
        }
        steps += field(step.value("id").toString(), entries.join("\n"));
    }
    results += group(text("Steps", "Các bước"), steps);
    if (comparison_.value("compatible") == true) {
        QString compared = field(text("Baseline run", "Lượt cơ sở"), comparison_.value("baselineRunId").toString());
        compared += field(text("Median change (%)", "Thay đổi trung vị (%)"), summaryValue(comparison_, "changePercent"));
        QString comparisonRows;
        for (const auto &item : comparison_.value("metrics").toArray()) {
            const auto observation = item.toObject();
            const auto key = observation.value("metric").toString();
            const auto metric = std::find_if(metrics.cbegin(), metrics.cend(), [&](const auto &entry) { return entry.key == key; });
            if (metric == metrics.cend() || !observation.value("baseline").isDouble()
                || !observation.value("candidate").isDouble() || !observation.value("delta").isDouble()) continue;
            const auto unit = observation.value("unit").toString(metric->unit);
            const auto format = [&](const char *column) {
                const auto number = observation.value(column).toDouble();
                const auto sign = QByteArrayView(column) == "delta" && number > 0 ? "+" : "";
                return sign + QString::number(number, 'g', 8) + (unit.isEmpty() ? QString{} : " " + unit);
            };
            comparisonRows += cells({metric->name, format("baseline"), format("candidate"), format("delta")}, "td");
        }
        compared += metricTable({text("Metric", "Chỉ số"), text("Baseline", "Cơ sở"),
            text("Candidate", "Ứng viên"), text("Delta", "Chênh lệch")}, comparisonRows);
        if (comparison_.value("metrics").toArray().isEmpty())
            compared += field(text("Median delta (ms)", "Chênh lệch trung vị (ms)"), summaryValue(comparison_, "deltaMs"));
        compared += field(text("Baseline samples (ms)", "Mẫu cơ sở (ms)"), samples(comparison_.value("baselineSamplesMs").toArray()));
        compared += field(text("Candidate samples (ms)", "Mẫu ứng viên (ms)"), samples(comparison_.value("samplesMs").toArray()));
        results = group(text("Benchmark comparison", "Đối chiếu đo kiểm"), compared) + results;
    }
    set(1, results, text("No results were recorded for this run.", "Lượt chạy này chưa có kết quả được ghi."));
    QString provenance = field(text("Repository", "Kho mã"), value("repository"));
    provenance += field(text("Source revision", "Revision nguồn"), value("revision"));
    provenance += field(text("Verification profile SHA-256", "SHA-256 của cấu hình kiểm chứng"), summaryValue(row, "profile"));
    const auto plan = details.value("provenance").toObject();
    for (const auto &key : {"sourceMode", "runner", "fingerprint", "environmentSha256", "compiler"}) {
        const auto item = plan.value(key);
        provenance += field(QString::fromLatin1(key), item.isString() ? item.toString() : jsonField(item));
    }
    provenance += field(text("Compiler version", "Phiên bản trình biên dịch"), value("compilerVersion"));
    set(2, provenance, {});

    QString artifacts = field(text("Report path", "Đường dẫn báo cáo"), value("reportPath"));
    artifacts += field(text("Event log", "Nhật ký sự kiện"), value("logPath"));
    artifacts += field(text("Artifact publication", "Công bố hiện vật"), value("artifactPublicationReason"));
    const auto artifactSummary = details.value("artifactSummary").toObject();
    for (const auto &name : artifactSummary.keys()) {
        const auto item = artifactSummary.value(name);
        artifacts += field(name, item.isString() ? item.toString() : item.isDouble() ? summaryValue(artifactSummary, name) : jsonField(item));
    }
    for (const auto &item : details.value("steps").toArray()) {
        const auto step = item.toObject();
        QString streams;
        for (const auto &channel : {"stdout", "stderr"}) {
            const auto log = step.value(channel).toObject();
            for (const auto &name : {"path", "sha256", "bytes"})
                streams += field(QString::fromLatin1(channel) + " · " + QString::fromLatin1(name), summaryValue(log, name));
        }
        artifacts += group(step.value("id").toString(), streams);
    }
    set(3, artifacts, text("No artifacts or logs were recorded.", "Chưa ghi nhận hiện vật hoặc nhật ký."));
}
