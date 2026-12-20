#pragma once

#include <QJsonObject>
#include <QObject>
#include "dashboard_process.h"

struct DashboardConnection {
    QString repository;
    QString revision;
    QString engine;
    QString shell;
    QString profile;
    bool fixture = false;
    bool installed = false;
    bool isolatedAuthoring = false;
    QString verificationStorage;
    QString storageRoot;
};

class CoreClient final : public QObject {
    Q_OBJECT

public:
    explicit CoreClient(QObject *parent = nullptr, int timeoutMs = 45000);
    void request(const DashboardConnection &connection, const QString &query, const QString &record = {},
                 DashboardLoad loading = DashboardLoad::Foreground, bool reuseWorkingPlans = false);
    void setLoading(DashboardLoad loading);
    void cancel();

signals:
    void completed(const QJsonObject &response, const QString &error);

private:
    void fail(QString message);

    DashboardProcess *process_ = nullptr;
    int timeoutMs_;
};
