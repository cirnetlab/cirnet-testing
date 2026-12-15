#pragma once

#include <QList>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QString>

class QHeaderView;
class QMenu;
class QMouseEvent;
class QSettings;
class QShortcut;
class QTableView;
class QWidget;

class DashboardColumns final : public QObject {
    Q_OBJECT

public:
    DashboardColumns(QTableView *table, QSettings &settings, const QString &key,
                     QList<int> preferred = {}, bool standaloneMenu = true);
    void addSizingActions(QMenu &menu);
    void useHostMenu();
    void fitContents();
    void resetWidths();

protected:
    bool eventFilter(QObject *target, QEvent *event) override;

private:
    bool handleMouse(QWidget *surface, const QMouseEvent *mouse);
    void invalidateContentWidths();
    void schedule();
    void allocate();
    void saveWidths();
    int visibleRowsHeight() const;
    int separatorAt(const QWidget *surface, const QPoint &point) const;
    int edgeOf(int logical) const;
    void updateGuide();
    void endResize();
    void fitColumn(int logical);

    QTableView *table_;
    QHeaderView *header_;
    QSettings &settings_;
    QString key_;
    QList<int> preferred_;
    QList<int> manual_;
    QList<int> contentWidths_;
    QPointer<QWidget> guide_;
    QPointer<QWidget> dragSurface_;
    QPointer<QWidget> hoverSurface_;
    QPoint hoverPoint_;
    QShortcut *shortcut_ = nullptr;
    int draggedColumn_ = -1;
    int lastResizedColumn_ = -1;
    int startX_ = 0;
    int startWidth_ = 0;
    bool pending_ = false;
    bool standaloneMenu_;
    bool applying_ = false;
};
