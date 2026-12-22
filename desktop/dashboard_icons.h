#pragma once

#include <QIcon>
#include <QStyle>

class QAbstractButton;
class QWidget;

enum class DashboardGlyph {
    Home = 0, Repository, Calendar, Progress, Checkpoint, History, Testing, Benchmark,
    Evidence, Book, Archive, Settings, Tools, Search,
    Warning = 18, Information, Pulse, Verified, Clock, Layers, Shield, List, Person, Chevron, Bell, Refresh,
    Open, Edit, Add, Trash, Remove, Restore, Save, Filter, Columns, Fit, MoveUp, MoveDown
};

QIcon dashboardOutlineIcon(DashboardGlyph glyph, const QColor &color);
QIcon dashboardMenuIcon(DashboardGlyph glyph, const QWidget &menu);
QIcon dashboardFeatureIcon(QStyle::StandardPixmap symbol, const QWidget *widget);

void setDashboardDisclosureIcon(QAbstractButton *button, bool expanded);
