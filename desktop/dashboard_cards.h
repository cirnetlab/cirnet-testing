#pragma once

#include <QHash>
#include <QStringList>
#include <QWidget>
#include <functional>

class QGridLayout;
class QLabel;
class QMenu;
class QPushButton;
class QResizeEvent;
class QSettings;
class QScrollArea;
class DashboardActivity;

class DashboardCards final : public QWidget {
public:
    DashboardCards(DashboardActivity *activity, QSettings &settings);
    void retranslate(bool vietnamese);

    std::function<void(QString)> drilledDown;

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Card {
        QString id;
        QWidget *view;
        QLabel *title;
        QPushButton *open;
    };

    QString text(const char *en, const char *vi) const;
    QString cardTitle(const QString &id) const;
    void arrange();
    void fitHeight();
    void customize(QMenu &menu);

    QSettings &settings_;
    QHash<QString, Card> cards_;
    QStringList order_, hidden_;
    bool vietnamese_ = false;
    QPushButton *configure_;
    QGridLayout *grid_;
    QScrollArea *scroller_;
};
