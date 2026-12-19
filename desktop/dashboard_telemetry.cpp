#include "dashboard_telemetry.h"

#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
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

bool valid(double value) { return std::isfinite(value) && value >= 0; }
QString number(double value) { return valid(value) ? QLocale().toString(value, 'g', 6) : QStringLiteral("—"); }
QString localized(bool vi, const char *en, const char *vn) { return QString::fromUtf8(vi ? vn : en); }
QList<double> sortedValues(const QList<double> &values) {
    QList<double> sorted;
    for (double value : values) if (valid(value)) sorted.append(value);
    std::sort(sorted.begin(), sorted.end());
    return sorted;
}
double quantile(const QList<double> &sorted, double fraction) {
    if (sorted.isEmpty()) return 0;
    const double position = (sorted.size() - 1) * fraction;
    const qsizetype low = qsizetype(std::floor(position));
    const qsizetype high = qsizetype(std::ceil(position));
    return sorted.at(low) + (sorted.at(high) - sorted.at(low)) * (position - low);
}

class MetricPlot final : public QWidget {
public:
    MetricPlot(DashboardMetricSeries series, bool vi, QWidget *parent)
        : QWidget(parent), series_(std::move(series)), vi_(vi), sorted_(sortedValues(series_.values)) {
        setMinimumSize(160, 142);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        setMouseTracking(true);
        setAccessibleName(series_.title);
    }
    void setStyle(const QString &style) { style_ = style; hovered_ = -1; update(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto colors = palette();
        const QColor line = colors.color(QPalette::Highlight);
        const QColor text = colors.color(QPalette::Text);
        auto fill = line; fill.setAlpha(48);
        if (sorted_.isEmpty()) return;
        const double ceiling = sorted_.last() > 0 ? sorted_.last() * 1.08 : 1;
        const double mean = std::accumulate(sorted_.cbegin(), sorted_.cend(), 0.0) / sorted_.size();
        const QRectF graph = plot();
        if (graph.width() < 4 || graph.height() < 4) return;
        const auto y = [&](double value) { return graph.bottom() - value / ceiling * graph.height(); };
        const double width = graph.width() / qMax<qsizetype>(1, series_.values.size());
        const auto x = [&](qsizetype i) { return graph.left() + (i + 0.5) * width; };
        p.setPen(colors.color(QPalette::Mid));
        if (style_ == "histogram") {
            const int bins = qBound(1, int(std::ceil(std::sqrt(double(sorted_.size())))), 16);
            const double lower = sorted_.first(), upper = sorted_.last();
            const double span = upper > lower ? upper - lower : 1;
            QList<int> counts(bins, 0);
            for (double v : sorted_) ++counts[qMin(bins - 1, int((v - lower) / span * bins))];
            const int maxCount = *std::max_element(counts.begin(), counts.end());
            for (int i = 0; i < bins; ++i) {
                const double w = graph.width() / bins;
                const double h = graph.height() * counts[i] / qMax(1, maxCount);
                p.fillRect(QRectF(graph.left() + i * w + 2, graph.bottom() - h, qMax(1.0, w - 4), h), line);
            }
            p.setPen(text);
            p.drawText(QRectF(0, 0, graph.left() - 3, 18), Qt::AlignRight, QString::number(maxCount));
            p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignLeft, number(lower));
            p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignRight, number(upper));
            return;
        }
        if (style_ == "box") {
            const auto pos = [&](double value) { return graph.left() + value / ceiling * graph.width(); };
            const double q1 = quantile(sorted_, .25), median = quantile(sorted_, .5), q3 = quantile(sorted_, .75);
            const double middle = graph.center().y();
            p.setPen(QPen(line, 2));
            p.drawLine(QPointF(pos(sorted_.first()), middle), QPointF(pos(sorted_.last()), middle));
            for (double v : {sorted_.first(), sorted_.last()}) p.drawLine(QPointF(pos(v), middle - 13), QPointF(pos(v), middle + 13));
            p.setBrush(fill);
            p.drawRect(QRectF(pos(q1), middle - 23, qMax(1.0, pos(q3) - pos(q1)), 46));
            p.drawLine(QPointF(pos(median), middle - 23), QPointF(pos(median), middle + 23));
            p.setPen(text);
            p.drawText(QRectF(graph.left(), graph.top(), graph.width(), 18), Qt::AlignCenter,
                       localized(vi_, "Q1 %1 · median %2 · Q3 %3", "Q1 %1 · trung vị %2 · Q3 %3").arg(number(q1), number(median), number(q3)));
            p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignLeft, "0");
            p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignRight, number(sorted_.last()));
            return;
        }
        for (double value : {0.0, ceiling / 2, ceiling}) {
            p.setPen(QPen(colors.color(QPalette::Mid), 1, Qt::DotLine));
            p.drawLine(QPointF(graph.left(), y(value)), QPointF(graph.right(), y(value)));
            p.setPen(text);
            p.drawText(QRectF(0, y(value) - 8, graph.left() - 4, 16), Qt::AlignRight | Qt::AlignVCenter, number(value));
        }
        p.setPen(QPen(text, 1, Qt::DashLine));
        p.drawLine(QPointF(graph.left(), y(mean)), QPointF(graph.right(), y(mean)));
        const bool scatter = style_ == "scatter" && series_.correlation.size() == series_.values.size();
        const auto xs = sortedValues(series_.correlation);
        const double xCeiling = scatter && !xs.isEmpty() && xs.last() > 0 ? xs.last() * 1.08 : 1;
        QPainterPath path;
        bool connected = false;
        QPointF previous;
        for (qsizetype i = 0; i < series_.values.size(); ++i) {
            const double value = series_.values.at(i);
            if (!valid(value) || (scatter && !valid(series_.correlation.at(i)))) { connected = false; continue; }
            const double px = scatter ? graph.left() + series_.correlation.at(i) / xCeiling * graph.width() : x(i);
            const QPointF point(px, y(value));
            if (style_ == "bar" || style_ == "heatmap") {
                QColor color = line;
                if (style_ == "heatmap") color.setAlpha(35 + int(220 * value / ceiling));
                const double h = style_ == "heatmap" ? graph.height() * .74 : graph.bottom() - point.y();
                const double w = qMax(1.0, width * .78);
                p.fillRect(QRectF(px - w / 2, graph.bottom() - h, w, qMax(1.0, h)), color);
            } else if (style_ == "scatter" || series_.values.size() == 1) {
                p.setPen(Qt::NoPen); p.setBrush(line); p.drawEllipse(point, 3.5, 3.5);
            } else {
                if (!connected) path.moveTo(point);
                else if (style_ == "step") { path.lineTo(point.x(), previous.y()); path.lineTo(point); }
                else path.lineTo(point);
                if (style_ == "area" && connected) {
                    QPolygonF area{previous, point, QPointF(point.x(), graph.bottom()), QPointF(previous.x(), graph.bottom())};
                    p.setPen(Qt::NoPen); p.setBrush(fill); p.drawPolygon(area);
                }
                connected = true; previous = point;
                p.setPen(Qt::NoPen); p.setBrush(line); p.drawEllipse(point, 2.2, 2.2);
            }
        }
        p.setPen(QPen(line, 2)); p.setBrush(Qt::NoBrush); p.drawPath(path);
        if (!scatter && hovered_ >= 0 && hovered_ < series_.values.size() && valid(series_.values.at(hovered_))) {
            p.setPen(QPen(text, 1, Qt::DashLine));
            p.drawLine(QPointF(x(hovered_), graph.top()), QPointF(x(hovered_), graph.bottom()));
            p.setBrush(line); p.drawEllipse(QPointF(x(hovered_), y(series_.values.at(hovered_))), 4, 4);
        }
        p.setPen(text);
        if (scatter) p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignCenter, series_.correlationTitle);
        else {
            p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignLeft, "1");
            p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignRight, QString::number(series_.values.size()));
        }
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        const QRectF graph = plot();
        if (!graph.contains(event->position()) || sorted_.isEmpty()) { hovered_ = -1; update(); return; }
        if (style_ == "box") {
            QToolTip::showText(event->globalPosition().toPoint(), localized(vi_, "Min %1 · Q1 %2 · Median %3 · Q3 %4 · Max %5", "Min %1 · Q1 %2 · Trung vị %3 · Q3 %4 · Max %5")
                               .arg(number(sorted_.first()), number(quantile(sorted_, .25)), number(quantile(sorted_, .5)), number(quantile(sorted_, .75)), number(sorted_.last())), this);
            return;
        }
        if (style_ == "histogram") {
            const int bins = qBound(1, int(std::ceil(std::sqrt(double(sorted_.size())))), 16);
            const int bin = qBound(0, int((event->position().x() - graph.left()) / graph.width() * bins), bins - 1);
            const double lower = sorted_.first(), upper = sorted_.last();
            const double span = upper > lower ? upper - lower : 1;
            int count = 0;
            for (double v : sorted_) if (qMin(bins - 1, int((v - lower) / span * bins)) == bin) ++count;
            QToolTip::showText(event->globalPosition().toPoint(), localized(vi_, "%1 – %2: %3 samples", "%1 – %2: %3 mẫu").arg(number(lower + span * bin / bins), number(lower + span * (bin + 1) / bins)).arg(count), this);
            return;
        }
        hovered_ = qBound<qsizetype>(0, qsizetype((event->position().x() - graph.left()) / graph.width() * series_.values.size()), series_.values.size() - 1);
        if (style_ == "scatter" && series_.correlation.size() == series_.values.size()) {
            const auto xs = sortedValues(series_.correlation);
            if (!xs.isEmpty()) {
                const double xMax = xs.last() > 0 ? xs.last() * 1.08 : 1;
                const double yMax = sorted_.last() > 0 ? sorted_.last() * 1.08 : 1;
                double closest = std::numeric_limits<double>::infinity();
                for (qsizetype i = 0; i < series_.values.size(); ++i) {
                    if (!valid(series_.values.at(i)) || !valid(series_.correlation.at(i))) continue;
                    const QPointF point(graph.left() + series_.correlation.at(i) / xMax * graph.width(), graph.bottom() - series_.values.at(i) / yMax * graph.height());
                    const double distance = std::hypot(point.x() - event->position().x(), point.y() - event->position().y());
                    if (distance < closest) { closest = distance; hovered_ = i; }
                }
            }
        }
        const QString label = series_.labels.value(hovered_, QString::number(hovered_ + 1));
        QString tooltip = label + "\n" + series_.title + ": " + number(series_.values.at(hovered_)) + " " + series_.unit;
        if (style_ == "scatter" && series_.correlation.size() == series_.values.size()) tooltip += "\n" + series_.correlationTitle + ": " + number(series_.correlation.at(hovered_));
        QToolTip::showText(event->globalPosition().toPoint(), tooltip, this); update();
    }
    void leaveEvent(QEvent *) override { hovered_ = -1; QToolTip::hideText(); update(); }
private:
    QRectF plot() const { return QRectF(rect()).adjusted(55, 12, -10, -25); }
    DashboardMetricSeries series_;
    bool vi_;
    QList<double> sorted_;
    QString style_ = "line";
    qsizetype hovered_ = -1;
};

class OutcomeRing final : public QWidget {
public:
    OutcomeRing(QList<double> counts, QStringList labels, QWidget *parent)
        : QWidget(parent), counts_(std::move(counts)), labels_(std::move(labels)) {
        setMinimumHeight(138);
        setToolTip([&] { QStringList lines; for (qsizetype i = 0; i < counts_.size(); ++i) lines << labels_.value(i) + ": " + number(counts_.at(i)); return lines.join('\n'); }());
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const QColor colors[]{QColor("#2fb88a"), QColor("#ed6c7e"), QColor("#e8a84c"), palette().color(QPalette::Mid)};
        const double total = std::accumulate(counts_.cbegin(), counts_.cend(), 0.0);
        if (total <= 0) return;
        const double side = qMin(height() - 25.0, width() * .45);
        if (side < 10) return;
        const QRectF ring(14, (height() - side) / 2, side, side);
        int start = 90 * 16;
        for (qsizetype i = 0; i < counts_.size(); ++i) {
            const int span = int(std::round(-360 * 16 * counts_.at(i) / total));
            p.setPen(QPen(colors[i % 4], 12)); p.drawArc(ring, start, span); start += span;
            p.setPen(palette().color(QPalette::Text));
            p.drawText(QRectF(ring.right() + 22, 12 + i * 25, qMax(0.0, width() - ring.right() - 25), 24), Qt::AlignLeft | Qt::AlignVCenter,
                       labels_.value(i) + "  " + number(counts_.at(i)));
            p.fillRect(QRectF(ring.right() + 8, 18 + i * 25, 8, 10), colors[i % 4]);
        }
        p.drawText(ring, Qt::AlignCenter, number(total));
    }
private:
    QList<double> counts_;
    QStringList labels_;
};

class RangePlot final : public QWidget {
public:
    RangePlot(QList<QList<double>> ranges, QStringList labels, QWidget *parent)
        : QWidget(parent), ranges_(std::move(ranges)), labels_(std::move(labels)) { setMinimumHeight(142); setMouseTracking(true); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const QRectF graph = QRectF(rect()).adjusted(45, 12, -10, -24);
        double maximum = 0;
        for (const auto &range : ranges_) if (range.size() == 4 && valid(range.last())) maximum = qMax(maximum, range.last());
        if (ranges_.isEmpty() || maximum <= 0 || graph.width() <= 0) return;
        const double step = graph.width() / ranges_.size();
        const auto y = [&](double v) { return graph.bottom() - v / maximum * graph.height(); };
        const QColor line = palette().color(QPalette::Highlight);
        for (qsizetype i = 0; i < ranges_.size(); ++i) {
            const auto &r = ranges_.at(i);
            if (r.size() != 4 || !std::all_of(r.cbegin(), r.cend(), valid) || !std::is_sorted(r.cbegin(), r.cend())) continue;
            const double x = graph.left() + (i + .5) * step;
            const double w = qMin(26.0, step * .6);
            p.setPen(QPen(line, 2)); p.drawLine(QPointF(x, y(r[0])), QPointF(x, y(r[3])));
            auto fill = line; fill.setAlpha(95); p.setBrush(fill);
            p.drawRect(QRectF(x - w / 2, y(r[2]), w, qMax(1.0, y(r[1]) - y(r[2]))));
        }
        p.setPen(palette().color(QPalette::Text));
        p.drawText(QRectF(0, 0, graph.left() - 2, 16), Qt::AlignRight, number(maximum));
        p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignLeft, "1");
        p.drawText(QRectF(graph.left(), graph.bottom() + 4, graph.width(), 18), Qt::AlignRight, QString::number(ranges_.size()));
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        const double plotWidth = width() - 55.0;
        if (ranges_.isEmpty() || plotWidth <= 0) return;
        const auto i = qBound<qsizetype>(0, qsizetype((event->position().x() - 45) / plotWidth * ranges_.size()), ranges_.size() - 1);
        const auto r = ranges_.at(i);
        if (r.size() != 4) return;
        QToolTip::showText(event->globalPosition().toPoint(), labels_.value(i) + QString("\nMin %1 · p50 %2 · p95 %3 · Max %4").arg(number(r[0]), number(r[1]), number(r[2]), number(r[3])), this);
    }
private:
    QList<QList<double>> ranges_;
    QStringList labels_;
};

QFrame *panel(const QString &title) {
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(9, 8, 9, 8);
    layout->setSpacing(5);
    auto *label = new QLabel(title, frame);
    label->setObjectName("panelTitle"); label->setWordWrap(true);
    layout->addWidget(label);
    return frame;
}
}

DashboardTelemetryGrid::DashboardTelemetryGrid(bool vi, QWidget *parent)
    : QWidget(parent), vietnamese_(vi), grid_(new QGridLayout(this)) {
    grid_->setContentsMargins(0, 0, 0, 0); grid_->setSpacing(7);
    grid_->setColumnStretch(0, 1); grid_->setColumnStretch(1, 1);
    setObjectName("verificationTelemetryGrid");
}
void DashboardTelemetryGrid::addPanel(QWidget *frame) {
    panels_.append(frame);
    grid_->addWidget(frame, count_ / columns_, count_ % columns_);
    ++count_;
}
void DashboardTelemetryGrid::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    const int width = event->size().width();
    arrange(width >= 1500 ? 4 : width >= 1000 ? 3 : width >= 470 ? 2 : 1);
}
void DashboardTelemetryGrid::arrange(int columns) {
    if (columns_ == columns) return;
    columns_ = columns;
    for (auto *frame : panels_) grid_->removeWidget(frame);
    for (int column = 0; column < 4; ++column) grid_->setColumnStretch(column, column < columns_ ? 1 : 0);
    for (int i = 0; i < panels_.size(); ++i) grid_->addWidget(panels_.at(i), i / columns_, i % columns_);
}

bool DashboardTelemetryGrid::addSeries(const DashboardMetricSeries &series, const QString &defaultStyle, const QString &objectName) {
    const auto sorted = sortedValues(series.values);
    if (sorted.isEmpty()) return false;
    auto *frame = panel(series.title + (series.unit.isEmpty() ? QString() : " · " + series.unit));
    auto *layout = static_cast<QVBoxLayout *>(frame->layout());
    const double mean = std::accumulate(sorted.cbegin(), sorted.cend(), 0.0) / sorted.size();
    auto *summary = new QLabel(localized(vietnamese_, "Avg %1 · Min %2 · Max %3", "TB %1 · Min %2 · Max %3").arg(number(mean), number(sorted.first()), number(sorted.last())), frame);
    summary->setWordWrap(true); layout->addWidget(summary);
    auto *style = new QComboBox(frame);
    style->setAccessibleName(localized(vietnamese_, "Chart type", "Kiểu biểu đồ") + " · " + series.title);
    for (const auto &item : QList<QPair<QString, QString>>{{"line", localized(vietnamese_, "Line", "Đường")}, {"step", localized(vietnamese_, "Step", "Bậc")},
        {"area", localized(vietnamese_, "Area", "Miền")}, {"bar", localized(vietnamese_, "Bars", "Cột")}, {"histogram", localized(vietnamese_, "Histogram", "Phân bố")},
        {"box", localized(vietnamese_, "Box plot", "Hộp")}, {"heatmap", localized(vietnamese_, "Heatmap", "Bản đồ nhiệt")}, {"scatter", localized(vietnamese_, "Scatter", "Phân tán")}}) {
        style->addItem(item.second, item.first);
    }
    style->setCurrentIndex(qMax(0, style->findData(defaultStyle)));
    layout->addWidget(style);
    auto *plot = new MetricPlot(series, vietnamese_, frame);
    plot->setObjectName(objectName.isEmpty() ? "verificationMetricPlot" : objectName);
    plot->setStyle(style->currentData().toString());
    connect(style, &QComboBox::currentIndexChanged, plot, [plot, style] { plot->setStyle(style->currentData().toString()); });
    layout->addWidget(plot); addPanel(frame); return true;
}
bool DashboardTelemetryGrid::addOutcome(const QString &title, const QList<double> &counts, const QStringList &labels) {
    if (counts.isEmpty() || counts.size() != labels.size() || !std::all_of(counts.cbegin(), counts.cend(), valid) || std::accumulate(counts.cbegin(), counts.cend(), 0.0) <= 0) return false;
    auto *frame = panel(title); frame->layout()->addWidget(new OutcomeRing(counts, labels, frame)); addPanel(frame); return true;
}
bool DashboardTelemetryGrid::addRanges(const QString &title, const QList<QList<double>> &ranges, const QStringList &labels) {
    if (std::none_of(ranges.cbegin(), ranges.cend(), [](const auto &r) { return r.size() == 4 && std::all_of(r.cbegin(), r.cend(), valid) && std::is_sorted(r.cbegin(), r.cend()); })) return false;
    auto *frame = panel(title); frame->layout()->addWidget(new RangePlot(ranges, labels, frame)); addPanel(frame); return true;
}
