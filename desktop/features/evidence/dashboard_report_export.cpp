#include "activity_values.h"
namespace {
QString csvCell(QString value)
{
    // Spreadsheet applications can otherwise interpret an untrusted string as a formula.
    const auto trimmed = value.trimmed();
    if ((!trimmed.isEmpty() && QStringLiteral("=+-@").contains(trimmed.front())) ||
        (!value.isEmpty() && QStringLiteral("\t\r\n").contains(value.front())))
        value.prepend('\'');
    return '"' + value.replace('"', "\"\"") + '"';
}

const QStringList SummaryFields{"runId", "checkId", "kind", "status", "state", "startedAt",
    "completedAt", "durationMs", "repository", "revision", "reportPath", "profile", "reason"};

QByteArray summaryCsv(const QJsonArray &runs)
{
    QByteArray bytes = QByteArray::fromHex("efbbbf");
    bytes += (SummaryFields.join(',') + "\r\n").toUtf8();
    for (const auto &item : runs) {
        const auto run = item.toObject();
        QStringList cells;
        for (const auto &field : SummaryFields)
            cells << csvCell(summaryValue(run, field));
        bytes += (cells.join(',') + "\r\n").toUtf8();
    }
    return bytes;
}

bool writeSpreadsheet(QIODevice &output, const QJsonArray &runs)
{
    QXmlStreamWriter xml(&output);
    const auto ns = QStringLiteral("urn:schemas-microsoft-com:office:spreadsheet");
    xml.writeStartDocument();
    xml.writeProcessingInstruction("mso-application", "progid=\"Excel.Sheet\"");
    xml.writeStartElement("Workbook");
    xml.writeDefaultNamespace(ns);
    xml.writeNamespace(ns, "ss");
    xml.writeStartElement("Worksheet");
    xml.writeAttribute(ns, "Name", "Run summaries");
    xml.writeStartElement("Table");
    const auto cell = [&xml, &ns](const QString &value, const QString &type) {
        xml.writeStartElement("Cell");
        xml.writeStartElement("Data");
        xml.writeAttribute(ns, "Type", type);
        xml.writeCharacters(value);
        xml.writeEndElement();
        xml.writeEndElement();
    };
    xml.writeStartElement("Row");
    for (const auto &field : SummaryFields) cell(field, "String");
    xml.writeEndElement();
    for (const auto &item : runs) {
        const auto run = item.toObject();
        xml.writeStartElement("Row");
        for (const auto &field : SummaryFields)
            cell(summaryValue(run, field), run.value(field).isDouble() ? "Number" : "String");
        xml.writeEndElement();
    }
    xml.writeEndDocument();
    return !xml.hasError();
}

bool writePdf(QIODevice &output, const QJsonArray &runs, const QString &title, const QStringList &labels)
{
    QPdfWriter writer(&output);
    writer.setTitle(title);
    writer.setCreator("CIRNET Testing");
    writer.setResolution(72);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(36, 36, 36, 36), QPageLayout::Point);
    const auto page = writer.pageLayout().paintRectPixels(writer.resolution());
    QTextDocument document;
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    document.setDefaultTextOption(option);
    document.setPageSize(page.size());
    document.setDocumentMargin(0);
    QTextCursor cursor(&document);
    QTextBlockFormat titleFormat;
    titleFormat.setHeadingLevel(1);
    cursor.setBlockFormat(titleFormat);
    cursor.insertText(title);
    for (const auto &item : runs) {
        const auto run = item.toObject();
        QTextBlockFormat heading;
        heading.setHeadingLevel(2);
        heading.setTopMargin(12);
        heading.setBottomMargin(5);
        cursor.insertBlock(heading);
        cursor.insertText(run.value("runId").toString());
        for (int column = 1; column < SummaryFields.size(); ++column) {
            const auto value = summaryValue(run, SummaryFields.at(column));
            if (value.isEmpty()) continue;
            cursor.insertBlock(QTextBlockFormat{});
            cursor.insertText(labels.at(column) + QStringLiteral("  ") + value);
        }
    }
    QPainter painter;
    if (!painter.begin(&writer)) return false;
    const int pageCount = document.pageCount();
    for (int number = 0; number < pageCount; ++number) {
        if (number && !writer.newPage()) return false;
        painter.save();
        const QPoint offset(0, number * page.height());
        const QRect clip(offset, page.size());
        painter.translate(-offset);
        painter.setClipRect(clip);
        document.drawContents(&painter, clip);
        painter.restore();
    }
    return painter.end();
}

bool commitBytes(const QString &path, const QByteArray &content)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size() && file.commit();
}
}

void DashboardActivity::exportSelection(QPushButton *anchor)
{
    if (interactiveBusy() || stale_) return;
    cancelActivityRead();
    const auto runs = anchor && !displayedReport_.isEmpty() ? QJsonArray{displayedReport_} : selectedRuns();
    if (runs.isEmpty()) return;
    auto *button = anchor ? anchor : export_;
    const auto run = runs.size() == 1 ? runs.first().toObject() : QJsonObject{};
    const auto id = run.value("runId").toString();
    QMenu menu(this);
    menu.setObjectName("activityExportMenu");
    auto *full = menu.addAction(dashboardMenuIcon(DashboardGlyph::Evidence, menu), text("Full run report (JSON)", "Báo cáo đầy đủ (JSON)"));
    full->setEnabled(!run.value("reportPath").toString().isEmpty());
    full->setToolTip(text("Select one run with a completed report.", "Chọn một lượt chạy có báo cáo hoàn chỉnh."));
    menu.setToolTipsVisible(true);
    menu.addSeparator();
    auto *json = menu.addAction(dashboardMenuIcon(DashboardGlyph::List, menu), text("Run summaries (JSON)", "Tóm tắt lượt chạy (JSON)"));
    auto *csv = menu.addAction(dashboardMenuIcon(DashboardGlyph::Columns, menu), text("Run summaries (CSV)", "Tóm tắt lượt chạy (CSV)"));
    auto *spreadsheet = menu.addAction(dashboardMenuIcon(DashboardGlyph::Columns, menu), text("Run summaries (Excel XML)", "Tóm tắt lượt chạy (Excel XML)"));
    auto *pdf = menu.addAction(dashboardMenuIcon(DashboardGlyph::Book, menu), text("Run summaries (PDF)", "Tóm tắt lượt chạy (PDF)"));
    const auto *action = menu.exec(button->mapToGlobal(QPoint(0, button->height())));
    if (!action) return;
    const auto suffix = action == csv ? QStringLiteral("csv") : action == spreadsheet ? QStringLiteral("xml")
        : action == pdf ? QStringLiteral("pdf") : QStringLiteral("json");
    const auto filter = action == spreadsheet ? text("Excel XML (*.xml)", "Excel XML (*.xml)")
        : QStringLiteral("%1 (*.%2)").arg(suffix.toUpper(), suffix);
    const auto path = chooseReportExportPath(this, action == full ? text("Export full run report", "Xuất báo cáo đầy đủ")
        : text("Export %1 selected run summaries", "Xuất %1 tóm tắt lượt chạy đã chọn").arg(runs.size()), filter, suffix);
    if (path.isEmpty()) return;
    const auto notifyExport = [this, button](DashboardStatus::State severity, const QString &message) {
        state_->setStatus(severity, message);
        if (button == reportExport_) {
            reportMeta_->setToolTip(message);
            QToolTip::showText(reportExport_->mapToGlobal(QPoint(0, reportExport_->height())), message, reportExport_);
        }
    };
    if (QFileInfo(path).suffix().compare(suffix, Qt::CaseInsensitive) != 0) {
        notifyExport(DashboardStatus::State::Error, text("Use a .%1 file for this format.", "Dùng tệp .%1 cho định dạng này.").arg(suffix));
        return;
    }
    if (reportExportOverwritesSource(path, {})) {
        notifyExport(DashboardStatus::State::Error, text("Choose a path outside the source reports.",
                          "Chọn đường dẫn nằm ngoài các báo cáo gốc."));
        return;
    }
    for (const auto &item : runs) {
        if (reportExportOverwritesSource(path, item.toObject().value("reportPath").toString())) {
            notifyExport(DashboardStatus::State::Error, text("Choose a path outside the source reports.",
                                       "Chọn đường dẫn nằm ngoài các báo cáo gốc."));
            return;
        }
    }

    if (action == full) {
        // The save dialog can process a scheduled refresh before the export starts.
        if (interactiveBusy()) return;
        cancelActivityRead();
        auto runTarget = target_;
        runTarget.repository = run.value("repository").toString();
        runTarget.revision = run.value("revision").toString();
        const auto generation = observationGeneration_;
        busy_ = true;
        updateActions();
        requestVerification(this, source_, runTarget, vietnamese_, "Export", {{"runId", id}},
            [this, id, path, generation, notifyExport](const auto &reply, const auto &error) {
                busy_ = false;
                const auto report = reply.value("result").toObject().value("report").toObject();
                const bool valid = reply.value("status") == "PASS" && report.value("runId") == id;
                const bool written = valid && commitBytes(path, QJsonDocument(report).toJson());
                if (generation == observationGeneration_) {
                    if (!valid) {
                        auto reason = error.isEmpty() ? reply.value("reason").toString() : error;
                        notifyExport(DashboardStatus::State::Error, reason.isEmpty()
                            ? text("The completed report for this run could not be read.",
                                   "Không thể đọc báo cáo hoàn chỉnh của lượt chạy này.") : reason);
                    } else {
                        notifyExport(written ? DashboardStatus::State::Success : DashboardStatus::State::Error, written
                            ? text("Full run report exported to %1", "Đã xuất báo cáo đầy đủ đến %1").arg(path)
                            : text("Could not write the export to %1", "Không thể ghi bản xuất vào %1").arg(path));
                    }
                }
                updateActions();
                if (std::exchange(queued_, false)) refresh();
            });
        return;
    }

    bool written = false;
    if (action == json) {
        written = commitBytes(path, QJsonDocument(runs).toJson());
    } else if (action == csv) {
        written = commitBytes(path, summaryCsv(runs));
    } else {
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            const QStringList labels{text("Run ID", "ID lượt chạy"), text("Workload", "Phép kiểm"),
                text("Type", "Loại"), text("Result", "Kết quả"), text("State", "Trạng thái"),
                text("Started", "Bắt đầu"), text("Completed", "Kết thúc"), text("Duration (ms)", "Thời lượng (ms)"),
                text("Repository", "Kho mã"), text("Revision", "Phiên bản"), text("Report path", "Đường dẫn báo cáo"),
                text("Profile SHA-256", "SHA-256 cấu hình"), text("Reason", "Lý do")};
            const bool encoded = action == spreadsheet ? writeSpreadsheet(file, runs)
                : writePdf(file, runs, text("Run summaries", "Tóm tắt lượt chạy"), labels);
            written = encoded && file.size() > 0 && file.commit();
        }
    }
    notifyExport(written ? DashboardStatus::State::Success : DashboardStatus::State::Error, written
        ? text("Exported %1 run summaries to %2", "Đã xuất %1 tóm tắt lượt chạy đến %2").arg(runs.size()).arg(path)
        : text("Could not write the export to %1", "Không thể ghi bản xuất vào %1").arg(path));
}
