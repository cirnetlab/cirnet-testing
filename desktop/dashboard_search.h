#pragma once

#include "core_client.h"

#include <QHash>
#include <QSet>
#include <QWidget>
#include <functional>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTimer;

class DashboardSearch final : public QWidget {
public:
    DashboardSearch(QPushButton *anchor, QWidget *parent);
    void setContext(const DashboardConnection &source, const DashboardConnection &target);
    void setPages(const QList<QPair<QString, QString>> &pages, bool vietnamese);
    void observePlans(const QJsonObject &observation);
    void observeCatalog(const QString &query, const QJsonObject &response);
    void open();

    std::function<void(QString, QString, QString)> activated;
    std::function<void()> dismissed;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Match {
        QString route, id, title, extra, snippet, highlight;
    };

    void fitPanel();
    void search();
    void rebuild();
    void finish(int row);
    void dismiss();
    void cancelRunLookup();
    void readSource(const QString &query, const QJsonObject &reply, const QString &error);
    QString text(const char *en, const char *vi) const;

    DashboardConnection source_, target_;
    QList<QPair<QString, QString>> pageNames_;
    QList<Match> pages_, plans_, runs_, matches_;
    QHash<QString, QList<Match>> catalog_;
    QList<QPair<Match, QString>> documents_;
    QHash<QString, CoreClient *> readers_;
    QSet<QString> prepared_, pending_, unavailable_;
    QPointer<DashboardProcess> runLookup_;
    QPointer<DashboardProcess> documentProjection_;
    QString observedRunTerm_;
    bool runUnavailable_ = false, documentSearchLimited_ = false;
    int indexedReferences_ = -1, totalReferences_ = -1;
    bool vietnamese_ = false;
    QPushButton *anchor_;
    QLineEdit *query_;
    QListWidget *results_;
    QLabel *title_;
    QLabel *feedback_;
    QPushButton *close_;
    QTimer *debounce_;
};
