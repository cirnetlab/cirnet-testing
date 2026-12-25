#include "dashboard_typography.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTimer>
#include <QTableView>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainterPath>
#include <QStyleOptionTab>
#include <QToolButton>
#include <QScreen>
#include <QStylePainter>
#include <QToolTip>
#include <QtMath>

namespace {

constexpr auto overlayScrollBarName = "dashboardOverlayScrollBar";

class DashboardOverlayScrollBar final : public QScrollBar {
public:
    explicit DashboardOverlayScrollBar(QAbstractScrollArea *area)
        : QScrollBar(Qt::Vertical, area), area_(area), source_(area->verticalScrollBar())
    {
        setObjectName(overlayScrollBarName);
        setFocusPolicy(source_->focusPolicy());
        setTracking(source_->hasTracking());
        setInvertedAppearance(source_->invertedAppearance());
        setInvertedControls(source_->invertedControls());
        // Keep Qt's model-facing scrollbar and its wheel, keyboard and scrollTo behavior.
        // A styled peer paints over the viewport without reserving a header gutter.
        area_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area_->viewport()->installEventFilter(this);
        area_->installEventFilter(this);
        connect(source_, &QScrollBar::rangeChanged, this, [this] { scheduleLayout(); });
        connect(source_, &QScrollBar::valueChanged, this, [this](int value) {
            const QSignalBlocker blocker(this);
            setValue(value);
            scheduleLayout();
        });
        connect(this, &QScrollBar::valueChanged, source_, &QScrollBar::setValue);
        connect(this, &QScrollBar::sliderPressed, source_, [source = source_] { source->setSliderDown(true); });
        connect(this, &QScrollBar::sliderReleased, source_, [source = source_] { source->setSliderDown(false); });
        hide();
        scheduleLayout();
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::Move:
        case QEvent::Resize:
        case QEvent::Show:
        case QEvent::StyleChange:
        case QEvent::LayoutDirectionChange:
            scheduleLayout();
            break;
        default:
            break;
        }
        return false;
    }

private:
    void scheduleLayout()
    {
        if (layoutPending_) return;
        layoutPending_ = true;
        QTimer::singleShot(0, this, [this] {
            layoutPending_ = false;
            const QSignalBlocker blocker(this);
            setSingleStep(source_->singleStep());
            setPageStep(source_->pageStep());
            setRange(source_->minimum(), source_->maximum());
            setValue(source_->value());
            const QRect viewport = area_->viewport()->geometry();
            const int extent = sizeHint().width();
            const int left = area_->isRightToLeft() ? viewport.left() : viewport.right() - extent + 1;
            setGeometry(left, viewport.top(), extent, viewport.height());
            setVisible(maximum() > minimum() && !viewport.isEmpty());
            raise();
        });
    }

    QAbstractScrollArea *area_;
    QScrollBar *source_;
    bool layoutPending_ = false;
};

constexpr auto tableHoverPosition = "dashboardTableHoverPosition";

class DashboardTableHover final : public QObject {
public:
    explicit DashboardTableHover(QTableView *table) : QObject(table), table_(table)
    {
        table_->viewport()->setMouseTracking(true);
        table_->viewport()->installEventFilter(this);
        connect(table_->verticalScrollBar(), &QScrollBar::valueChanged, table_->viewport(),
                qOverload<>(&QWidget::update));
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::Enter:
            setPosition(static_cast<QEnterEvent *>(event)->position().toPoint());
            break;
        case QEvent::MouseMove:
            setPosition(static_cast<QMouseEvent *>(event)->position().toPoint());
            break;
        case QEvent::Leave:
        case QEvent::Hide:
            setPosition(QPoint(-1, -1));
            break;
        default:
            break;
        }
        return false;
    }

private:
    void setPosition(const QPoint &position)
    {
        const auto previous = table_->property(tableHoverPosition);
        const int oldRow = previous.isValid() ? table_->rowAt(previous.toPoint().y()) : -1;
        const int newRow = table_->rowAt(position.y());
        table_->setProperty(tableHoverPosition, position);
        if (oldRow == newRow) return;
        auto *viewport = table_->viewport();
        for (const int row : {oldRow, newRow}) {
            if (row >= 0)
                viewport->update(0, table_->rowViewportPosition(row), viewport->width(), table_->rowHeight(row));
        }
    }

    QTableView *table_;
};

} // namespace

void enableDashboardTableRowHover(QTableView *table, DashboardTableRowDelegate *delegate)
{
    table->setItemDelegate(delegate ? delegate : new DashboardTableRowDelegate(table));
    new DashboardTableHover(table);
    enableDashboardOverlayScrollBar(table);
}

void DashboardTableRowDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const
{
    QStyledItemDelegate::initStyleOption(option, index);
    const auto *table = qobject_cast<const QTableView *>(option->widget);
    if (!table) return;
    const auto position = table->property(tableHoverPosition);
    const bool hovered = position.isValid() && table->viewport()->rect().contains(position.toPoint())
        && table->rowAt(position.toPoint().y()) == index.row();
    option->state.setFlag(QStyle::State_MouseOver, hovered);
}

QScrollBar *dashboardVerticalScrollBar(QAbstractScrollArea *area)
{
    if (auto *overlay = area->findChild<QScrollBar *>(overlayScrollBarName, Qt::FindDirectChildrenOnly))
        return overlay;
    return area->verticalScrollBar();
}

void enableDashboardOverlayScrollBar(QAbstractScrollArea *area)
{
    if (dashboardVerticalScrollBar(area) == area->verticalScrollBar())
        new DashboardOverlayScrollBar(area);
}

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

DashboardTabBar::DashboardTabBar(QWidget *parent) : QTabBar(parent)
{
    setDrawBase(false);
    setExpanding(false);
    setUsesScrollButtons(true);
    setElideMode(Qt::ElideNone);
    setIconSize(QSize(16, 16));
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAttribute(Qt::WA_Hover);
}

void DashboardTabBar::setTabGlyph(int index, DashboardGlyph glyph)
{
    setTabData(index, static_cast<int>(glyph));
    setTabIcon(index, dashboardMenuIcon(glyph, *this));
}

void DashboardTabBar::setDensityHeight(int height)
{
    if (densityHeight_ == height) return;
    densityHeight_ = height;
    updateGeometry();
    update();
}

int DashboardTabBar::barHeight() const
{
    return qMax(densityHeight_, fontMetrics().height() + 12);
}

QSize DashboardTabBar::sizeHint() const
{
    return {QTabBar::sizeHint().width(), barHeight()};
}

QSize DashboardTabBar::minimumSizeHint() const
{
    return {QTabBar::minimumSizeHint().width(), barHeight()};
}

QSize DashboardTabBar::tabSizeHint(int index) const
{
    const auto label = tabText(index);
    auto selectedFont = font();
    selectedFont.setWeight(QFont::DemiBold);
    constexpr int textFlags = Qt::TextSingleLine | Qt::TextShowMnemonic;
    const int labelWidth = qMax(fontMetrics().size(textFlags, label).width(),
                                 QFontMetrics(selectedFont).size(textFlags, label).width());
    const int iconWidth = tabIcon(index).isNull() ? 0 : iconSize().width() + 8;
    return {labelWidth + iconWidth + 28, barHeight()};
}

QSize DashboardTabBar::minimumTabSizeHint(int index) const
{
    return tabSizeHint(index);
}

void DashboardTabBar::focusInEvent(QFocusEvent *event)
{
    keyboardFocus_ = event->reason() != Qt::MouseFocusReason;
    QTabBar::focusInEvent(event);
    update();
}

void DashboardTabBar::mousePressEvent(QMouseEvent *event)
{
    keyboardFocus_ = false;
    QTabBar::mousePressEvent(event);
    update();
}

void DashboardTabBar::keyPressEvent(QKeyEvent *event)
{
    keyboardFocus_ = true;
    QTabBar::keyPressEvent(event);
    update();
}

void DashboardTabBar::paintEvent(QPaintEvent *)
{
    const auto colors = palette();
    const auto surface = surfaceFill_.isValid() ? surfaceFill_ : colors.color(QPalette::AlternateBase);
    const auto divider = dividerInk_.isValid() ? dividerInk_ : colors.color(QPalette::Mid);
    const auto accent = accentInk_.isValid() ? accentInk_ : colors.color(QPalette::Highlight);
    const auto muted = mutedInk_.isValid() ? mutedInk_ : colors.color(QPalette::WindowText);
    const auto hover = hoverFill_.isValid() ? hoverFill_ : surface;
    QPainter painter(this);
    QPainterPath background;
    background.addRoundedRect(QRectF(rect()), 6, 6);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillPath(background, surface);
    painter.setClipPath(background);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.fillRect(QRect(0, height() - 1, width(), 1), divider);

    // Qt owns overflow geometry and hit testing. Keep tab content clear of its scroll controls.
    QRegion tabRegion(rect());
    for (auto *button : findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly))
        if (button->isVisible()) tabRegion -= button->geometry();
    painter.setClipRegion(tabRegion, Qt::IntersectClip);

    for (int index = 0; index < count(); ++index) {
        const auto tab = tabRect(index);
        if (tab.isEmpty() || !tabRegion.intersects(tab)) continue;
        QStyleOptionTab option;
        initStyleOption(&option, index);
        const bool selected = index == currentIndex();
        const bool enabled = option.state.testFlag(QStyle::State_Enabled);
        const auto ink = !enabled ? colors.color(QPalette::Disabled, QPalette::WindowText) : selected ? accent : muted;
        if (enabled && option.state.testFlag(QStyle::State_MouseOver))
            painter.fillRect(tab.adjusted(0, 0, 0, -1), hover);
        if (selected) {
            const int underline = hasFocus() && keyboardFocus_ ? 4 : 2;
            painter.fillRect(QRect(tab.left(), height() - underline, tab.width(), underline), accent);
        }
        auto labelArea = tab.adjusted(14, 0, -14, -2);
        if (!option.icon.isNull()) {
            const auto iconArea = QStyle::alignedRect(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter,
                                                       iconSize(), labelArea);
            const auto glyph = tabData(index);
            const auto icon = glyph.isValid() ? dashboardOutlineIcon(static_cast<DashboardGlyph>(glyph.toInt()), ink)
                                               : option.icon;
            icon.paint(&painter, iconArea, Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
            const int inset = iconSize().width() + 8;
            labelArea = layoutDirection() == Qt::RightToLeft ? labelArea.adjusted(0, 0, -inset, 0)
                                                               : labelArea.adjusted(inset, 0, 0, 0);
        }
        auto labelFont = font();
        if (selected) labelFont.setWeight(QFont::DemiBold);
        painter.setFont(labelFont);
        painter.setPen(ink);
        painter.drawText(labelArea, int(QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter))
                                    | Qt::TextSingleLine | Qt::TextShowMnemonic, tabText(index));
    }
}

DashboardTabWidget::DashboardTabWidget(QWidget *parent) : QTabWidget(parent)
{
    setTabBar(new DashboardTabBar(this));
    setDocumentMode(true);
}

DashboardTabBar *DashboardTabWidget::navigationBar() const
{
    return static_cast<DashboardTabBar *>(tabBar());
}

int DashboardTabWidget::addNavigationTab(QWidget *page, const QString &label, DashboardGlyph glyph)
{
    const int index = addTab(page, label);
    navigationBar()->setTabGlyph(index, glyph);
    return index;
}

void DashboardTabWidget::initStyleOption(QStyleOptionTabWidgetFrame *option) const
{
    QTabWidget::initStyleOption(option);
    option->tabBarSize.setWidth(qMax(0, contentsRect().width() - qMax(0, option->leftCornerWidgetSize.width())
                                    - qMax(0, option->rightCornerWidgetSize.width())));
}

namespace {

constexpr int splitterHandleWidth = 12;

class DashboardSplitHandle final : public QSplitterHandle {
public:
    DashboardSplitHandle(Qt::Orientation orientation, QSplitter *parent)
        : QSplitterHandle(orientation, parent)
    {
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tr("Resize panels"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!dragging_ && !hovered_) return;
        constexpr int breadth = 5;
        const int length = orientation() == Qt::Horizontal ? height() : width();
        const QSize size = orientation() == Qt::Horizontal ? QSize(breadth, length) : QSize(length, breadth);
        const QRectF grip(QPointF((width() - size.width()) / 2.0, (height() - size.height()) / 2.0), size);
        auto ink = palette().color(QPalette::Highlight);
        if (dragging_) ink = ink.lighter(125);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawRoundedRect(grip, breadth / 2.0, breadth / 2.0);
    }

    bool event(QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::Enter:
            hovered_ = true;
            update();
            break;
        case QEvent::Leave:
            hovered_ = false;
            update();
            break;
        case QEvent::Hide:
            hovered_ = false;
            [[fallthrough]];
        case QEvent::UngrabMouse:
            dragging_ = false;
            update();
            break;
        default:
            break;
        }
        return QSplitterHandle::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            dragging_ = true;
            update();
        }
        QSplitterHandle::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        QSplitterHandle::mouseReleaseEvent(event);
        if (event->button() == Qt::LeftButton) {
            dragging_ = false;
            hovered_ = rect().contains(event->position().toPoint());
            update();
        }
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const bool horizontal = orientation() == Qt::Horizontal;
        const int previous = horizontal ? Qt::Key_Left : Qt::Key_Up;
        const int next = horizontal ? Qt::Key_Right : Qt::Key_Down;
        if (event->key() != previous && event->key() != next) {
            QSplitterHandle::keyPressEvent(event);
            return;
        }
        const int direction = event->key() == previous ? -1 : 1;
        moveSplitter((horizontal ? x() : y()) + direction * (event->modifiers() & Qt::ShiftModifier ? 32 : 8));
        event->accept();
    }

private:
    bool hovered_ = false;
    bool dragging_ = false;
};

}

DashboardSplitter::DashboardSplitter(Qt::Orientation orientation, QWidget *parent)
    : QSplitter(orientation, parent)
{
    setHandleWidth(splitterHandleWidth);
}

bool DashboardSplitter::restoreState(const QByteArray &state)
{
    const bool restored = QSplitter::restoreState(state);
    // Older preferences may include the former visual width alongside pane sizes.
    setHandleWidth(splitterHandleWidth);
    return restored;
}

QSplitterHandle *DashboardSplitter::createHandle()
{
    return new DashboardSplitHandle(orientation(), this);
}

DashboardDisclosure::DashboardDisclosure(const char *name)
{
    setObjectName(name);
    setProperty("dashboardDisclosure", true);
    setCheckable(true);
    setFocusPolicy(Qt::StrongFocus);
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setDashboardDisclosureIcon(this, false);
    connect(this, &QToolButton::toggled, this, [this](bool expanded) {
        setDashboardDisclosureIcon(this, expanded);
    });
}

void DashboardDisclosure::setContent(QWidget *content)
{
    content->setVisible(isChecked());
    connect(this, &QToolButton::toggled, content, &QWidget::setVisible);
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
