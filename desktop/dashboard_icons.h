#pragma once

#include <QIcon>
#include <QStyle>

class QAbstractButton;
class QWidget;

QIcon dashboardFeatureIcon(QStyle::StandardPixmap symbol, const QWidget *widget);

void setDashboardDisclosureIcon(QAbstractButton *button, bool expanded);
