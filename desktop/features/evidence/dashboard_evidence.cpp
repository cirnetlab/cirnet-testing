#include "page_controls.h"

using namespace PageUi;
namespace PageUi {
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


class EvidenceRows final : public QStyledItemDelegate {
public:
    enum Role { Identity = Qt::UserRole, Title, Context, Verdict };
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {0, 2 * option.fontMetrics.height() + 18};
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
        const int top = area.center().y() - line;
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

class EvidenceSplit final : public DashboardSplitter {
public:
    using DashboardSplitter::DashboardSplitter;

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


void evidenceChecksList(QVBoxLayout *layout, const QJsonArray &checks, const QJsonObject &report, const Copy &copy)
{
    const auto title = copy("Bound checks", "Kiểm tra liên kết");
    if (checks.isEmpty()) {
        auto *empty = panel(layout, title);
        note(empty, copy("No evidence entries available.", "Chưa có mục bằng chứng khả dụng."));
        return;
    }
    auto *split = new EvidenceSplit(Qt::Horizontal);
    split->setObjectName("qualityComparisonSplit");
    split->setChildrenCollapsible(false);
    auto *master = new QFrame;
    master->setObjectName("panel");
    auto *listBody = stack(master, 8);
    listBody->setContentsMargins(13, 12, 13, 11);
    const auto count = copy.number(checks.size());
    statusLine(listBody, copy, title, count, count, "panelTitle");
    auto *listView = new QListWidget;
    listView->setObjectName("qualityComparisonList");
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

    const auto evidenceIcon = dashboardMenuIcon(DashboardGlyph::Evidence, *listView);
    for (const auto &entry : checks) {
        const auto item = entry.toObject();
        const auto id = text(item, "id");
        const auto result = text(item, "originalVerdict");
        const auto scope = text(item, "applicability");
        const auto caption = QStringList{id, result, scope}.join(" · ");
        auto *line = new QListWidgetItem(evidenceIcon, caption, listView);
        line->setData(EvidenceRows::Title, id);
        line->setData(EvidenceRows::Context, scope);
        line->setData(EvidenceRows::Verdict, result);
        const QJsonArray identity{report.value("baseline"), report.value("candidate"), id};
        line->setData(EvidenceRows::Identity, QJsonDocument(identity).toJson(QJsonDocument::Compact));
        line->setData(Qt::AccessibleTextRole, caption);
        line->setToolTip("<qt>" + caption.toHtmlEscaped() + "</qt>");
    }

    const auto render = [detail, copy, checks](int index) {
        auto *surface = new QWidget;
        surface->setObjectName("qualityEvidenceSurface");
        auto *body = stack(surface, 10);
        body->setContentsMargins(15, 13, 15, 14);
        if (index >= 0 && index < checks.size()) {
            const auto item = checks.at(index).toObject();
            statusLine(body, copy, text(item, "id"), text(item, "originalVerdict"), {}, "panelTitle");
            const auto scope = text(item, "applicability");
            if (!scope.isEmpty()) {
                auto *callout = new QFrame;
                callout->setObjectName("qualityEvidenceApplicability");
                auto *fields = stack(callout, 3);
                fields->setContentsMargins(10, 8, 10, 8);
                field(fields, copy("Applicability", "Phạm vi áp dụng"), scope);
                body->addWidget(callout);
            }
            note(body, text(item, "reason"));
            field(body, copy("Criteria", "Tiêu chí"), list(item.value("criterionIds")));
            statusLine(body, copy, copy("Review status", "Trạng thái rà soát"), text(item, "reviewStatus"));
            if (item.value("required").isBool())
                note(body, item.value("required").toBool() ? copy("Required", "Bắt buộc") : copy("Unchanged obligation", "Nghĩa vụ không đổi"));
            note(body, text(item, "selectionReason"));

            auto *technical = new QWidget(surface);
            auto *fields = stack(technical, 8);
            field(fields, copy("Provenance", "Nguồn gốc"), text(item, "provenance"));
            field(fields, copy("Recorded source revision", "Revision nguồn đã ghi"), text(item, "sourceRevision"));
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
              const EvidenceProgress &openProgress)
{
    const auto working = section(response, "Working plans");
    const auto ledger = read(working).toObject();
    const auto source = section(response, "Evidence report");
    const auto report = read(source).toObject();
    const bool unconfigured = text(source, "availability") == "not-configured";

    auto *summary = panel(layout);
    const auto reportStatus = text(source, "status");
    statusLine(summary, copy, copy("Quality comparison report", "Báo cáo so sánh chất lượng"),
        unconfigured ? QStringLiteral("NOT_CONFIGURED") : !report.isEmpty() ? QStringLiteral("AVAILABLE")
            : reportStatus.isEmpty() ? QStringLiteral("UNAVAILABLE") : reportStatus,
        {}, "panelTitle");
    if (unconfigured) {
        note(summary, copy("Provide an evidence profile with an exact quality baseline revision.",
                           "Chọn hồ sơ bằng chứng có revision cơ sở chất lượng chính xác."));
        openPage(summary, copy("Open evidence profile settings", "Mở cài đặt hồ sơ bằng chứng"), navigate, "Settings");
    } else if (report.isEmpty()) {
        const auto reason = text(source, "reason");
        note(summary, reason.isEmpty() ? copy("No quality comparison report available.", "Chưa có báo cáo so sánh chất lượng.") : reason);
    } else {
        note(summary, copy("Source · Evidence profile", "Nguồn · Hồ sơ bằng chứng"));
        const auto repository = text(report, "repository");
        if (!repository.isEmpty()) field(summary, copy("Repository", "Kho mã"), repository);
        verdict(summary, report, copy);
        field(summary, copy("Baseline revision", "Revision cơ sở"), text(report, "baseline"));
        field(summary, copy("Candidate revision", "Revision ứng viên"), text(report, "candidate"));
    }
    // Only expose navigation here. The progress workspace owns the evidence details.
    if (openProgress) {
        auto *updates = new QPushButton(copy("Open progress update", "Mở bản ghi tiến độ"));
        auto *menu = new QMenu(updates);
        updates->setObjectName("qualityProgressUpdates");
        updates->setProperty("textAction", true);
        updates->setIcon(dashboardMenuIcon(DashboardGlyph::Progress, *updates));
        for (const auto &value : ledger.value("progress").toArray()) {
            const auto event = value.toObject();
            const auto plan = text(event, "planId");
            const auto id = text(event, "progressId");
            if (plan.isEmpty() || id.isEmpty() || event.value("evidence").toArray().isEmpty()) continue;
            const auto caption = QStringList{plan, text(event, "recordedAt"), id}.join(" · ");
            menu->addAction(QString(caption).replace("&", "&&"), updates,
                [openProgress, plan, id] { openProgress(plan, id); });
        }
        if (!menu->isEmpty()) {
            updates->setMenu(menu);
            summary->addWidget(updates, 0, Qt::AlignLeft);
        } else {
            delete updates;
            openPage(summary, copy("Open Progress && Changelog", "Mở Tiến độ và nhật ký"), navigate, "Progress");
        }
    }

    if (report.isEmpty()) {
        layout->addStretch();
        return;
    }
    const auto checks = report.value("checks").toArray();
    evidenceChecksList(layout, checks, report, copy);
    if (checks.isEmpty()) layout->addStretch();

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
void restoreQualityEvidenceSelection(const QWidget *previous, QWidget *content)
{
    const auto *oldList = previous->findChild<QListWidget *>("qualityComparisonList");
    auto *newList = content->findChild<QListWidget *>("qualityComparisonList");
    if (!oldList || !oldList->currentItem() || !newList) return;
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
