#include "dashboard_typography.h"

#include <QAbstractItemView>
#include <QHelpEvent>
#include <QScreen>
#include <QStylePainter>
#include <QToolTip>
#include <QtMath>

int dashboardTextWidth(const QFontMetricsF &metrics, const QString &text)
{
    const auto bounds = metrics.boundingRect(text);
    return qCeil(qMax(metrics.horizontalAdvance(text), bounds.right()) - qMin(0.0, bounds.left()));
}

QString dashboardElidedText(const QFontMetricsF &metrics, const QString &text, int width)
{
    // Keep a fitting caption intact even when Qt rounds fractional advances differently while eliding.
    return dashboardTextWidth(metrics, text) <= width ? text : metrics.elidedText(text, Qt::ElideRight, width);
}

DashboardComboBox::DashboardComboBox(QWidget *parent) : QComboBox(parent)
{
    setMaxVisibleItems(8);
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

QRect DashboardComboBox::captionRect(const QStyleOptionComboBox &option) const
{
    auto field = style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, this);
    const auto arrow = style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, this);
    if (field.intersects(arrow)) {
        if (option.direction == Qt::RightToLeft) field.setLeft(arrow.right() + 1);
        else field.setRight(arrow.left() - 1);
    }
    return field.adjusted(2, 0, -2, 0);
}

QRect DashboardComboBox::textRect(const QStyleOptionComboBox &option, QRect field) const
{
    const int leading = option.currentIcon.isNull() ? 0 : option.iconSize.width() + 4;
    return option.direction == Qt::RightToLeft ? field.adjusted(0, 0, -leading, 0)
                                               : field.adjusted(leading, 0, 0, 0);
}

QSize DashboardComboBox::sizeHint() const
{
    ensurePolished();
    auto size = QComboBox::sizeHint();
    QStyleOptionComboBox option;
    initStyleOption(&option);
    option.rect = QRect(QPoint{}, size.expandedTo(QSize(320, 1)));
    const int chrome = option.rect.width() - textRect(option, captionRect(option)).width();
    const int preferredText = dashboardTextWidth(QFontMetricsF(font(), this), caption());
    size.setWidth(qMax(size.width(), preferredText + chrome));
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
    QStylePainter painter(this);
    painter.setFont(font());
    painter.drawComplexControl(QStyle::CC_ComboBox, option);
    const auto field = captionRect(option);
    painter.setClipRect(field);
    if (!option.currentIcon.isNull()) {
        const auto icon = QStyle::alignedRect(option.direction, Qt::AlignLeading | Qt::AlignVCenter,
                                              option.iconSize, field);
        option.currentIcon.paint(&painter, icon, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
    }
    const auto area = textRect(option, field);
    if (area.isEmpty()) return;
    const auto visible = dashboardElidedText(QFontMetricsF(painter.font(), this), caption(), area.width());
    const int alignment = int(QStyle::visualAlignment(option.direction, Qt::AlignLeading | Qt::AlignVCenter))
        | Qt::TextSingleLine;
    style()->drawItemText(&painter, area, alignment, option.palette, isEnabled(), visible,
                          currentIndex() < 0 ? QPalette::PlaceholderText : QPalette::ButtonText);
}

void DashboardComboBox::showPopup()
{
    auto *options = view();
    options->setTextElideMode(Qt::ElideRight);
    options->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    const int chrome = options->frameWidth() * 2 + style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, options);
    const int preferred = qMax(width(), options->sizeHintForColumn(modelColumn()) + chrome);
    options->setMinimumWidth(qMin(preferred, screen()->availableGeometry().width() - chrome));
    QComboBox::showPopup();
}

bool DashboardComboBox::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip && !isEditable()) {
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const auto text = caption();
        if (dashboardTextWidth(QFontMetricsF(font(), this), text) > textRect(option, captionRect(option)).width()) {
            const auto *help = static_cast<QHelpEvent *>(event);
            QToolTip::showText(help->globalPos(), QStringLiteral("<qt>%1</qt>").arg(text.toHtmlEscaped()), this, rect());
            return true;
        }
    }
    const bool handled = QComboBox::event(event);
    if (dashboardFontEvent(event->type())) updateGeometry();
    return handled;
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
