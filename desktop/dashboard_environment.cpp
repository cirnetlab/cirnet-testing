#include "dashboard_tools.h"
#include <QRegularExpression>

namespace DashboardTools {

QList<QStringList> environmentRows(const QJsonObject &result, bool inventory, bool vi)
{
    QList<QStringList> rows;
    auto describe = [&](const QJsonObject &identity, const QString &key) {
        const QString tool = identity.value("tool").toString(key);
        const auto path = identity.value("executable").toString();
        const auto version = identity.value("version").toString();
        const auto source = identity.value("source").toString();
        static const QRegularExpression digest("\\A[a-f0-9]{64}\\z");
        const bool complete = !path.isEmpty() && !version.isEmpty() && !source.isEmpty()
            && digest.match(identity.value("sha256").toString()).hasMatch();
        const QString status = tool.isEmpty() ? (vi ? "Chưa rõ" : "Unknown")
            : !complete ? (vi ? "Chưa đầy đủ" : "Incomplete")
            : inventory ? (vi ? "Đã tìm thấy" : "Detected") : (vi ? "Sẵn sàng" : "Ready");
        rows.append({tool.isEmpty() ? QStringLiteral("—") : tool, status, version, source, path});
    };
    const auto missing = [&](const QString &name, const QJsonObject &requirement = {}) {
        QStringList constraints;
        for (const auto *key : {"exact", "minimum", "node_engine", "python_spec"}) {
            const auto value = requirement.value(key).toString();
            if (!value.isEmpty()) constraints << (key + QStringLiteral(" ") + value);
        }
        for (const auto &engine : requirement.value("node_engines").toArray())
            constraints << engine.toString();
        rows.append({name, vi ? "Còn thiếu" : "Missing", constraints.isEmpty() ? QStringLiteral("—") : constraints.join(", "), "—", ""});
    };
    if (inventory) {
        for (auto it = result.begin(); it != result.end(); ++it) {
            if (it.value().isNull()) missing(it.key());
            else describe(it.value().toObject(), it.key());
        }
    } else {
        for (const auto &value : result.value("tools").toArray())
            describe(value.toObject(), {});
        const auto requirements = result.value("missing").toObject();
        for (auto it = requirements.begin(); it != requirements.end(); ++it)
            missing(it.key(), it.value().toObject());
    }
    return rows;
}

EnvironmentCounts environmentCounts(const QList<QStringList> &rows)
{
    qsizetype missing = 0;
    for (const auto &row : rows)
        if (row.value(4).isEmpty()) ++missing;
    return {rows.size() - missing, missing};
}

}
