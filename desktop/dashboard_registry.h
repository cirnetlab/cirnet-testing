#pragma once

#include "core_client.h"

#include <QDateTime>
#include <QStringList>
#include <QWidget>
#include <functional>
#include <memory>

class QSettings;
class QColor;

QStringList dashboardRustCompilerChoices(const QStringList &preferred);
QString dashboardRegistryExecutable(const QString &toolId, const QString &configuredPath);
QString dashboardLocalGit();
QString dashboardToolSettingsKey(const QSettings &settings, const QString &checkout, const QString &toolId);

struct WorkspaceRepository {
    QString path;
    QString revision;
    QString profile;
    QString identity;
    bool inDiscoveryRoot = true;
    QString verificationProblem;
};

struct RepositoryDiscovery {
    enum class State { Loading, Refreshing, Ready, Incomplete, Unavailable };
    State state = State::Loading;
    QString root, reason;
    QDateTime observedAt;
};

class RepositoryWorkspace final : public QWidget {
    Q_OBJECT
public:
    RepositoryWorkspace(const DashboardConnection &connection, QSettings &settings, bool vietnamese,
                        QWidget *parent = nullptr);
    ~RepositoryWorkspace() override;

    WorkspaceRepository selection() const;
    QList<WorkspaceRepository> registeredRepositories() const;
    RepositoryDiscovery discoveryObservation() const;
    void focusRepository(const QString &path, const QString &expectedRevision,
                         std::function<void(const QString &error)> finished);
    QStringList registeredPaths() const;
    enum class ProfileUpdate { NotRegistered, Saved, SaveFailed };
    ProfileUpdate setProfile(const QString &repository, const QString &profile);
    void setInk(const QColor &ink);
    void retranslate(bool vietnamese);

signals:
    void selectionChanged(const WorkspaceRepository &repository);
    void repositoriesChanged();
    void discoveryChanged();
    void discoverySettingsRequested();
    void persistenceFailed(const QString &message);

private:
    struct State;
    std::unique_ptr<State> state_;
};

class ToolsWorkspace final : public QWidget {
    Q_OBJECT
public:
    ToolsWorkspace(const DashboardConnection &connection, QSettings &settings, bool vietnamese,
                   QWidget *parent = nullptr);
    ~ToolsWorkspace() override;

    void setRepository(const WorkspaceRepository &repository);
    QWidget *productEditor() const;
    void showProfiles();
    void retranslate(bool vietnamese);

signals:
    void destinationRequested(const QString &key);
    void productEditorRequested();
    void profileSaved(const QString &repository, const QString &profile);

private:
    struct State;
    std::unique_ptr<State> state_;
};
