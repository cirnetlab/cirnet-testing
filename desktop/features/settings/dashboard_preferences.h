#pragma once

#include <QJsonArray>
#include <QProcess>
#include <QJsonObject>
#include <QTemporaryDir>

#include <functional>
#include <memory>

class QSettings;

class DashboardPreferences final {
public:
    // An empty selection cancels a conflicting legacy import.
    using SelectSource = std::function<QString(const QStringList &)>;
    using ConfirmRecovery = std::function<bool(const QString &)>;

    DashboardPreferences();
    ~DashboardPreferences();
    bool open(const QString &shell, const QString &script, const QString &repository, const QString &legacy,
              const SelectSource &selectSource, const ConfirmRecovery &confirmRecovery);
    void useIsolated(const QString &path = {});
    bool sync();
    QSettings &global() const { return *global_; }
    QSettings &workspace() const { return workspace_ ? *workspace_ : *global_; }
    QString notice() const { return notice_; }
    QString verificationStorage() const { return verificationStorage_; }
    QString storageRoot() const { return storageRoot_; }

private:
    bool loadSettings(const QJsonObject &reply, const QString &repository, const SelectSource &selectSource,
                      const ConfirmRecovery &confirmRecovery);
    QTemporaryDir temporary_;
    QProcess session_;
    std::unique_ptr<QSettings> global_, workspace_;
    QString notice_;
    QString verificationStorage_;
    QString storageRoot_;
};
