#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>

namespace DashboardTools {

struct Readiness {
    int total = 0;
    int ready = 0;
    int matched = 0;
};

Readiness readiness(const QJsonArray &checks, const QSet<QString> &readyIds,
                    const QString &adapter, const QString &executable);
QList<QStringList> environmentRows(const QJsonObject &result, bool inventory, bool vi);
QString environmentSummary(const QList<QStringList> &rows, bool vi);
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

class AdaptiveSplit final : public QSplitter {
public:
    AdaptiveSplit(const char *name, int threshold);
protected:
    void resizeEvent(QResizeEvent *event) override;
private:
    int threshold_;
};

}
