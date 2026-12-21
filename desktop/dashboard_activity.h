#pragma once

#include "core_client.h"

#include <QWidget>
#include <QHash>
#include <QJsonArray>
#include <functional>

class QComboBox;
class QDateEdit;
class QLabel;
class DashboardStatus;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSettings;
class QStandardItemModel;
class QTableView;
class QTimer;
class QVBoxLayout;

class DashboardActivity final : public QWidget {
public:
    enum class Mode { Reports, Monitor, Overview };
    DashboardActivity(DashboardConnection source, QSettings &preferences, bool vietnamese, Mode mode, QWidget *parent);
    QVBoxLayout *contentLayout() const { return contentLayout_; }
    void setRepository(const QString &path, const QString &revision);
    void setOverviewScope(const QString &path, const QString &revision, const QJsonObject &revisions);
    void setRepositoryChoices(const QStringList &paths);
    void retranslate(bool vietnamese);
    void refresh(DashboardLoad loading = DashboardLoad::Foreground);
    void refreshIfStale(int seconds = 30, DashboardLoad loading = DashboardLoad::Background);
    bool reuseObservation(const DashboardActivity &other);
    bool sharesObservation(const DashboardActivity &other) const;
    bool loadingObservation() const { return readingActivity_; }
    QJsonObject observation() const { return stale_ ? QJsonObject{} : observation_; }
    const QJsonObject &lastObservation() const { return observation_; }
    bool observationStale() const { return stale_; }
    QString observationError() const { return observationError_; }
    void expireObservation();
    void setPlanObservation(const QJsonObject &observation);
    void focusRun(const QString &runId, const QString &repository = {});
    void focusWorkload(const QString &kind, const QVariantMap &sourceFilters);
    QVariantMap currentFilters() const;
    void setReturnToDashboard(bool enabled);
    std::function<void()> returnToDashboard;

    std::function<void(QJsonObject)> runActivated;
    std::function<void(QJsonObject)> runObservation;
    std::function<void()> observationChanged;

private:
    QString text(const char *en, const char *vi) const;
    QString preferencesKey(const char *key) const;
    QVariantMap requestFilters() const;
    QJsonObject selected() const;
    QJsonArray selectedRuns() const;
    void drawRuns(const QJsonArray &runs);
    void command(const QString &action);
    void exportSelection();
    void filtersChanged();
    bool interactiveBusy() const;
    void cancelActivityRead();
    void showColumnsMenu(const QPoint &position);
    void applySavedFilters();
    void applyFilters(const QVariantMap &filters);
    void updateBaseline();
    void updateActions();

    DashboardConnection source_, target_;
    QSettings &preferences_;
    bool vietnamese_, monitor_, overview_, busy_ = false, queued_ = false;
    int offset_ = 0, nextOffset_ = -1;
    unsigned observationGeneration_ = 0;
    qint64 observedAt_ = 0;
    unsigned requestedGeneration_ = 0;
    bool readingActivity_ = false;
    QPointer<DashboardProcess> activityRead_;
    bool stale_ = false, drawing_ = false, inspectFocusedRun_ = false;
    QString exactRun_, displayedRun_;
    QJsonArray runs_;
    QJsonObject aggregate_;
    QJsonObject overviewRevisions_;
    QHash<QByteArray, QPair<QJsonObject, qint64>> overviewCache_;
    QJsonObject observation_;
    QString observationError_;
    QVBoxLayout *contentLayout_;
    DashboardStatus *state_;
    QLabel *summary_, *plans_ = nullptr, *benchmarkTrend_ = nullptr;
    QLabel *emptyTitle_ = nullptr;
    QLabel *emptyHelp_ = nullptr;
    QLineEdit *search_;
    QComboBox *kind_, *verdict_, *period_, *baseline_ = nullptr, *repositoryFilter_;
    QDateEdit *from_, *to_;
    QWidget *customDates_;
    QStringList registeredRepositories_, repositories_;
    QPushButton *refresh_, *previous_, *next_, *inspect_ = nullptr, *export_ = nullptr, *compare_ = nullptr;
    QPushButton *columns_, *views_, *copy_ = nullptr, *back_ = nullptr;
    QTableView *table_;
    QStandardItemModel *model_;
    QTimer *debounce_;
    QPlainTextEdit *detail_ = nullptr;
    QWidget *chart_ = nullptr;
};
