#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QSortFilterProxyModel>
#include "dashboard_typography.h"
#include <QTableView>

namespace DashboardTools {

struct ToolDefinition {
    QString id;
    QString name;
    QString program;
    QString adapter;
    QString needs;
    QString needsVi;
    QString reference;
    QString relativePath;
    QString minimumVersion;
    QStringList dependencies;
    bool discoveryOnly = false;
};

const QList<ToolDefinition> &catalog();
QList<ToolDefinition> loadCatalog(const QString &checkout, QString *error);

struct Readiness {
    int total = 0;
    int ready = 0;
    int matched = 0;
};

Readiness readiness(const QJsonArray &checks, const QSet<QString> &readyIds,
                    const QString &adapter, const QString &executable);
QList<QStringList> environmentRows(const QJsonObject &result, bool inventory, bool vi);
struct EnvironmentCounts {
    qsizetype detected;
    qsizetype missing;
};
EnvironmentCounts environmentCounts(const QList<QStringList> &rows);
void installStatusIndicators(QTableView *table);
QString reviewSummary(const QJsonObject &result, bool preview, bool vi);

class ToolFilter final : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setCriteria(int status, const QString &query);
    void setMetadata(QStringList paths, QList<int> flags);
    int flagsAt(int row) const { return flags_.value(row); }
    enum Status { All, Attention, Detected, External = 4 };
protected:
    bool filterAcceptsRow(int row, const QModelIndex &) const override;
private:
    int status_ = All;
    QString query_;
    QStringList paths_;
    QList<int> flags_;
};

class AdaptiveSplit final : public DashboardSplitter {
public:
    AdaptiveSplit(const char *name, int threshold);
protected:
    void resizeEvent(QResizeEvent *event) override;
private:
    int threshold_;
};

}
