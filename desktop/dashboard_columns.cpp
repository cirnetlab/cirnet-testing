#include "dashboard_columns.h"

#include <QEvent>
#include <QHeaderView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QStyle>
#include <QTableView>
#include <QTimer>

#include <utility>

namespace {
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
        QPainter(this).fillRect(rect(), accent);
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

    header_->setStretchLastSection(false);
    header_->setSectionResizeMode(QHeaderView::Interactive);
    header_->setProperty("dashboardColumnGuides", true);
    header_->setMouseTracking(true);
    table_->viewport()->setMouseTracking(true);
    header_->viewport()->installEventFilter(this);
    table_->viewport()->installEventFilter(this);
    header_->installEventFilter(this);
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
        schedule();
    });
    connect(table_->model(), &QAbstractItemModel::headerDataChanged, this, [this](Qt::Orientation orientation) {
        if (orientation == Qt::Horizontal) schedule();
    });
    connect(table_->model(), &QAbstractItemModel::modelReset, this, &DashboardColumns::schedule);
    connect(header_, &QHeaderView::sectionResized, this, [this](int column, int, int width) {
        if (!applying_ && pointerDown_ && width > 0 && column < manual_.size()) {
            manual_[column] = width;
            resized_ = true;
            updateGuide();
        }
    });
    connect(header_, &QHeaderView::sectionMoved, this, &DashboardColumns::updateGuide);
    connect(table_->horizontalScrollBar(), &QScrollBar::valueChanged, this, &DashboardColumns::updateGuide);
    schedule();
}

bool DashboardColumns::eventFilter(QObject *target, QEvent *event)
{
    if (target == table_->viewport()) {
        if (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonDblClick || event->type() == QEvent::MouseButtonRelease) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const int x = qRound(mouse->position().x());
            if (draggedColumn_ >= 0) {
                if (event->type() == QEvent::MouseMove) {
                    const int delta = (x - startX_) * (header_->isRightToLeft() ? -1 : 1);
                    header_->resizeSection(draggedColumn_, qBound(header_->minimumSectionSize(), startWidth_ + delta,
                                                               header_->maximumSectionSize()));
                } else if (event->type() == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton) {
                    hoverX_ = table_->viewport()->rect().contains(mouse->position().toPoint()) ? x : -1;
                    endBodyResize();
                }
                return true;
            }
            const int logical = separatorAt(x);
            if (event->type() == QEvent::MouseMove && mouse->buttons() == Qt::NoButton) {
                hoverX_ = x;
                if (logical >= 0) table_->viewport()->setCursor(Qt::SplitHCursor);
                else table_->viewport()->unsetCursor();
                updateGuide();
            }
            if (logical >= 0 && mouse->button() == Qt::LeftButton) {
                if (event->type() == QEvent::MouseButtonDblClick) {
                    hoverX_ = x;
                    fitColumn(logical);
                    return true;
                }
                if (event->type() == QEvent::MouseButtonPress) {
                    draggedColumn_ = logical;
                    startX_ = x;
                    startWidth_ = header_->sectionSize(logical);
                    pointerDown_ = true;
                    table_->viewport()->grabMouse();
                    updateGuide();
                    return true;
                }
            }
        } else if (event->type() == QEvent::Hide
                   || (event->type() == QEvent::UngrabMouse && draggedColumn_ >= 0)
                   || (event->type() == QEvent::Leave && !pointerDown_)) {
            hoverX_ = -1;
            endBodyResize();
            table_->viewport()->unsetCursor();
            updateGuide();
        }
    }
    if (target == header_->viewport()) {
        if (event->type() == QEvent::MouseMove) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->buttons() == Qt::NoButton) {
                hoverX_ = qRound(mouse->position().x());
                updateGuide();
            }
        } else if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            hoverX_ = qRound(mouse->position().x());
            headerHandle_ = mouse->button() == Qt::LeftButton ? separatorAt(hoverX_) : -1;
            if (event->type() == QEvent::MouseButtonDblClick && headerHandle_ >= 0) {
                fitColumn(headerHandle_);
                return true;
            }
            pointerDown_ = headerHandle_ >= 0;
            updateGuide();
        } else if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::Hide
                   || (event->type() == QEvent::UngrabMouse && pointerDown_ && headerHandle_ >= 0)) {
            if (event->type() == QEvent::MouseButtonRelease) {
                const auto point = static_cast<QMouseEvent *>(event)->position().toPoint();
                hoverX_ = header_->viewport()->rect().contains(point) ? point.x() : -1;
            } else {
                hoverX_ = -1;
            }
            pointerDown_ = false;
            headerHandle_ = -1;
            if (resized_) saveWidths();
            resized_ = false;
            updateGuide();
            schedule();
        } else if (event->type() == QEvent::Leave && !pointerDown_) {
            hoverX_ = -1;
            updateGuide();
        }
    }
    if (event->type() == QEvent::Resize || event->type() == QEvent::Show
        || event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
        schedule();
    return QObject::eventFilter(target, event);
}

int DashboardColumns::edgeOf(int logical) const
{
    return header_->sectionViewportPosition(logical) + (header_->isRightToLeft() ? 0 : header_->sectionSize(logical));
}

int DashboardColumns::separatorAt(int x) const
{
    if (x < 0 || x >= table_->viewport()->width()) return -1;
    const int grip = qBound(3, header_->style()->pixelMetric(QStyle::PM_HeaderGripMargin, nullptr, header_), 6);
    int result = -1;
    int distance = grip + 1;
    for (const int point : {x - grip, x, x + grip}) {
        const int logical = header_->logicalIndexAt(point);
        if (logical < 0 || header_->sectionResizeMode(logical) != QHeaderView::Interactive) continue;
        const int edge = edgeOf(logical);
        if (edge <= 0 || edge > table_->viewport()->width()) continue;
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
    const int logical = draggedColumn_ >= 0 ? draggedColumn_ : (pointerDown_ ? headerHandle_ : separatorAt(hoverX_));
    const int x = logical >= 0 && logical < header_->count() && !header_->isSectionHidden(logical) ? edgeOf(logical) : -1;
    auto *viewport = table_->viewport();
    if (x <= 0 || x > viewport->width() || !viewport->isVisible()) {
        guide_->hide();
        return;
    }
    // A single guide crosses the header/body seam and covers the native grid line.
    const auto body = viewport->mapTo(table_, QPoint(x - 1, 0));
    const int top = header_->isVisible() ? header_->viewport()->mapTo(table_, QPoint(0, 0)).y() : body.y();
    guide_->setGeometry(body.x(), top, qMin(2, viewport->width() - x + 1), body.y() + viewport->height() - top);
    if (guide_->isHidden()) {
        guide_->raise();
        guide_->show();
    }
}

void DashboardColumns::endBodyResize()
{
    if (draggedColumn_ < 0) return;
    draggedColumn_ = -1;
    pointerDown_ = false;
    if (QWidget::mouseGrabber() == table_->viewport()) table_->viewport()->releaseMouse();
    if (resized_) saveWidths();
    resized_ = false;
    if (separatorAt(hoverX_) >= 0) table_->viewport()->setCursor(Qt::SplitHCursor);
    else table_->viewport()->unsetCursor();
    updateGuide();
    schedule();
}

void DashboardColumns::schedule()
{
    if (pending_ || applying_ || pointerDown_) return;
    pending_ = true;
    QTimer::singleShot(0, this, [this] {
        pending_ = false;
        if (!pointerDown_ && table_->isVisible()) allocate();
    });
}

void DashboardColumns::allocate()
{
    QList<int> visible, flexible;
    QList<int> widths(header_->count()), minima(header_->count());
    int total = 0;
    int reducible = 0;
    for (int column = 0; column < header_->count(); ++column) {
        if (header_->isSectionHidden(column)) continue;
        visible.append(column);
        minima[column] = qMax(header_->minimumSectionSize(), header_->sectionSizeHint(column) + 10);
        const int manual = manual_.value(column);
        if (manual > 0) {
            widths[column] = qMax(header_->minimumSectionSize(), manual);
        } else {
            flexible.append(column);
            widths[column] = qMax(minima[column], preferred_.value(column, header_->defaultSectionSize()));
            reducible += widths[column] - minima[column];
        }
        total += widths[column];
    }

    const int spare = table_->viewport()->width() - total;
    if (spare > 0 && !flexible.isEmpty()) {
        const auto &recipients = flexible;
        int weight = 0;
        for (int column : recipients) weight += widths[column];
        int remaining = spare;
        for (int column : recipients) {
            const int share = remaining * widths[column] / weight;
            weight -= widths[column];
            remaining -= share;
            widths[column] += share;
        }
    } else if (spare < 0 && reducible > 0) {
        int remaining = qMin(-spare, reducible);
        for (int column : flexible) {
            if (reducible == 0) break;
            const int capacity = widths[column] - minima[column];
            const int share = remaining * capacity / reducible;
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
    saveWidths();
    schedule();
}

void DashboardColumns::resetWidths()
{
    manual_.fill(0);
    settings_.remove(key_);
    schedule();
}

void DashboardColumns::useHostMenu()
{
    standaloneMenu_ = false;
    if (shortcut_) shortcut_->setEnabled(false);
}

void DashboardColumns::addSizingActions(QMenu &menu)
{
    const bool vi = settings_.value("vietnamese", false).toBool();
    menu.addAction(QString::fromUtf8(vi ? "Vừa với nội dung" : "Fit to Contents"), this, &DashboardColumns::fitContents);
    menu.addAction(QString::fromUtf8(vi ? "Đặt lại độ rộng cột" : "Reset Column Widths"), this, &DashboardColumns::resetWidths);
}

void DashboardColumns::saveWidths()
{
    QVariantList entries;
    for (int width : manual_) entries.append(width);
    settings_.setValue(key_, entries);
}
