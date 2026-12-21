#pragma once

#include <QIcon>
#include <QStyle>

class QAbstractButton;
class QWidget;

enum class DashboardGlyph {
    Home = 0, Repository, Calendar, Progress, Checkpoint, History, Testing, Benchmark,
    Evidence, Book, Archive, Settings, Tools, Search,
    Warning = 18, Information, Pulse, Verified, Clock, Layers, Shield, List, Person, Chevron, Bell, Refresh
};

QIcon dashboardOutlineIcon(DashboardGlyph glyph, const QColor &color);
QIcon dashboardFeatureIcon(QStyle::StandardPixmap symbol, const QWidget *widget);

void setDashboardDisclosureIcon(QAbstractButton *button, bool expanded);
