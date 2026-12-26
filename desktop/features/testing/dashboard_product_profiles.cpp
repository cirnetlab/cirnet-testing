#include "dashboard_tools.h"
#include <QDir>
#include <QJsonDocument>

namespace DashboardTools {

Readiness readiness(const QJsonArray &checks, const QSet<QString> &readyIds,
                    const QString &adapter, const QString &executable)
{
    Readiness state;
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    for (const auto &entry : checks) {
        const auto check = entry.toObject();
        if (check.value("adapter").toString() != adapter) continue;
        ++state.total;
        const auto path = QDir::fromNativeSeparators(check.value("executable").toString());
        if (executable.isEmpty() || path.compare(QDir::fromNativeSeparators(executable), sensitivity)) continue;
        ++state.matched;
        if (readyIds.contains(check.value("id").toString())) ++state.ready;
    }
    return state;
}

QString reviewSummary(const QJsonObject &result, bool preview, bool vi)
{
    QStringList lines;
    if (preview) {
        for (const auto &entry : result.value("commands").toArray()) {
            const auto command = entry.toObject();
            const auto arguments = command.value("arguments").toArray();
            lines << command.value("executable").toString()
                  << QString::fromUtf8(QJsonDocument(arguments).toJson(QJsonDocument::Compact));
        }
        lines << result.value("scope").toString();
    } else {
        for (const auto &entry : result.value("capabilities").toArray()) {
            const auto check = entry.toObject();
            const bool ready = check.value("availability").toString() == "AVAILABLE";
            lines << check.value("id").toString() + "   ·   " +
                (ready ? (vi ? "Sẵn sàng" : "Ready") : (vi ? "Bị chặn" : "Blocked"));
            if (!ready && !check.value("reason").toString().isEmpty())
                lines << check.value("reason").toString();
        }
    }
    lines.removeAll({});
    return lines.isEmpty() ? (vi ? "Xem phản hồi kỹ thuật." : "See the technical response.") : lines.join('\n');
}

}
