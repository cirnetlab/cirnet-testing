#include "dashboard_tools.h"

namespace DashboardTools {

QList<QStringList> environmentRows(const QJsonObject &result, bool inventory, bool vi)
{
    QList<QStringList> rows;
    auto describe = [&](const QJsonObject &identity, const QString &key) {
        const QString tool = identity.value("tool").toString(key);
        const auto path = identity.value("executable").toString();
        if (tool.isEmpty() || path.isEmpty()) return;
        rows.append({tool, vi ? "Đã tìm thấy" : "Detected", identity.value("version").toString(),
                     identity.value("source").toString(), path});
    };
    const auto missing = [&](const QString &name) {
        rows.append({name, vi ? "Còn thiếu" : "Missing", "—", "—", ""});
    };
    if (inventory) {
        for (auto it = result.begin(); it != result.end(); ++it) {
            if (it.value().isNull()) missing(it.key());
            else describe(it.value().toObject(), it.key());
        }
    } else {
        for (const auto &value : result.value("tools").toArray())
            describe(value.toObject(), {});
        for (const auto &key : result.value("missing").toObject().keys())
            missing(key);
    }
    return rows;
}

QString environmentSummary(const QList<QStringList> &rows, bool vi)
{
    if (rows.isEmpty())
        return vi ? "Không có thông tin công cụ. Xem phản hồi kỹ thuật."
                  : "No tool details returned. See the technical response.";
    int missing = 0;
    for (const auto &row : rows)
        if (row.last().isEmpty()) ++missing;
    return QString(vi ? "Đã tìm thấy %1   ·   Còn thiếu %2" : "%1 detected   ·   %2 missing")
        .arg(rows.size() - missing).arg(missing);
}

}
