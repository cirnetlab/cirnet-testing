#include "dashboard_status.h"

#include <QEvent>
#include <QAbstractItemView>
#include <QHeaderView>
#include <QPainter>
#include <QStyle>
#include <QTableView>

namespace {
constexpr int indicatorSize = 14;
constexpr int statusInset = 22;
constexpr int revealDelayMs = 140;

class LoadingPlaceholder final : public QWidget {
public:
    explicit LoadingPlaceholder(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        setObjectName("dashboardLoadingPlaceholder");
        hide();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto color = palette().color(QPalette::Text);
        color.setAlpha(28);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        if (const auto *table = qobject_cast<QTableView *>(parentWidget()->parentWidget())) {
            const auto *header = table->horizontalHeader();
            const int spacing = table->verticalHeader()->defaultSectionSize();
            const int barHeight = qBound(6, spacing / 3, 11);
            for (int row = 0; row < 3 && (row + 1) * spacing <= height(); ++row) {
                for (int visual = 0; visual < header->count(); ++visual) {
                    const int column = header->logicalIndex(visual);
                    if (header->isSectionHidden(column)) continue;
                    const int left = header->sectionViewportPosition(column) + 12;
                    const int section = header->sectionSize(column);
                    if (left > width() || left + section < 0 || section <= 24) continue;
                    const qreal length = (section - 24) * (row == 1 ? .55 : .72);
                    painter.drawRoundedRect(QRectF(left, row * spacing + (spacing - barHeight) / 2,
                                                   length, barHeight), 3, 3);
                }
            }
            return;
        }
        const auto available = qMax(0, width() - 36);
        const int rowHeight = qMax(7, fontMetrics().height() / 2);
        int y = 16;
        for (const qreal fraction : {.65, .48, .57}) {
            if (y + rowHeight > height()) break;
            painter.drawRoundedRect(QRectF(18, y, available * fraction, rowHeight), 4, 4);
            y += rowHeight + 8;
        }
    }
};
}

DashboardStatus::DashboardStatus(const char *name)
{
    setObjectName(name);
    setTextFormat(Qt::PlainText);
    setTextInteractionFlags(Qt::TextSelectableByMouse);
    setWordWrap(true);
    setContentsMargins(statusInset, 0, 0, 0);
    auto policy = sizePolicy();
    policy.setHorizontalPolicy(QSizePolicy::Ignored);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    setProperty("statusState", "idle");
    reveal_.setSingleShot(true);
    connect(&reveal_, &QTimer::timeout, this, [this] {
        revealed_ = true;
        updateMotion();
    });
    frame_.setInterval(32);
    connect(&frame_, &QTimer::timeout, this, qOverload<>(&QWidget::update));
}

DashboardStatus::~DashboardStatus()
{
    delete placeholder_;
}

void DashboardStatus::setStatus(State state, const QString &message, bool showPlaceholder)
{
    if (state_ == state && text() == message && showPlaceholder_ == showPlaceholder) return;
    const auto animates = [](State value) { return value == State::Loading || value == State::Refreshing; };
    const bool starting = animates(state) && !animates(state_);
    state_ = state;
    setText(message);
    setToolTip(message);
    setAccessibleDescription(message);
    static constexpr const char *states[]{"idle", "loading", "success", "empty", "error", "refreshing", "cancelled", "stale"};
    setProperty("statusState", QString::fromLatin1(states[static_cast<int>(state)]));
    showPlaceholder_ = state == State::Loading && showPlaceholder;
    if (starting) reveal_.start(revealDelayMs);
    if (!animates(state)) {
        reveal_.stop();
        revealed_ = false;
    }
    updateMotion();
}

void DashboardStatus::attachPlaceholder(QWidget *viewport)
{
    delete placeholder_;
    placeholder_ = new LoadingPlaceholder(viewport);
    placeholder_->setGeometry(viewport->rect());
    viewport->installEventFilter(this);
}

QSize DashboardStatus::sizeHint() const
{
    return {statusInset, qMax(indicatorSize, fontMetrics().lineSpacing() * 2 + 2)};
}

QSize DashboardStatus::minimumSizeHint() const { return sizeHint(); }
int DashboardStatus::heightForWidth(int width) const
{
    return qMax(sizeHint().height(), QLabel::heightForWidth(width));
}

bool DashboardStatus::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && placeholder_ && watched == placeholder_->parentWidget())
        placeholder_->setGeometry(placeholder_->parentWidget()->rect());
    if (event->type() == QEvent::WindowStateChange && watched == window()) updateMotion();
    return QLabel::eventFilter(watched, event);
}

void DashboardStatus::showEvent(QShowEvent *event)
{
    QLabel::showEvent(event);
    window()->installEventFilter(this);
    updateMotion();
}

void DashboardStatus::hideEvent(QHideEvent *event)
{
    QLabel::hideEvent(event);
    frame_.stop();
    if (placeholder_) placeholder_->hide();
}

void DashboardStatus::updateMotion()
{
    const bool visible = revealed_ && isVisible() && !window()->isMinimized();
    if (placeholder_) {
        placeholder_->setVisible(visible && showPlaceholder_);
        if (placeholder_->isVisible()) placeholder_->raise();
    }
    if (visible && style()->styleHint(QStyle::SH_Widget_Animate, nullptr, this)) {
        if (!frame_.isActive()) {
            elapsed_.restart();
            frame_.start();
        }
    } else {
        frame_.stop();
    }
    update();
}

void DashboardStatus::paintEvent(QPaintEvent *event)
{
    QLabel::paintEvent(event);
    if (!revealed_) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto *theme = window()->parentWidget() ? window()->parentWidget()->window() : window();
    const auto accent = theme->palette().color(QPalette::Highlight);
    auto track = accent;
    track.setAlpha(45);
    const QRectF ring(1, (height() - indicatorSize) / 2., indicatorSize - 2, indicatorSize - 2);
    painter.setPen(QPen(track, 1.6));
    painter.drawEllipse(ring);
    painter.setPen(QPen(accent, 1.6, Qt::SolidLine, Qt::RoundCap));
    const int angle = frame_.isActive() ? int((elapsed_.elapsed() % 760) * 5760 / 760) : 0;
    painter.drawArc(ring, 1440 - angle, -126 * 16);
}
