#pragma once
#include "dashboard_activity.h"
#include "dashboard_columns.h"
#include "dashboard_status.h"
#include "dashboard_typography.h"

#include "dashboard_workflow.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateEdit>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QCalendarWidget>
#include <QFrame>
#include <QHeaderView>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTextBrowser>
#include <QStyledItemDelegate>
#include <QStyleOptionComboBox>
#include <QStyleOptionViewItem>
#include <QResizeEvent>
#include <QRegularExpressionValidator>
#include <QLocale>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include "dashboard_icons.h"
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTextDocument>
#include <QStandardItemModel>
#include <QTableView>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QXmlStreamWriter>
#include <QWidgetAction>
#include <QtMath>
#include <algorithm>
#include <utility>

namespace {
constexpr int PageSize = 40;
constexpr int StateColumn = 2;
constexpr int RunIdColumn = 6;
constexpr int SortRole = Qt::UserRole + 1;
constexpr int TypeRole = Qt::UserRole + 2;

inline QString runKey(const QJsonObject &value)
{
    if (value.isEmpty()) return {};
    return value.value("repository").toString() + QChar(0) + value.value("runId").toString();
}

inline QDateTime activityTime(QString timestamp)
{
    // Qt rounds fractional seconds beyond milliseconds. Truncate before displaying UTC day boundaries.
    static const QRegularExpression excess(QStringLiteral("(\\.\\d{3})\\d+(?=Z|[+-])"));
    timestamp.replace(excess, QStringLiteral("\\1"));
    return QDateTime::fromString(timestamp, Qt::ISODateWithMs);
}

inline QString pretty(const QJsonObject &value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson());
}



QString summaryValue(const QJsonObject &run, const QString &key)
{
    const auto value = run.value(key);
    return value.isDouble() ? QString::number(value.toDouble(), 'g', 16) : value.toString();
}

}
