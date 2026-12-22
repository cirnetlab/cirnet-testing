#include "dashboard_cards.h"
#include "dashboard_activity.h"
#include "dashboard_icons.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QSettings>
#include <QScrollArea>
#include <QVBoxLayout>
#include <utility>

namespace {
const QStringList defaultOrder{"plans", "tests", "benchmark"};

int columnsFor(int width)
{
    return width >= 850 ? 3 : width >= 490 ? 2 : 1;
}
}

DashboardCards::DashboardCards(DashboardActivity *activity, QSettings &settings)
    : QWidget(activity), settings_(settings)
{
    setObjectName("dashboardCards");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    auto *controls = new QHBoxLayout;
    controls->addStretch();
    configure_ = new QPushButton;
    configure_->setObjectName("dashboardCardsConfigure");
    controls->addWidget(configure_);
    layout->addLayout(controls);
    scroller_ = new QScrollArea;
    scroller_->setObjectName("dashboardCardsScroll");
    scroller_->setWidgetResizable(true);
    scroller_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    scroller_->setFrameShape(QFrame::NoFrame);
    scroller_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *surface = new QWidget;
    surface->setObjectName("dashboardCardsSurface");
    grid_ = new QGridLayout(surface);
    grid_->setSizeConstraint(QLayout::SetMinimumSize);
    surface->installEventFilter(this);
    grid_->setContentsMargins(0, 0, 0, 0);
    grid_->setSpacing(8);
    grid_->setAlignment(Qt::AlignTop);
    scroller_->setWidget(surface);
    layout->addWidget(scroller_);

    const auto groups = QList<QPair<QString, QStringList>>{
        {"plans", {"activityPlans"}},
        {"tests", {"activitySummary", "activityChart"}},
        {"benchmark", {"benchmarkTrend"}}
    };
    auto *original = activity->contentLayout();
    for (const auto &[id, widgets] : groups) {
        auto *card = new QFrame(this);
        card->setObjectName("panel");
        card->setProperty("cardId", id);
        auto *content = new QVBoxLayout(card);
        content->setContentsMargins(13, 10, 13, 10);
        content->setSpacing(5);
        content->setAlignment(Qt::AlignTop);
        auto *title = new QLabel;
        title->setObjectName("panelTitle");
        title->setWordWrap(true);
        content->addWidget(title);
        for (const auto &name : widgets) {
            if (auto *entry = activity->findChild<QWidget *>(name)) {
                original->removeWidget(entry);
                content->addWidget(entry);
            }
        }
        content->addSpacing(3);
        auto *open = new QPushButton;
        open->setObjectName("dashboardCardOpen-" + id);
        open->setProperty("textAction", true);
        content->addWidget(open, 0, Qt::AlignLeft);
        connect(open, &QPushButton::clicked, this, [this, id] { if (drilledDown) drilledDown(id); });
        cards_.insert(id, {id, card, title, open});
    }
    original->insertWidget(0, this);
    const auto saved = settings_.value("workspace/dashboardCardOrder").toStringList();
    for (const auto &id : saved)
        if (cards_.contains(id) && !order_.contains(id)) order_ << id;
    for (const auto &id : defaultOrder)
        if (!order_.contains(id)) order_ << id;
    hidden_ = settings_.value("workspace/dashboardHiddenCards").toStringList();
    auto *menu = new QMenu(configure_);
    menu->setObjectName("dashboardCardsMenu");
    setDashboardDisclosureIcon(configure_, false);
    connect(configure_, &QPushButton::clicked, this, [this, menu] {
        if (menu->isVisible()) {
            menu->hide();
            return;
        }
        customize(*menu);
        const auto position = configure_->mapToGlobal(QPoint(configure_->width() - menu->sizeHint().width(),
                                                             configure_->height() + 4));
        menu->popup(position);
    });
    connect(menu, &QMenu::aboutToShow, this, [this] { setDashboardDisclosureIcon(configure_, true); });
    connect(menu, &QMenu::aboutToHide, this, [this] { setDashboardDisclosureIcon(configure_, false); });
    retranslate(false);
    arrange();
}

QString DashboardCards::text(const char *en, const char *vi) const
{
    return QString::fromUtf8(vietnamese_ ? vi : en);
}

QString DashboardCards::cardTitle(const QString &id) const
{
    if (id == "plans") return text("Plans and criteria", "Kế hoạch và tiêu chí");
    if (id == "tests") return text("Verification activity", "Hoạt động kiểm chứng");
    return text("Benchmark trend", "Xu hướng đo kiểm");
}

void DashboardCards::retranslate(bool vietnamese)
{
    vietnamese_ = vietnamese;
    configure_->setText(text("Customize cards", "Tùy chỉnh thẻ"));
    for (const auto &card : std::as_const(cards_)) {
        card.title->setText(cardTitle(card.id));
        card.open->setText(card.id == "plans" ? text("Open Roadmap", "Mở lộ trình")
            : card.id == "tests" ? text("Open test reports", "Mở báo cáo kiểm thử")
                                : text("Open benchmark reports", "Mở báo cáo đo kiểm"));
    }
}

void DashboardCards::arrange()
{
    while (auto *item = grid_->takeAt(0)) delete item;
    const int columns = columnsFor(width());
    int shown = 0;
    for (int i = 0; i < 3; ++i) grid_->setColumnStretch(i, i < columns ? 1 : 0);
    for (const auto &id : order_) {
        auto *widget = cards_.value(id).view;
        const bool visible = !hidden_.contains(id);
        widget->setVisible(visible);
        if (visible) {
            grid_->addWidget(widget, shown / columns, shown % columns);
            ++shown;
        }
    }
    scroller_->setVisible(shown > 0);
    fitHeight();
}

void DashboardCards::fitHeight()
{
    const int limit = columnsFor(width()) == 3 ? 232 : 192;
    const int preferred = grid_->hasHeightForWidth() ? grid_->heightForWidth(scroller_->viewport()->width())
                                                    : grid_->sizeHint().height();
    scroller_->setFixedHeight(qBound(0, preferred, limit));
}

bool DashboardCards::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == scroller_->widget() && event->type() == QEvent::LayoutRequest)
        fitHeight();
    return QWidget::eventFilter(watched, event);
}

void DashboardCards::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (columnsFor(event->oldSize().width()) != columnsFor(width())) arrange();
    else if (event->oldSize().width() != width()) fitHeight();
}

void DashboardCards::customize(QMenu &menu)
{
    menu.clear();
    for (const auto &id : std::as_const(order_)) {
        auto *card = menu.addMenu(cardTitle(id));
        card->setObjectName("dashboardCardOptions");
        card->setIcon(dashboardMenuIcon(DashboardGlyph::Layers, menu));
        auto *visible = card->addAction(text("Show card", "Hiện thẻ"));
        visible->setCheckable(true);
        visible->setChecked(!hidden_.contains(id));
        connect(visible, &QAction::toggled, this, [this, id](bool shown) {
            if (shown) hidden_.removeAll(id); else hidden_.append(id);
            settings_.setValue("workspace/dashboardHiddenCards", hidden_);
            arrange();
        });
        const int index = order_.indexOf(id);
        for (const int offset : {-1, 1}) {
            auto *move = card->addAction(dashboardMenuIcon(offset < 0 ? DashboardGlyph::MoveUp : DashboardGlyph::MoveDown, *card),
                offset < 0 ? text("Move earlier", "Đưa lên trước") : text("Move later", "Đưa ra sau"));
            const int next = index + offset;
            move->setEnabled(next >= 0 && next < order_.size());
            connect(move, &QAction::triggered, this, [this, index, next] {
                order_.move(index, next);
                settings_.setValue("workspace/dashboardCardOrder", order_);
                arrange();
            });
        }
    }
    menu.addSeparator();
    auto *reset = menu.addAction(dashboardMenuIcon(DashboardGlyph::Restore, menu), text("Reset cards", "Khôi phục thẻ"));
    connect(reset, &QAction::triggered, this, [this] {
        order_ = defaultOrder;
        hidden_.clear();
        settings_.remove("workspace/dashboardCardOrder");
        settings_.remove("workspace/dashboardHiddenCards");
        arrange();
    });
}
