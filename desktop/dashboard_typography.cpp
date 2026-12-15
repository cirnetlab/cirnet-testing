#include "dashboard_typography.h"

#include <QAbstractItemView>
#include <QHelpEvent>
#include <QScreen>
#include <QStylePainter>
#include <QToolTip>

DashboardComboBox::DashboardComboBox(QWidget *parent) : QComboBox(parent)
{
    setSizeAdjustPolicy(AdjustToMinimumContentsLengthWithIcon);
    setMinimumContentsLength(6);
    connect(this, &QComboBox::currentTextChanged, this, &QWidget::updateGeometry);
    connect(model(), &QAbstractItemModel::dataChanged, this, &QWidget::updateGeometry);
    connect(model(), &QAbstractItemModel::rowsInserted, this, &QWidget::updateGeometry);
    connect(model(), &QAbstractItemModel::rowsRemoved, this, &QWidget::updateGeometry);
    connect(model(), &QAbstractItemModel::modelReset, this, &QWidget::updateGeometry);
}

QString DashboardComboBox::caption() const
{
    return currentIndex() >= 0 || isEditable() ? currentText() : placeholderText();
}

int DashboardComboBox::textWidth(const QStyleOptionComboBox &option) const
{
    const auto field = style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, this);
    const int iconWidth = option.currentIcon.isNull() ? 0 : option.iconSize.width() + 4;
    return qMax(0, field.width() - iconWidth - 4);
}

QSize DashboardComboBox::sizeHint() const
{
    auto size = QComboBox::sizeHint();
    QStyleOptionComboBox option;
    initStyleOption(&option);
    option.rect = QRect(QPoint{}, size.expandedTo(QSize(320, 1)));
    const auto metrics = fontMetrics();
    const int preferredText = qMin(metrics.horizontalAdvance(caption()), 42 * metrics.averageCharWidth());
    size.setWidth(qMax(size.width(), preferredText + option.rect.width() - textWidth(option)));
    return size;
}

void DashboardComboBox::paintEvent(QPaintEvent *event)
{
    if (isEditable()) {
        QComboBox::paintEvent(event);
        return;
    }
    QStyleOptionComboBox option;
    initStyleOption(&option);
    if (currentIndex() < 0)
        option.palette.setBrush(QPalette::ButtonText, option.palette.placeholderText());
    QStylePainter painter(this);
    painter.drawComplexControl(QStyle::CC_ComboBox, option);
    option.currentText = fontMetrics().elidedText(caption(), Qt::ElideRight, textWidth(option));
    painter.drawControl(QStyle::CE_ComboBoxLabel, option);
}

void DashboardComboBox::showPopup()
{
    auto *options = view();
    options->setTextElideMode(Qt::ElideRight);
    const int chrome = options->frameWidth() * 2 + style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, options);
    const int preferred = qMax(width(), options->sizeHintForColumn(modelColumn()) + chrome);
    options->setMinimumWidth(qMin(preferred, screen()->availableGeometry().width() - chrome));
    QComboBox::showPopup();
}

bool DashboardComboBox::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip && !isEditable() && toolTip().isEmpty()) {
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const auto text = caption();
        if (fontMetrics().horizontalAdvance(text) > textWidth(option)) {
            const auto *help = static_cast<QHelpEvent *>(event);
            QToolTip::showText(help->globalPos(), QStringLiteral("<qt>%1</qt>").arg(text.toHtmlEscaped()), this, rect());
            return true;
        }
    }
    return QComboBox::event(event);
}

DashboardControlRow::DashboardControlRow(QWidget *parent) : QLayout(parent)
{
    setContentsMargins(0, 0, 0, 0);
    setSpacing(6);
}

DashboardControlRow::~DashboardControlRow()
{
    while (auto *item = takeAt(0)) delete item;
}

void DashboardControlRow::addItem(QLayoutItem *item)
{
    entries_.append({item, 0});
    invalidate();
}

void DashboardControlRow::addWidget(QWidget *widget, int stretch)
{
    insertWidget(count(), widget, stretch);
}

void DashboardControlRow::insertWidget(int index, QWidget *widget, int stretch)
{
    addChildWidget(widget);
    entries_.insert(qBound(0, index, count()), {new QWidgetItem(widget), stretch});
    invalidate();
}

void DashboardControlRow::addStretch(int stretch)
{
    entries_.append({new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Fixed), stretch});
    invalidate();
}

int DashboardControlRow::count() const { return entries_.size(); }

QLayoutItem *DashboardControlRow::itemAt(int index) const { return entries_.value(index).item; }

QLayoutItem *DashboardControlRow::takeAt(int index)
{
    if (index < 0 || index >= count()) return nullptr;
    auto *item = entries_.takeAt(index).item;
    invalidate();
    return item;
}

QSize DashboardControlRow::measure(bool minimum) const
{
    QSize result(0, 0);
    int visible = 0;
    for (const auto &entry : entries_) {
        if (entry.item->isEmpty()) continue;
        const auto size = minimum ? entry.item->minimumSize() : entry.item->sizeHint();
        result.setWidth(minimum ? qMax(result.width(), size.width()) : result.width() + size.width());
        result.setHeight(qMax(result.height(), size.height()));
        ++visible;
    }
    if (!minimum) result.rwidth() += qMax(0, visible - 1) * spacing();
    const auto margins = contentsMargins();
    return result + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
}

QSize DashboardControlRow::sizeHint() const { return measure(false); }
QSize DashboardControlRow::minimumSize() const { return measure(true); }
Qt::Orientations DashboardControlRow::expandingDirections() const { return Qt::Horizontal; }
bool DashboardControlRow::hasHeightForWidth() const { return true; }
int DashboardControlRow::heightForWidth(int width) const { return arrange(QRect(0, 0, width, 0), false); }
int DashboardControlRow::minimumHeightForWidth(int width) const { return heightForWidth(width); }

void DashboardControlRow::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    arrange(rect, true);
}

int DashboardControlRow::arrange(const QRect &bounds, bool place) const
{
    struct Cell { Entry entry; QSize size; };
    QList<Cell> row;
    const auto area = bounds.marginsRemoved(contentsMargins());
    const auto direction = parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight;
    const int available = qMax(0, area.width());
    const int gap = spacing();
    int used = 0;
    int y = area.y();
    const auto finish = [&] {
        int stretch = 0;
        for (const auto &cell : row) stretch += cell.entry.stretch;
        int spare = qMax(0, available - used);
        int height = 0;
        for (auto &cell : row) {
            if (cell.entry.stretch > 0) {
                const int extra = qMin(cell.entry.item->maximumSize().width() - cell.size.width(),
                                       spare * cell.entry.stretch / stretch);
                cell.size.rwidth() += extra;
                spare -= extra;
                stretch -= cell.entry.stretch;
            }
            if (cell.entry.item->hasHeightForWidth())
                cell.size.setHeight(cell.entry.item->heightForWidth(cell.size.width()));
            height = qMax(height, cell.size.height());
        }
        if (place) {
            int x = area.x();
            for (const auto &cell : row) {
                const QRect rect(QPoint(x, y + (height - cell.size.height()) / 2), cell.size);
                cell.entry.item->setGeometry(QStyle::visualRect(direction, area, rect));
                x += cell.size.width() + gap;
            }
        }
        if (height > 0) y += height + gap;
        row.clear();
        used = 0;
    };
    for (const auto &entry : entries_) {
        if (entry.item->isEmpty() && entry.stretch == 0) continue;
        if (entry.item->isEmpty() && entry.item->widget()) continue;
        auto size = entry.item->sizeHint().expandedTo(entry.item->minimumSize());
        size.setWidth(qMin(size.width(), available));
        if (!row.isEmpty() && used + gap + size.width() > available) finish();
        used += size.width() + (row.isEmpty() ? 0 : gap);
        row.append({entry, size});
    }
    finish();
    return (y == area.y() ? 0 : y - area.y() - gap) + contentsMargins().top() + contentsMargins().bottom();
}
