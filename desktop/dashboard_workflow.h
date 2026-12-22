
#pragma once

#include "core_client.h"

#include <QWidget>
#include <functional>

class QSettings;
struct WorkspaceRepository;

using WorkspaceReply = std::function<void(const QJsonObject &, const QString &)>;

inline constexpr int ProductInspectionTimeoutMs = 180000;

class VerificationWorkspace : public QWidget {
public:
    using QWidget::QWidget;
    virtual void selectRepository(const QString &path, const QString &revision, const QString &profile) = 0;
    virtual void focusWorkload(const WorkspaceRepository &binding, const QString &id) = 0;
    virtual bool isRunning() const = 0;
    virtual void retranslate(bool vietnamese) = 0;
    virtual QString discoveryKey() const = 0;
    virtual QString discoveryKey(const WorkspaceRepository &binding) const = 0;
    virtual bool resolvingDiscoveryCompiler() const = 0;
    virtual DashboardProcess *inspectCapabilities(const WorkspaceRepository &binding, WorkspaceReply reply) = 0;
    virtual bool preloadCapabilities(WorkspaceReply reply) = 0;
    virtual bool cancelPreloadCapabilities() = 0;
    virtual void applyCachedCapabilities(const QString &key, const QJsonObject &response, const QString &error) = 0;
    virtual unsigned historyGeneration() const = 0;
    virtual void applyCachedHistory(const QString &repository, unsigned generation, const QJsonArray &runs) = 0;
    std::function<void(QString)> recoveryRequested;
    std::function<void()> discoveryCompilerResolved;
    std::function<void(QString, QString, QString)> runFinished;
};

QString chooseReportExportPath(QWidget *owner, const QString &title, const QString &filter, const QString &suffix);
bool reportExportOverwritesSource(const QString &destination, const QString &reportPath);

DashboardProcess *requestVerification(QWidget *owner, const DashboardConnection &source, const DashboardConnection &target,
                                      bool vietnamese, const QString &action, const QJsonObject &request, WorkspaceReply reply,
                                      DashboardLoad loading = DashboardLoad::Foreground);
QWidget *makePlanningWorkspace(const DashboardConnection &connection, bool vietnamese, QSettings &preferences,
                               QWidget *parent, std::function<void()> changed = {}, bool recovery = false,
                              std::function<void()> snapshotChanged = {},
                              std::function<void(const QString &)> openProgress = {},
                              std::function<void(const QString &)> openActiveRecord = {});
void focusPlanningRecord(QWidget *workspace, const QString &id);
void showPlanningRecovery(QWidget *workspace, bool trash);
void reloadPlanningWorkspace(QWidget *workspace, const QString &expectedBasis = {});
void setPlanningRepositories(QWidget *workspace, const QList<WorkspaceRepository> &bindings);
void retranslatePlanningWorkspace(QWidget *workspace, bool vietnamese);
QWidget *makeProgressView(const DashboardConnection &connection, bool vietnamese, QSettings &preferences,
                          QWidget *parent = nullptr, std::function<void()> snapshotChanged = {},
                          std::function<void(const QString &)> openPlan = {});
void focusProgressPlan(QWidget *view, const QString &plan, const QString &progress = {});
void synchronizeProgressView(QWidget *view, const QString &basis);
void retranslateProgressView(QWidget *view, bool vietnamese);
void refreshProgressView(QWidget *view, DashboardLoad loading, bool force = false);
VerificationWorkspace *makeVerificationWorkspace(const DashboardConnection &connection, bool vietnamese, bool benchmark,
                                                  QSettings &preferences, QWidget *parent);
