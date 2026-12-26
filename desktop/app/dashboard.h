#pragma once

#include "core_client.h"
#include "dashboard_settings.h"
#include "dashboard_registry.h"
#include "dashboard_product_form.h"
#include "dashboard_overview.h"

#include <QDateTime>
#include <QHash>
#include <QMainWindow>

class QTabWidget;
#include <QSet>
#include <QStringList>
#include <QVector>

class DashboardActivity;
class DashboardSearch;
class VerificationWorkspace;
class QCloseEvent;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QResizeEvent;
class QScrollArea;
class QToolButton;
class QSettings;
class QPoint;
class QSplitter;
class QStackedWidget;
class QTableView;
class QSortFilterProxyModel;
class DashboardRecordModel;
class DashboardStatus;
class QTextBrowser;

class Dashboard final : public QMainWindow {
    Q_OBJECT

public:
    Dashboard(DashboardConnection connection, QSettings &preferences, QWidget *parent = nullptr,
              QSettings *workspacePreferences = nullptr);
    void setStorageConfigurationHandler(const QString &script, std::function<bool(const QStringList &)> handler);
    void showSettingsWarning(const QString &message);

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    struct Record {
        QString id;
        QString title;
        QString state;
        QString revision;
        QJsonObject data;
    };

    enum class NoticeKind { Information, Success, Warning, Error };
    QString label(const char *english, const char *vietnamese) const;
    QString pageKey() const;
    bool usesRecords() const;
    bool hasConnection() const;
    QWidget *makeRecordWorkspace();
    void showPage(int index);
    QWidget *workspaceFor(const QString &key);
    void selectRepository(const WorkspaceRepository &repository);
    void navigate(const QString &query);
    void openSearchResult(const QString &route, const QString &id, const QString &highlight = {});
    void updateSearchContext();
    void openNotifications();
    bool queueNotification(const QString &message, const QString &route, const QString &detail = {});
    void observeRuns(const QJsonObject &observation);
    void installColumnMenu(QTableView *table, const QString &preference);
    void showColumnMenu(QTableView *table, const QString &preference, const QPoint &at);
    void updateChrome();
    void adaptLayout();
    void applyAppearance();
    bool showsCurrentDevelopment() const;
    void syncOverviewScope();
    void refreshOverviewCapabilities(bool force);
    void nextOverviewDiscovery();
    void cancelOverviewDiscovery(bool includeShared = false);
    void openOverviewLink(const OverviewLink &link);
    void cacheCapabilities(const QString &key, const QJsonObject &reply, const QString &error);
    DashboardActivity *visibleActivity() const;
    void refreshActivity(DashboardActivity *view, bool force, DashboardLoad loading);
    void applyConnection(const DashboardConnection &connection);
    void applyPreferences(bool vietnamese, bool automatic);
    bool hasActiveVerification() const;
    QString visibleQuery() const;
    QStringList visibleQueryGroup() const;
    bool refreshingVisibleQuery() const;
    void demoteSnapshotRefresh();
    void enqueueQuery(const QString &query, bool force = false, DashboardLoad loading = DashboardLoad::Background);
    void refresh(bool force = true, DashboardLoad loading = DashboardLoad::Foreground);
    void startBackgroundRefresh();
    void nextBackgroundRead();
    void requestNext();
    void stopRefresh();
    void receivePage(const QJsonObject &response, const QString &error);
    void renderPage();
    void readRecords();
    void retranslateArchiveTabs();
    void updateQualityEvidenceHeader(QWidget *content);
    bool pinnedArchiveReader() const;
    void fillRecords();
    void queueRecordFilter();
    void filterTasksInBackground();
    void updateTaskLoading();
    struct FilteredTasks {
        QList<int> indexes;
        QList<QStringList> rows;
    };
    static FilteredTasks filterTasks(const QVector<Record> &records, const QString &text, const QString &state, bool vietnamese);
    void displayRecords(QList<int> visible, QList<QStringList> rows = {});
    void selectRecord(int row);
    const Record *selectedRecord() const;
    void openRecord(const QString &highlight = {});
    void previewTaskOperation(const QString &query);
    void requestDetail(const QString &query, const QString &record, bool modal = false, const QString &highlight = {});
    void receiveDetail(const QJsonObject &response, const QString &error);
    void showNotice(const QString &message, NoticeKind kind = NoticeKind::Information,
                    const QString &route = {}, const QString &detail = {}, bool record = true);
    void positionToast();

    DashboardConnection connection_;
    QSettings &preferences_;
    QSettings &workspacePreferences_;
    CoreClient client_;
    CoreClient detailClient_;
    QTimer refreshTimer_;
    QTimer noticeTimer_;
    QHash<QString,QJsonObject> responses_;
    QStringList requests_;
    QSet<QString> foregroundRequests_;
    QHash<QString, qint64> observations_;
    QHash<QString, QString> queryErrors_;
    QString activeQuery_;
    QTimer backgroundTimer_;
    QStringList backgroundReads_;
    struct CapabilityObservation {
        QJsonObject reply;
        QString error;
        qint64 observedAt = 0, attemptedAt = 0;
    };
    QHash<QString, CapabilityObservation> discoveryCache_;
    QSet<QString> discoveryPending_;
    QSet<QString> overviewDiscoveryQueue_;
    QString overviewDiscoveryKey_;
    QPointer<DashboardProcess> overviewDiscovery_;
    QDateTime overviewRefreshStarted_;
    bool backgroundReadPending_ = false;
    QPointer<DashboardProcess> backgroundHistory_;
    unsigned workspaceGeneration_ = 0;
    QString recordsUnavailable_;
    QVector<Record> records_;
    QVector<int> visibleRecords_;
    QTimer taskFilterTimer_;
    quint64 taskFilterGeneration_ = 0;
    bool taskFiltering_ = false;
    bool taskFilterRunning_ = false;
    DashboardStatus *taskStatus_ = nullptr;
    QString selectedId_;
    QString inspectedId_;
    QString inspectedRevision_;
    QJsonObject inspectedData_;
    bool vietnamese_ = false;
    bool compact_ = false;
    DashboardAppearance appearance_;
    WorkspaceRepository target_;
    QHash<QString,QWidget *> workspaces_;
    RepositoryWorkspace *repositories_ = nullptr;
    Testing::ProductEditor *profileEditor_ = nullptr;
    ToolsWorkspace *tools_ = nullptr;
    DashboardActivity *activity_ = nullptr;
    DashboardActivity *reports_ = nullptr;
    DashboardActivity *overviewActivity_ = nullptr;
    QScrollArea *overviewPage_ = nullptr;
    QWidget *overviewToolbar_ = nullptr;
    QComboBox *overviewRepository_ = nullptr;
    QLabel *overviewSource_ = nullptr;
    QLabel *overviewUpdated_ = nullptr, *overviewDetails_ = nullptr;
    QToolButton *overviewCoverage_ = nullptr;
    QPushButton *overviewHistory_ = nullptr;
    QTimer overviewScopeTimer_;
    bool overviewScopeComplete_ = false;
    bool overviewMultipleRepositories_ = false;
    QList<WorkspaceRepository> overviewBindings_;
    QJsonObject overviewRevisions_;
    std::optional<DevelopmentOverview> renderedOverview_;
    DashboardSearch *search_ = nullptr;
    struct Notification { QString message, route, detail, time; };
    QList<Notification> notifications_;
    QHash<QString, QString> activeRuns_;
    int unreadNotifications_ = 0;
    QString pendingRecordRoute_, pendingRecordId_, pendingHighlight_, detailHighlight_;
    QTimer activityTimer_;
    QHash<QString,QString> pageFilters_, pageSelections_, pageStates_;
    struct ArchiveReaderLocation { QJsonObject response; QString id; int scroll = 0, listScroll = -1; };
    QHash<QString, ArchiveReaderLocation> archiveReaders_;
    QString previousPage_;
    QPushButton *searchButton_ = nullptr, *notificationButton_ = nullptr, *recordColumns_ = nullptr;
    bool light_ = true;
    bool inspectorHidden_ = false;
    bool detailModal_ = false;
    bool checkpointDetailPending_ = false;
    int fontSize_ = 10;

    QFrame *rail_;
    QLabel *brand_;
    QListWidget *navigation_;
    QLabel *heading_;
    QLabel *source_;
    QLabel *status_;
    QFrame *toast_ = nullptr;
    QLabel *toastTitle_ = nullptr, *toastMessage_ = nullptr;
    QPushButton *toastClose_ = nullptr;
    QPushButton *collapse_;
    QPushButton *refresh_;
    QStackedWidget *surface_ = nullptr;
    QScrollArea *dataPage_;
    DashboardSettings *settings_;
    QWidget *recordsPage_;
    QTabWidget *archiveTabs_ = nullptr;
    QSplitter *recordsSplit_ = nullptr;
    QStackedWidget *recordLists_;
    QLineEdit *filter_;
    QComboBox *stateFilter_, *documentSort_;
    QLabel *recordCount_, *archivePin_;
    QTableView *table_;
    DashboardRecordModel *recordModel_;
    QSortFilterProxyModel *recordProxy_;
    QHash<QString,QScrollArea *> snapshotPages_;
    QHash<QScrollArea *, QHash<QString, QJsonObject>> renderedSnapshots_;
    QHash<QScrollArea *, bool> renderedSnapshotLanguage_;
    QListWidget *documents_;
    QWidget *inspector_;
    QLabel *recordHeading_;
    QLabel *recordMeta_;
    QTextBrowser *detail_;
    QPushButton *related_;
    QPushButton *taskOperations_;
    QPushButton *inspectorToggle_;
};
