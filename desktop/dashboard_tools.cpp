#include "dashboard_tools.h"
#include <QResizeEvent>
#include <QPainter>
#include <QStyledItemDelegate>

namespace DashboardTools {

class StatusDelegate final : public DashboardTableRowDelegate {
public:
    using DashboardTableRowDelegate::DashboardTableRowDelegate;

    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        DashboardTableRowDelegate::initStyleOption(option, index);
        const auto *model = static_cast<const ToolFilter *>(index.model());
        const int state = model->flagsAt(model->mapToSource(index).row());
        QPixmap marker(24, 24);
        marker.fill(Qt::transparent);
        QPainter painter(&marker);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(state & ToolFilter::Detected ? QColor("#159675")
                         : state & ToolFilter::Attention ? QColor("#d48718") : QColor("#8293a7"));
        painter.drawEllipse(3, 3, 18, 18);
        painter.end();
        option->icon = QIcon(marker);
        option->decorationSize = QSize(12, 12);
        option->features |= QStyleOptionViewItem::HasDecoration;
    }
};

void installStatusIndicators(QTableView *table)
{
    table->setItemDelegateForColumn(2, new StatusDelegate(table));
}

AdaptiveSplit::AdaptiveSplit(const char *name, int threshold)
    : DashboardSplitter(Qt::Horizontal), threshold_(threshold)
{
    setObjectName(name);
    setChildrenCollapsible(false);
}

void AdaptiveSplit::resizeEvent(QResizeEvent *event)
{
    const auto direction = event->size().width() < threshold_ ? Qt::Vertical : Qt::Horizontal;
    if (orientation() != direction)
        setOrientation(direction);
    QSplitter::resizeEvent(event);
}

void ToolFilter::setCriteria(int status, const QString &query)
{
    status_ = status;
    query_ = query.trimmed();
    invalidate();
}

void ToolFilter::setMetadata(QStringList paths, QList<int> flags)
{
    paths_ = std::move(paths);
    flags_ = std::move(flags);
    invalidate();
}

bool ToolFilter::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    if (status_ && !(flags_.value(row) & status_)) return false;
    if (query_.isEmpty() || paths_.value(row).contains(query_, Qt::CaseInsensitive)) return true;
    for (int i = 0; i < sourceModel()->columnCount(); ++i)
        if (sourceModel()->index(row, i, parent).data().toString().contains(query_, Qt::CaseInsensitive))
            return true;
    return false;
}

}
