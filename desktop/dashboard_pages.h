#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>

class QWidget;
class QColor;
class QDateTime;
struct DevelopmentOverview;
struct OverviewLink;

// Render the accepted read-core observations for a dashboard page.
QWidget *makeDashboardPage(
    const QString &key,
    const QHash<QString, QJsonObject> &responses,
    bool vietnamese,
    const std::function<void(const QString &query)> &navigate,
    const std::function<void(const QString &query, const QString &record)> &details);

QWidget *makeDevelopmentOverview(
    const DevelopmentOverview &model, bool vietnamese, const QColor &ink, const QColor &accent, bool light, bool attentionExpanded,
    const std::function<void(const OverviewLink &link)> &open);

QStringList overviewCoverageLines(const DevelopmentOverview &model, bool vietnamese);
QString overviewRefreshTime(const QDateTime &started, bool vietnamese);
