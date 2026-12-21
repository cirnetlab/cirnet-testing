#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>

#include <functional>

class QWidget;

// Render the accepted read-core observations for a dashboard page.
QWidget *makeDashboardPage(
    const QString &key,
    const QHash<QString, QJsonObject> &responses,
    bool vietnamese,
    const std::function<void(const QString &query)> &navigate,
    const std::function<void(const QString &query, const QString &record)> &details);

QWidget *makeDevelopmentOverview(
    const QHash<QString, QJsonObject> &observations, bool vietnamese,
    const std::function<void(const QString &route, const QString &id)> &open);

QWidget *makeDashboardHistory(bool vietnamese, const std::function<void(const QString &route)> &navigate);
