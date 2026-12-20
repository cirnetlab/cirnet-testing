#pragma once

#include <QList>
#include <QStringList>
#include <QWidget>

class QGridLayout;
class QResizeEvent;

struct DashboardMetricSeries {
    QString title;
    QString unit;
    QList<double> values;
    QStringList labels;
    QList<double> correlation;
    QString correlationTitle;
    QString observationTitle;
    QString description;
    QString valueTitle;
};

// A grid of independently selectable, interactive charts. Missing values stay missing.
class DashboardTelemetryGrid : public QWidget {
public:
    explicit DashboardTelemetryGrid(bool vietnamese, QWidget *parent = nullptr);
    bool addSeries(const DashboardMetricSeries &series, const QString &defaultStyle = "line",
                   const QString &objectName = {});
    bool addOutcome(const QString &title, const QList<double> &counts, const QStringList &labels);
    bool addRanges(const QString &title, const QList<QList<double>> &ranges, const QStringList &labels);
    bool isEmpty() const { return count_ == 0; }
protected:
    void resizeEvent(QResizeEvent *event) override;
private:
    void addPanel(QWidget *panel);
    void arrange(int columns);
    bool vietnamese_;
    QGridLayout *grid_;
    QList<QWidget *> panels_;
    int count_ = 0;
    int columns_ = 2;
};
