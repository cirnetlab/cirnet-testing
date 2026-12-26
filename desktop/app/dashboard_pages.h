#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>

class QWidget;
class QColor;
class QDateTime;
class QSettings;
struct DevelopmentOverview;
struct OverviewLink;

// Render the accepted read-core observations for a dashboard page.
QWidget *makeDashboardPage(
    const QString &key,
    const QHash<QString, QJsonObject> &responses,
    bool vietnamese,
    const std::function<void(const QString &query)> &navigate,
    const std::function<void(const QString &query, const QString &record)> &details,
    const std::function<void(const QString &plan, const QString &progress)> &openEvidenceProgress = {});

void restoreQualityEvidenceSelection(const QWidget *previous, QWidget *content);

QWidget *makeDevelopmentOverview(
    const DevelopmentOverview &model, bool vietnamese, const QColor &ink, const QColor &accent, bool light, bool attentionExpanded,
    const std::function<void(const OverviewLink &link)> &open);

QWidget *makeCheckpointWorkspace(const QString &repository, QSettings &preferences, QWidget *parent,
    std::function<void()> refresh, std::function<void(const QString &)> verify, std::function<void()> settings,
    int freshnessMs = 60000);
void updateCheckpointWorkspace(QWidget *workspace, const QJsonObject &response, const QString &error,
                               bool busy, bool vietnamese);
void focusCheckpoint(QWidget *workspace, const QString &identity);
bool beginCheckpointInspection(QWidget *workspace, const QString &identity);
void finishCheckpointInspection(QWidget *workspace, const QJsonObject &response, const QString &error);
void expireCheckpointInspections(QWidget *workspace);

QStringList overviewCoverageLines(const DevelopmentOverview &model, bool vietnamese);
QString overviewRefreshTime(const QDateTime &started, bool vietnamese);
