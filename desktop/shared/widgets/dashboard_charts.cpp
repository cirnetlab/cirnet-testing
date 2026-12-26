#include "chart_values.h"
#include "dashboard_telemetry.h"
#include "dashboard_typography.h"
#include "dashboard_color_contrast.h"

#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QFontInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QDialog>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QLinearGradient>
#include <functional>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <limits>
#include <utility>
#include <QPolygonF>
#include <QResizeEvent>

namespace {

QColor outcomeColor(qsizetype i, const QPalette &palette) {
    const QColor colors[]{QColor("#2fb88a"), QColor("#ed6c7e"), QColor("#e8a84c"), palette.color(QPalette::Mid)};
    return colors[i % 4];
}

class OutcomeRing final : public QWidget {
public:
    OutcomeRing(QList<double> counts, bool vi, QWidget *parent)
        : QWidget(parent), counts_(std::move(counts)), vi_(vi) { setMinimumHeight(136); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const double total=std::accumulate(counts_.cbegin(),counts_.cend(),0.0);
        if (total<=0) return;
        const double side=qMin(qMin(height()-24.0,width()-24.0),156.0);
        if(side<10) return;
        const QRectF ring((width()-side)/2,(height()-side)/2,side,side);
        int start=90*16;
        for(qsizetype i=0;i<counts_.size();++i){
            const int span=int(std::round(-360*16*counts_.at(i)/total));
            if(span!=0){p.setPen(QPen(outcomeColor(i,palette()),14));p.drawArc(ring,start,span);}
            start+=span;
        }
        p.setPen(palette().color(QPalette::Text));
        QFont f=font(); f.setBold(true);p.setFont(f);
        p.drawText(ring.adjusted(0,0,0,-14),Qt::AlignCenter,number(total));
        p.setFont(font());p.drawText(ring.adjusted(0,20,0,0),Qt::AlignCenter,localized(vi_,"Total","Tổng"));
    }
private:
    QList<double> counts_;
    bool vi_;
};

class RangePlot final : public QWidget {
public:
    RangePlot(QList<QList<double>> ranges, QStringList labels, bool vi, QWidget *parent)
        : QWidget(parent), ranges_(std::move(ranges)), labels_(std::move(labels)), vi_(vi) {
        QFont chartFont = font();
        chartFont.setPixelSize(qMax(14, QFontInfo(chartFont).pixelSize()));
        setFont(chartFont);
        setMinimumHeight(228);
        setMouseTracking(true);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const QRectF graph = QRectF(rect()).adjusted(60, 22, -14, -43);
        double maximum = 0;
        for (const auto &range : ranges_) if (range.size() == 4 && valid(range.last())) maximum = qMax(maximum, range.last());
        if (ranges_.isEmpty() || graph.width() <= 0) return;
        maximum = maximum > 0 ? maximum : 1;
        const double step = graph.width() / ranges_.size();
        const auto y = [&](double v) { return graph.bottom() - v / maximum * graph.height(); };
        const QColor line = chartAccent(this);
        for (qsizetype i = 0; i < ranges_.size(); ++i) {
            const auto &r = ranges_.at(i);
            if (r.size() != 4 || !std::all_of(r.cbegin(), r.cend(), valid) || !std::is_sorted(r.cbegin(), r.cend())) continue;
            const double x = graph.left() + (i + .5) * step;
            const double w = qMin(26.0, step * .6);
            p.setPen(QPen(line, 2)); p.drawLine(QPointF(x, y(r[0])), QPointF(x, y(r[3])));
            auto fill = line; fill.setAlpha(95); p.setBrush(fill);
            p.drawRect(QRectF(x - w / 2, y(r[2]), w, qMax(1.0, y(r[1]) - y(r[2]))));
        }
        for (double value : {0.0, maximum/2, maximum}) {
            const double yy=y(value);
            p.setPen(QPen(palette().color(QPalette::Mid),1,Qt::DotLine));
            p.drawLine(QPointF(graph.left(),yy),QPointF(graph.right(),yy));
            p.setPen(palette().color(QPalette::Text));
            p.drawText(QRectF(0,yy-8,graph.left()-3,16),Qt::AlignRight|Qt::AlignVCenter,number(value));
        }
        p.setPen(QPen(palette().color(QPalette::Text),1.5));
        p.drawLine(graph.topLeft(),graph.bottomLeft());
        p.drawLine(graph.bottomLeft(),graph.bottomRight());
        p.drawText(QRectF(4,0,width()-8,20), Qt::AlignLeft|Qt::AlignVCenter,
                   localized(vi_,"Duration (ms)","Thời gian (ms)"));
        p.drawText(QRectF(4,graph.bottom()+26,width()-8,20), Qt::AlignCenter,
                   localized(vi_,"Saved run number","Số lượt đã lưu"));
        const int ticks=qMin<int>(int(ranges_.size()),qMax(1,int(graph.width()/54)));
        for (int t=0;t<ticks;++t) {
            const auto i=ticks==1?0:qsizetype(std::round(double(t)*(ranges_.size()-1)/(ticks-1)));
            const double x=graph.left()+(i+.5)*step;
            p.drawLine(QPointF(x,graph.bottom()),QPointF(x,graph.bottom()+5));
            p.drawText(QRectF(x-24,graph.bottom()+7,48,20),Qt::AlignCenter,QString("#%1").arg(i+1));
        }
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        const double plotWidth = width() - 74.0;
        if (ranges_.isEmpty() || plotWidth <= 0) return;
        const auto i = qBound<qsizetype>(0, qsizetype((event->position().x() - 60) / plotWidth * ranges_.size()), ranges_.size() - 1);
        const auto r = ranges_.at(i);
        if (r.size() != 4) return;
        QToolTip::showText(event->globalPosition().toPoint(), labels_.value(i) + QString("\nMin %1 · p50 %2 · p95 %3 · Max %4").arg(number(r[0]), number(r[1]), number(r[2]), number(r[3])), this);
    }
private:
    QList<QList<double>> ranges_;
    QStringList labels_;
    bool vi_;
};

QFrame *panel(const QString &title) {
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(9, 8, 9, 8);
    layout->setSpacing(5);
    layout->setAlignment(Qt::AlignTop);
    auto *label = new QLabel(title, frame);
    label->setObjectName("panelTitle"); label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    layout->addWidget(label);
    return frame;
}
}

DashboardTelemetryGrid::DashboardTelemetryGrid(bool vi, QWidget *parent)
    : QWidget(parent), vietnamese_(vi), grid_(new QGridLayout(this)) {
    grid_->setContentsMargins(0, 0, 0, 0); grid_->setSpacing(7);
    grid_->setSizeConstraint(QLayout::SetMinimumSize);
    grid_->setAlignment(Qt::AlignTop);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    grid_->setColumnStretch(0, 1); grid_->setColumnStretch(1, 1);
    setObjectName("verificationTelemetryGrid");
}
void DashboardTelemetryGrid::addPanel(QWidget *frame) {
    panels_.append(frame);
    grid_->addWidget(frame, count_ / columns_, count_ % columns_);
    ++count_;
    grid_->invalidate();
    updateGeometry();
}
void DashboardTelemetryGrid::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    const int width = event->size().width();
    arrange(width >= 1400 ? 3 : width >= 680 ? 2 : 1);
}
void DashboardTelemetryGrid::arrange(int columns) {
    if (columns_ == columns) return;
    columns_ = columns;
    for (auto *frame : panels_) grid_->removeWidget(frame);
    for (int column = 0; column < 4; ++column) grid_->setColumnStretch(column, column < columns_ ? 1 : 0);
    for (int i = 0; i < panels_.size(); ++i) grid_->addWidget(panels_.at(i), i / columns_, i % columns_);
    grid_->invalidate();
    grid_->activate();
    updateGeometry();
}
bool DashboardTelemetryGrid::addOutcome(const QString &title, const QList<double> &counts, const QStringList &labels) {
    if (counts.isEmpty() || counts.size() != labels.size() || !std::all_of(counts.cbegin(), counts.cend(), valid) || std::accumulate(counts.cbegin(), counts.cend(), 0.0) <= 0) return false;
    auto *frame=panel(title);
    auto *layout=static_cast<QVBoxLayout *>(frame->layout());
    layout->addWidget(new OutcomeRing(counts,vietnamese_,frame));
    const double total=std::accumulate(counts.cbegin(),counts.cend(),0.0);
    auto *legend=new QGridLayout;
    for(qsizetype i=0;i<counts.size();++i){
        auto *swatch=new QFrame(frame);swatch->setFixedSize(10,10);
        swatch->setStyleSheet("background:"+outcomeColor(i,frame->palette()).name()+"; border:0;");
        auto *label=new QLabel(labels.at(i)+"  "+number(counts.at(i))+" ("+QLocale().toString(counts.at(i)*100/total,'f',1)+"%)",frame);
        label->setWordWrap(true);legend->addWidget(swatch,i,0);legend->addWidget(label,i,1);
    }
    layout->addLayout(legend);
    addPanel(frame);return true;
}
bool DashboardTelemetryGrid::addRanges(const QString &title, const QList<QList<double>> &ranges, const QStringList &labels) {
    if (std::none_of(ranges.cbegin(), ranges.cend(), [](const auto &r) { return r.size() == 4 && std::all_of(r.cbegin(), r.cend(), valid) && std::is_sorted(r.cbegin(), r.cend()); })) return false;
    auto *frame=panel(title);
    auto *legend=new QLabel(localized(vietnamese_,"X · Saved run number | Y · Duration (ms) | Body · p50–p95 | Whiskers · Min–max",
        "X · Số lượt đã lưu | Y · Thời gian (ms) | Hộp · p50–p95 | Râu · Min–max"),frame);
    legend->setWordWrap(true);frame->layout()->addWidget(legend);
    frame->layout()->addWidget(new RangePlot(ranges,labels,vietnamese_,frame));addPanel(frame);return true;
}
