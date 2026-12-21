#pragma once

#include "core_client.h"

#include <QStringList>
#include <QWidget>
#include <memory>

class QSettings;

QStringList dashboardRustCompilerChoices(const QStringList &preferred);
QString dashboardRegistryExecutable(const QString &toolId, const QString &configuredPath);

struct WorkspaceRepository {
    QString path;
    QString revision;
    QString profile;
    QString identity;
};

class RepositoryWorkspace final : public QWidget {
    Q_OBJECT
public:
    RepositoryWorkspace(const DashboardConnection &connection, QSettings &settings, bool vietnamese,
                        QWidget *parent = nullptr);
    ~RepositoryWorkspace() override;

    WorkspaceRepository selection() const;
    QList<WorkspaceRepository> registeredRepositories() const;
    void observeRepositories(const QString &scope);
    bool focusRepository(const QString &path);
    QStringList registeredPaths() const;
    void setProfile(const QString &repository, const QString &profile);
    void retranslate(bool vietnamese);

signals:
    void selectionChanged(const WorkspaceRepository &repository);
    void repositoriesChanged();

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
    void showProfiles();
    void retranslate(bool vietnamese);

signals:
    void profileSaved(const QString &repository, const QString &profile);

private:
    struct State;
    std::unique_ptr<State> state_;
};
