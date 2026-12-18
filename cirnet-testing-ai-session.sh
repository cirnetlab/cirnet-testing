#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

python3 - <<'PY'
from pathlib import Path

path = Path("desktop/dashboard_workflow.cpp")
source = path.read_bytes().decode("utf-8")
tab_anchor = '                                       : copy_("Test reports", "Báo cáo kiểm thử"));'
method_anchor = '    void buildTestingReports(QVBoxLayout *layout, DashboardControlRow *actions)'
tab_call = "        if (!benchmark_) buildTestingSession(tabs);"

method = r'''    void buildTestingSession(QTabWidget *tabs)
    {
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        auto *actions = new DashboardControlRow;
        auto *task = new QLineEdit;
        task->setPlaceholderText(copy_("Task ID for this session", "Task ID của phiên này"));
        task->setAccessibleName(task->placeholderText());
        task->setMaxLength(120);
        actions->addWidget(task, 1);
        auto *open = button(actions, copy_("Open event log", "Mở log sự kiện"), "testingOpenEvents", true);
        auto *copyEvents = button(actions, copy_("Copy recent events", "Sao chép sự kiện gần đây"), "testingCopyEvents");
        copyEvents->setEnabled(false);
        layout->addLayout(actions);
        auto *status = caption(copy_("Open a runner's events.jsonl file.", "Mở file events.jsonl do runner xuất ra."), "notice");
        layout->addWidget(status);
        auto *table = new QTableWidget(0, 3);
        table->setHorizontalHeaderLabels({copy_("Event", "Sự kiện"), copy_("Details", "Chi tiết"),
                                          copy_("Status", "Trạng thái")});
        table->setAccessibleName(copy_("AI session events", "Sự kiện phiên AI"));
        table->setAlternatingRowColors(true);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->verticalHeader()->hide();
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        layout->addWidget(table, 1);
        tabs->addTab(page, copy_("AI session", "Phiên AI"));

        connect(open, &QPushButton::clicked, this, [this, page, status, table, copyEvents] {
            const auto fileName = QFileDialog::getOpenFileName(page, copy_("Open event log", "Mở log sự kiện"),
                                                               {}, "JSON Lines (*.jsonl)");
            if (fileName.isEmpty()) return;
            constexpr qint64 maxBytes = 4 * 1024 * 1024;
            QFile file(fileName);
            QByteArray data;
            if (QFileInfo(fileName).isFile() && file.size() <= maxBytes && file.open(QIODevice::ReadOnly))
                data = file.read(maxBytes + 1);
            if (!file.isOpen() || file.error() != QFileDevice::NoError || data.size() > maxBytes) {
                table->setRowCount(0);
                copyEvents->setEnabled(false);
                status->setText(copy_("Could not open the selected log. Maximum size: 4 MiB.",
                                      "Không mở được log đã chọn. Giới hạn 4 MiB."));
                return;
            }

            QList<QStringList> rows;
            int invalid = 0;
            for (const auto &line : data.split('\n')) {
                if (line.trimmed().isEmpty()) continue;
                const auto document = QJsonDocument::fromJson(line);
                if (!document.isObject()) {
                    ++invalid;
                    continue;
                }
                const auto event = document.object();
                if (event.value("type") != "item.completed") continue;
                const auto item = event.value("item").toObject();
                const auto kind = item.value("type").toString();
                const auto state = item.value("status").toString().simplified().left(32);
                if (kind == "mcp_tool_call") {
                    const auto server = item.value("server").toString().simplified().left(100);
                    const auto tool = item.value("tool").toString().simplified().left(100);
                    rows.append({copy_("MCP tool", "Công cụ MCP"), server.isEmpty() ? tool : server + "/" + tool, state});
                } else if (kind == "command_execution") {
                    const auto code = item.value("exit_code");
                    const auto detail = code.isDouble()
                        ? copy_("Exit code %1", "Mã thoát %1").arg(code.toInt()) : QString{};
                    rows.append({copy_("Command", "Lệnh"), detail, state});
                } else if (kind == "file_change") {
                    const auto count = item.value("changes").toArray().size();
                    rows.append({copy_("File change", "Thay đổi file"),
                                 copy_("%1 file changes", "%1 thay đổi file").arg(count), state});
                }
            }

            const auto shown = qMin<qsizetype>(rows.size(), 1000);
            table->setRowCount(static_cast<int>(shown));
            for (int row = 0; row < table->rowCount(); ++row) {
                const auto &values = rows.at(rows.size() - shown + row);
                for (int column = 0; column < values.size(); ++column)
                    table->setItem(row, column, new QTableWidgetItem(values.at(column)));
            }
            copyEvents->setEnabled(shown > 0);
            status->setText(copy_("%1 · Showing %2 of %3 matching events · %4 malformed lines",
                                  "%1 · Hiện %2/%3 sự kiện phù hợp · %4 dòng lỗi")
                                .arg(QFileInfo(fileName).fileName()).arg(shown).arg(rows.size()).arg(invalid));
        });

        connect(copyEvents, &QPushButton::clicked, this, [this, task, table] {
            QStringList lines{copy_("Recent AI session events", "Sự kiện gần đây của phiên AI")};
            const auto id = task->text().trimmed();
            if (!id.isEmpty()) lines << ("Task ID: " + id);
            for (int row = qMax(0, table->rowCount() - 12); row < table->rowCount(); ++row) {
                QStringList fields;
                for (int column = 0; column < table->columnCount(); ++column) {
                    const auto value = table->item(row, column)->text();
                    if (!value.isEmpty()) fields << value;
                }
                lines << ("- " + fields.join(" · "));
            }
            QApplication::clipboard()->setText(lines.join('\n'));
        });
    }

'''

if source.count("    void buildTestingSession(QTabWidget *tabs)") == 1 and source.count(tab_call) == 1:
    print("Tab Phiên AI đã có.")
    raise SystemExit(0)

anchors = ("#include <QFileDialog>", tab_anchor, method_anchor)
if any(source.count(anchor) != 1 for anchor in anchors):
    raise SystemExit("Không tìm thấy đúng vị trí cần sửa. Chưa ghi thay đổi.")

if "#include <QFile>\n" not in source:
    source = source.replace("#include <QFileDialog>", "#include <QFile>\n#include <QFileDialog>", 1)
source = source.replace(tab_anchor, tab_anchor + "\n" + tab_call, 1)
source = source.replace(method_anchor, method + method_anchor, 1)
path.write_bytes(source.encode("utf-8"))
print("Đã thêm tab Phiên AI vào Testing.")
PY

git diff --check -- desktop/dashboard_workflow.cpp
