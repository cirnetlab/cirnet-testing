#include "dashboard_columns.h"

#include <QEvent>
#include <QHeaderView>
#include <QMenu>
#include "dashboard_icons.h"
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QStyle>
#include <QStyleOption>
#include <QTableView>
#include <QTimer>
#include <QToolTip>

#include <utility>

namespace {
constexpr int AutomaticFitRows = 64;

class ColumnResizeGuide final : public QWidget {
public:
    explicit ColumnResizeGuide(QWidget *parent) : QWidget(parent)
    {
        setObjectName("dashboardColumnGuide");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_OpaquePaintEvent);
        hide();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        auto accent = palette().color(QPalette::Highlight);
        accent.setAlpha(255);
        QPainter painter(this);
        painter.fillRect(rect(), accent);
        QStyleOption option;
        option.initFrom(this);
        style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, this);
    }
};
}

DashboardColumns::DashboardColumns(QTableView *table, QSettings &settings, const QString &key,
                                   QList<int> preferred, bool standaloneMenu)
    : QObject(table), table_(table), header_(table->horizontalHeader()), settings_(settings),
      key_(key), preferred_(std::move(preferred)), guide_(new ColumnResizeGuide(table)), standaloneMenu_(standaloneMenu)
{
    for (const auto &width : settings_.value(key_).toList())
        manual_.append(qBound(0, width.toInt(), 10000));
    manual_.resize(header_->count());
    lastResizedColumn_ = settings_.value(key_ + "/lastResized", -1).toInt();
    contentWidths_.fill(-1, header_->count());

    header_->setStretchLastSection(false);
    header_->setResizeContentsPrecision(AutomaticFitRows);
    // The shared controller handles all pointer resizing on both surfaces.
    header_->setSectionResizeMode(QHeaderView::Fixed);
    for (auto *surface : {header_->viewport(), table_->viewport()}) {
        surface->setMouseTracking(true);
        surface->installEventFilter(this);
    }
    header_->installEventFilter(this);
    table_->installEventFilter(this);
    if (standaloneMenu) {
        header_->setContextMenuPolicy(Qt::CustomContextMenu);
        const auto open = [this](const QPoint &at) {
            if (!standaloneMenu_) return;
            QMenu menu(table_);
            addSizingActions(menu);
            menu.exec(at);
        };
        connect(header_, &QHeaderView::customContextMenuRequested, this, [this, open](const QPoint &point) {
            open(header_->mapToGlobal(point));
        });
        shortcut_ = new QShortcut(QKeySequence("Alt+C"), table_);
        shortcut_->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut_, &QShortcut::activated, this, [this, open] {
            open(header_->mapToGlobal(QPoint(0, header_->height())));
        });
    }

    connect(header_, &QHeaderView::geometriesChanged, this, &DashboardColumns::schedule);
    connect(header_, &QHeaderView::sectionCountChanged, this, [this](int, int count) {
        manual_.resize(count);
        invalidateContentWidths();
    });
    connect(table_->model(), &QAbstractItemModel::headerDataChanged, this, [this](Qt::Orientation orientation) {
        if (orientation == Qt::Horizontal) schedule();
    });
    auto *model = table_->model();
    connect(model, &QAbstractItemModel::modelReset, this, &DashboardColumns::invalidateContentWidths);
    connect(model, &QAbstractItemModel::layoutChanged, this, &DashboardColumns::invalidateContentWidths);
    connect(model, &QAbstractItemModel::rowsInserted, this, &DashboardColumns::invalidateContentWidths);
    connect(model, &QAbstractItemModel::rowsRemoved, this, &DashboardColumns::invalidateContentWidths);
    connect(model, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &first, const QModelIndex &last) {
        for (int column = qMax(0, first.column()); column <= last.column() && column < contentWidths_.size(); ++column)
            contentWidths_[column] = -1;
        schedule();
    });
    connect(header_, &QHeaderView::sectionResized, this, [this] {
        if (applying_) return;
        updateGuide();
        schedule();
    });
    connect(header_, &QHeaderView::sectionMoved, this, [this] {
        updateGuide();
        schedule();
    });
    connect(table_->horizontalScrollBar(), &QScrollBar::valueChanged, this, &DashboardColumns::updateGuide);
    auto *rows = table_->verticalHeader();
    connect(rows, &QHeaderView::sectionCountChanged, this, &DashboardColumns::updateGuide);
    connect(rows, &QHeaderView::sectionResized, this, &DashboardColumns::updateGuide);
    connect(rows, &QHeaderView::geometriesChanged, this, &DashboardColumns::updateGuide);
    connect(table_->verticalScrollBar(), &QScrollBar::valueChanged, this, &DashboardColumns::updateGuide);
    schedule();
}

bool DashboardColumns::eventFilter(QObject *target, QEvent *event)
{
    auto *body = table_->viewport();
    auto *headerSurface = header_->viewport();
    const auto type = event->type();
    if (type == QEvent::ToolTip) {
        const auto global = static_cast<QHelpEvent *>(event)->globalPos();
        const auto overSeparator = [this, global](QWidget *surface) {
            return separatorAt(surface, surface->mapFromGlobal(global)) >= 0;
        };
        if (dragSurface_ || overSeparator(headerSurface) || overSeparator(body)) {
            QToolTip::hideText();
            return true;
        }
    }
    if (type == QEvent::ContextMenu && dragSurface_) return true;
    if (target == body || target == headerSurface) {
        auto *surface = static_cast<QWidget *>(target);
        if (type == QEvent::MouseMove || type == QEvent::MouseButtonPress
            || type == QEvent::MouseButtonDblClick || type == QEvent::MouseButtonRelease)
            return handleMouse(surface, static_cast<QMouseEvent *>(event));

        if (dragSurface_ == surface && (type == QEvent::Hide || type == QEvent::UngrabMouse)) {
            hoverSurface_.clear();
            surface->unsetCursor();
            endResize();
        } else if (!dragSurface_ && hoverSurface_ == surface && (type == QEvent::Leave || type == QEvent::Hide)) {
            hoverSurface_.clear();
            surface->unsetCursor();
            updateGuide();
        }
    }
    if (type == QEvent::FontChange || type == QEvent::StyleChange)
        invalidateContentWidths();
    else if (type == QEvent::Resize || type == QEvent::Show)
        schedule();
    return QObject::eventFilter(target, event);
}

bool DashboardColumns::handleMouse(QWidget *surface, const QMouseEvent *mouse)
{
    const auto type = mouse->type();
    const auto global = mouse->globalPosition().toPoint();
    if (dragSurface_) {
        if (type == QEvent::MouseMove) {
            const int delta = (global.x() - startX_) * (header_->isRightToLeft() ? -1 : 1);
            header_->resizeSection(draggedColumn_, qBound(header_->minimumSectionSize(), startWidth_ + delta,
                                                         header_->maximumSectionSize()));
        } else if (type == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton) {
            hoverPoint_ = dragSurface_->mapFromGlobal(global);
            endResize();
        }
        return true;
    }

    const bool hover = type == QEvent::MouseMove && mouse->buttons() == Qt::NoButton;
    const bool leftPress = (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick)
        && mouse->button() == Qt::LeftButton;
    if (!hover && !leftPress) return false;

    if (hoverSurface_ && hoverSurface_ != surface && hoverSurface_->cursor().shape() == Qt::SplitHCursor)
        hoverSurface_->unsetCursor();
    hoverSurface_ = surface;
    hoverPoint_ = mouse->position().toPoint();
    const int logical = separatorAt(surface, hoverPoint_);
    if (hover || logical < 0) {
        updateGuide();
        return logical >= 0 && surface == header_->viewport();
    }
    if (type == QEvent::MouseButtonDblClick) {
        fitColumn(logical);
    } else {
        draggedColumn_ = logical;
        dragSurface_ = surface;
        startX_ = global.x();
        startWidth_ = header_->sectionSize(logical);
        QToolTip::hideText();
        surface->grabMouse(Qt::SplitHCursor);
        updateGuide();
    }
    return true;
}

int DashboardColumns::edgeOf(int logical) const
{
    return header_->sectionViewportPosition(logical) + (header_->isRightToLeft() ? 0 : header_->sectionSize(logical));
}

int DashboardColumns::visibleRowsHeight() const
{
    const auto *rows = table_->verticalHeader();
    return qBound(0, rows->length() - rows->offset(), table_->viewport()->height());
}

int DashboardColumns::separatorAt(const QWidget *surface, const QPoint &point) const
{
    if (!surface || !surface->isVisible() || !surface->rect().contains(point)) return -1;
    const auto *viewport = table_->viewport();
    const int x = point.x();
    if (x >= viewport->width() || (surface == viewport && point.y() >= visibleRowsHeight())) return -1;
    const int grip = qBound(3, header_->style()->pixelMetric(QStyle::PM_HeaderGripMargin, nullptr, header_), 6);
    int result = -1;
    int distance = grip + 1;
    for (const int probe : {x - grip, x, x + grip}) {
        const int logical = header_->logicalIndexAt(probe);
        if (logical < 0) continue;
        const int edge = edgeOf(logical);
        if (edge <= 0 || edge > viewport->width()) continue;
        const int candidate = qAbs(edge - x);
        if (candidate < distance) {
            result = logical;
            distance = candidate;
        }
    }
    return result;
}

void DashboardColumns::updateGuide()
{
    if (!guide_) return;
    const int logical = dragSurface_ ? draggedColumn_ : separatorAt(hoverSurface_, hoverPoint_);
    if (!dragSurface_ && hoverSurface_) {
        const auto cursor = hoverSurface_->cursor().shape();
        if (logical >= 0 && cursor != Qt::SplitHCursor) hoverSurface_->setCursor(Qt::SplitHCursor);
        else if (logical < 0 && cursor == Qt::SplitHCursor) hoverSurface_->unsetCursor();
    }
    const int x = logical >= 0 && logical < header_->count() && !header_->isSectionHidden(logical) ? edgeOf(logical) : -1;
    auto *viewport = table_->viewport();
    if (x <= 0 || x > viewport->width() || !viewport->isVisible()) {
        guide_->hide();
        return;
    }
    // Cover the header seam and visible row grid without painting into the blank viewport.
    const auto body = viewport->mapTo(table_, QPoint(x - 1, 0));
    const int top = header_->isVisible() ? header_->viewport()->mapTo(table_, QPoint(0, 0)).y() : body.y();
    const int height = body.y() + visibleRowsHeight() - top;
    if (height <= 0) {
        guide_->hide();
        return;
    }
    guide_->setGeometry(body.x(), top, qMin(2, viewport->width() - x + 1), height);
    if (guide_->isHidden()) {
        QToolTip::hideText();
        guide_->raise();
        guide_->show();
    }
}

void DashboardColumns::endResize()
{
    const int width = header_->sectionSize(draggedColumn_);
    if (width > 0 && width != startWidth_ && draggedColumn_ < manual_.size()) {
        manual_[draggedColumn_] = width;
        lastResizedColumn_ = draggedColumn_;
        saveWidths();
    }
    auto *surface = dragSurface_.data();
    dragSurface_.clear();
    draggedColumn_ = -1;
    if (QWidget::mouseGrabber() == surface) surface->releaseMouse();
    updateGuide();
    schedule();
}

void DashboardColumns::invalidateContentWidths()
{
    contentWidths_.fill(-1, header_->count());
    schedule();
}

void DashboardColumns::schedule()
{
    if (pending_ || applying_ || dragSurface_) return;
    pending_ = true;
    QTimer::singleShot(0, this, [this] {
        pending_ = false;
        if (!dragSurface_ && table_->isVisible()) allocate();
    });
}

void DashboardColumns::allocate()
{
    QList<int> visible, flexible;
    QList<int> widths(header_->count()), minima(header_->count()), weights(header_->count());
    int total = 0;
    int reducible = 0;
    int flexibleWeight = 0;
    // Use the view's delegate-based measurement, including fonts, icons and cell size hints.
    const QAbstractItemView *view = table_;
    for (int visual = 0; visual < header_->count(); ++visual) {
        const int column = header_->logicalIndex(visual);
        if (header_->isSectionHidden(column)) continue;
        visible.append(column);
        minima[column] = qMax(header_->minimumSectionSize(), header_->sectionSizeHint(column) + 10);
        const int manual = manual_.value(column);
        if (manual > 0) {
            widths[column] = qMax(header_->minimumSectionSize(), manual);
        } else {
            flexible.append(column);
            if (contentWidths_[column] < 0) contentWidths_[column] = qMax(0, view->sizeHintForColumn(column));
            widths[column] = qMax(minima[column], contentWidths_[column]);
            weights[column] = qMax(widths[column], preferred_.value(column, header_->defaultSectionSize()));
            flexibleWeight += weights[column];
            reducible += widths[column] - minima[column];
        }
        total += widths[column];
    }

    const int spare = table_->viewport()->width() - total;
    if (spare > 0 && flexibleWeight > 0) {
        int remaining = spare;
        for (int column : flexible) {
            const int share = qint64(remaining) * weights[column] / flexibleWeight;
            flexibleWeight -= weights[column];
            remaining -= share;
            widths[column] += share;
        }
    } else if (spare > 0 && !visible.isEmpty()) {
        // All visible columns have saved widths. Fill the viewport without overriding
        // those preferences or visually undoing the most recent drag.
        int fill = visible.last();
        if (fill == lastResizedColumn_ && visible.size() > 1) fill = visible.at(visible.size() - 2);
        widths[fill] += spare;
    } else if (spare < 0 && reducible > 0) {
        int remaining = qMin(-spare, reducible);
        for (int column : flexible) {
            if (reducible == 0) break;
            const int capacity = widths[column] - minima[column];
            const int share = qint64(remaining) * capacity / reducible;
            remaining -= share;
            reducible -= capacity;
            widths[column] -= share;
        }
    }

    applying_ = true;
    for (int column : visible) {
        if (header_->sectionSize(column) != widths[column])
            header_->resizeSection(column, widths[column]);
    }
    applying_ = false;
    updateGuide();
}

void DashboardColumns::fitContents()
{
    const int precision = header_->resizeContentsPrecision();
    header_->setResizeContentsPrecision(-1);
    applying_ = true;
    table_->resizeColumnsToContents();
    applying_ = false;
    header_->setResizeContentsPrecision(precision);
    for (int column = 0; column < header_->count(); ++column) {
        if (!header_->isSectionHidden(column))
            manual_[column] = qMax(header_->sectionSize(column), header_->sectionSizeHint(column) + 10);
    }
    lastResizedColumn_ = -1;
    saveWidths();
    schedule();
}

void DashboardColumns::fitColumn(int logical)
{
    const int precision = header_->resizeContentsPrecision();
    header_->setResizeContentsPrecision(-1);
    applying_ = true;
    table_->resizeColumnToContents(logical);
    applying_ = false;
    header_->setResizeContentsPrecision(precision);
    manual_[logical] = qMax(header_->sectionSize(logical), header_->sectionSizeHint(logical) + 10);
    lastResizedColumn_ = logical;
    saveWidths();
    schedule();
}

void DashboardColumns::resetWidths()
{
    manual_.fill(0);
    lastResizedColumn_ = -1;
    settings_.remove(key_);
    schedule();
}

void DashboardColumns::useHostMenu()
{
    // The host may have restored a header state that enabled native resizing.
    header_->setStretchLastSection(false);
    header_->setResizeContentsPrecision(AutomaticFitRows);
    header_->setSectionResizeMode(QHeaderView::Fixed);
    standaloneMenu_ = false;
    if (shortcut_) shortcut_->setEnabled(false);
}

void DashboardColumns::addSizingActions(QMenu &menu)
{
    const bool vi = settings_.value("vietnamese", false).toBool();
    menu.addAction(dashboardMenuIcon(DashboardGlyph::Fit, menu), QString::fromUtf8(vi ? "Vừa với nội dung" : "Fit to Contents"), this, &DashboardColumns::fitContents);
    menu.addAction(dashboardMenuIcon(DashboardGlyph::Restore, menu), QString::fromUtf8(vi ? "Đặt lại độ rộng cột" : "Reset Column Widths"), this, &DashboardColumns::resetWidths);
}

void DashboardColumns::saveWidths()
{
    QVariantList entries;
    for (int width : manual_) entries.append(width);
    settings_.setValue(key_, entries);
    settings_.setValue(key_ + "/lastResized", lastResizedColumn_);
}
