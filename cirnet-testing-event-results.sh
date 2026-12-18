#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

python3 - <<'PY'
from pathlib import Path

path = Path("desktop/dashboard_workflow.cpp")
source = path.read_bytes().decode("utf-8")
begin = source.index("    void buildTestingSession(QTabWidget *tabs)")
end = source.index("    void buildTestingReports(", begin)
section = source[begin:end]

if 'textArea(true, "testingEventResult")' in section:
    print("Tab Phiên AI đã có phần kết quả MCP.")
    raise SystemExit(0)

changes = [
    ('''        layout->addWidget(table, 1);
        tabs->addTab(page, copy_("AI session", "Phiên AI"));''',
     '''        layout->addWidget(table, 3);
        auto *eventResult = textArea(true, "testingEventResult");
        eventResult->setAccessibleName(copy_("MCP result", "Kết quả MCP"));
        eventResult->setPlaceholderText(copy_("Select an MCP call to see its result.",
                                             "Chọn một lượt gọi MCP để xem kết quả."));
        layout->addWidget(eventResult, 2);
        tabs->addTab(page, copy_("AI session", "Phiên AI"));

        connect(table, &QTableWidget::currentCellChanged, eventResult, [this, table, eventResult](int row) {
            const auto *cell = row >= 0 ? table->item(row, 0) : nullptr;
            const auto result = cell ? cell->data(Qt::UserRole).toString() : QString{};
            eventResult->setPlainText(result);
            eventResult->setPlaceholderText(row < 0
                ? copy_("Select an MCP call to see its result.", "Chọn một lượt gọi MCP để xem kết quả.")
                : copy_("This event has no MCP result.", "Sự kiện này không có kết quả MCP."));
        });'''),
    ('''                    rows.append({copy_("MCP tool", "Công cụ MCP"), server.isEmpty() ? tool : server + "/" + tool, state});''',
     '''                    const auto payload = item.value("result");
                    QString result;
                    if (payload.isObject()) result = pretty(payload.toObject()).trimmed();
                    else if (payload.isArray())
                        result = QString::fromUtf8(QJsonDocument(payload.toArray()).toJson(QJsonDocument::Indented)).trimmed();
                    else if (!payload.isNull() && !payload.isUndefined()) result = payload.toVariant().toString();
                    rows.append({copy_("MCP tool", "Công cụ MCP"), server.isEmpty() ? tool : server + "/" + tool,
                                 state, result});'''),
    ('''            table->setRowCount(static_cast<int>(shown));''',
     '''            table->setRowCount(0);
            table->setRowCount(static_cast<int>(shown));'''),
    ('''                for (int column = 0; column < values.size(); ++column)
                    table->setItem(row, column, new QTableWidgetItem(values.at(column)));
            }
            copyEvents->setEnabled(shown > 0);''',
     '''                for (int column = 0; column < table->columnCount(); ++column)
                    table->setItem(row, column, new QTableWidgetItem(values.at(column)));
                table->item(row, 0)->setData(Qt::UserRole, values.value(3));
            }
            if (shown > 0) table->setCurrentCell(0, 0);
            copyEvents->setEnabled(shown > 0);'''),
    ('''                lines << ("- " + fields.join(" · "));''',
     '''                lines << ("- " + fields.join(" · "));
                const auto result = table->item(row, 0)->data(Qt::UserRole).toString();
                if (!result.isEmpty()) {
                    constexpr int copyLimit = 2048;
                    auto excerpt = result.left(copyLimit);
                    if (result.size() > copyLimit)
                        excerpt += copy_("\\n[Result truncated]", "\\n[Kết quả đã rút gọn]");
                    lines << ("  " + copy_("MCP result", "Kết quả MCP") + "\\n    "
                              + excerpt.replace('\\n', "\\n    "));
                }'''),
]

for old, new in changes:
    if section.count(old) != 1:
        raise SystemExit("Vị trí cần sửa đã thay đổi. Chưa ghi file.")
    section = section.replace(old, new, 1)

path.write_bytes((source[:begin] + section + source[end:]).encode("utf-8"))
print("Đã thêm phần xem và sao chép kết quả MCP.")
PY

git diff --check -- desktop/dashboard_workflow.cpp
