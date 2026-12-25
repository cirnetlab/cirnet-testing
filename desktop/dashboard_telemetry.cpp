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

bool valid(double value) { return std::isfinite(value) && value >= 0; }
QString number(double value) {
    if (!valid(value)) return QStringLiteral("—");
    if (value == 0) return QStringLiteral("0");
    if (value < .0001 || value >= 1e12) return QLocale().toString(value, 'g', 6);
    const int decimals = value >= 100 ? 1 : value >= 1 ? 3 : 6;
    const auto locale=QLocale();
    auto text=locale.toString(value,'f',decimals);
    while (text.contains(locale.decimalPoint()) && text.endsWith(locale.zeroDigit())) text.chop(locale.zeroDigit().size());
    if (text.endsWith(locale.decimalPoint())) text.chop(locale.decimalPoint().size());
    return text;
}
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

QString valueWithUnit(double value, const QString &unit) {
    return valid(value) ? number(value) + (unit.isEmpty() ? QString() : " " + unit) : QStringLiteral("—");
}

QString chartUnit(const DashboardMetricSeries &series, bool vi) {
    return series.unit.isEmpty() ? localized(vi, "count", "số lượng") : series.unit;
}

QString observationName(const DashboardMetricSeries &series, bool vi) {
    return series.observationTitle.isEmpty()
        ? localized(vi, "Observation number", "Số thứ tự quan sát") : series.observationTitle;
}

bool pairedScatter(const DashboardMetricSeries &series) {
    if (series.correlation.size() != series.values.size() || series.correlation.isEmpty()) return false;
    for (qsizetype i = 0; i < series.values.size(); ++i)
        if (valid(series.values.at(i)) && valid(series.correlation.at(i))) return true;
    return false;
}

struct NumericScale {
    double low, high;
    double fraction(double value) const { return (value - low) / (high - low); }
};

double niceCeiling(double value) {
    if (value <= 0 || !std::isfinite(value)) return 1;
    const double power=std::pow(10.0,std::floor(std::log10(value)));
    for (const double factor : {1.0,2.0,2.5,5.0,10.0})
        if (factor*power >= value) return factor*power;
    return value;
}

NumericScale valueScale(double low, double high, bool zeroBase = false) {
    if (zeroBase) low = 0;
    if (high <= low) {
        const double padding = high > 0 ? high * .1 : 1;
        return {qMax(0.0, low - padding), high + padding};
    }
    return {low, high};
}

bool hasAdjacentValues(const DashboardMetricSeries &series) {
    return std::adjacent_find(series.values.cbegin(), series.values.cend(),
        [](double first, double second) { return valid(first) && valid(second); }) != series.values.cend();
}

bool trendStyle(const QString &style) {
    return style == "line" || style == "step" || style == "area";
}

QColor chartSurface(const QPalette &palette) {
    const auto ink = palette.color(QPalette::Text);
    const auto base = palette.color(QPalette::Base);
    return DashboardColorContrast::contrastRatio(ink, base) >= 4.5
        ? base : DashboardColorContrast::contrastingText(ink);
}

QColor chartAccent(const QWidget *widget) {
    const auto surface = chartSurface(widget->palette());
    const auto theme = widget->window()->property("dashboardChartAccent").value<QColor>();
    const auto local = widget->palette().color(QPalette::Highlight);
    for (const auto &candidate : {theme, local}) {
        if (candidate.isValid() && DashboardColorContrast::contrastRatio(candidate,surface) >= 3.0)
            return candidate;
    }
    const QColor fallback = surface.lightness() >= 128 ? QColor("#1766b6") : QColor("#65b9ef");
    return DashboardColorContrast::contrastRatio(fallback,surface) >= 3.0
        ? fallback : DashboardColorContrast::contrastingText(surface);
}

QString metricTitle(const DashboardMetricSeries &series) {
    return series.valueTitle.isEmpty() ? series.title : series.valueTitle;
}

QString chartLegend(const DashboardMetricSeries &series, const QString &style, bool vi) {
    const auto unit = chartUnit(series, vi);
    const auto index = observationName(series, vi);
    if (style == "histogram")
        return localized(vi, "X · %1 (%2)   |   Y · Frequency (observations)", "X · %1 (%2)   |   Y · Tần số (quan sát)").arg(metricTitle(series), unit);
    if (style == "box")
        return localized(vi, "X · %1 (%2)   |   Box · Q1–Q3, median   |   Whiskers · Min–max",
                          "X · %1 (%2)   |   Hộp · Q1–Q3, trung vị   |   Râu · Min–max").arg(metricTitle(series), unit);
    if (style == "heatmap")
        return localized(vi, "X · %1   |   Color · %2 (%3)", "X · %1   |   Màu · %2 (%3)").arg(index, metricTitle(series), unit);
    const auto x = style == "scatter" && pairedScatter(series) ? series.correlationTitle : index;
    QString legend = localized(vi, "X · %1   |   Y · %2 (%3)",
                               "X · %1   |   Y · %2 (%3)").arg(x, metricTitle(series), unit);
    if (sortedValues(series.values).size() > 1)
        legend += localized(vi, "   |   Dashed · Mean", "   |   Nét đứt · Trung bình");
    if (trendStyle(style) && !hasAdjacentValues(series))
        legend += localized(vi, "   |   No consecutive points to connect", "   |   Chưa có điểm liên tiếp để nối");
    return legend;
}

QString chartNote(const DashboardMetricSeries &series, const QString &style, bool vi) {
    if (style == "box")
        return localized(vi,"Box: Q1–Q3 · median line · min/max whiskers","Hộp: Q1–Q3 · đường trung vị · râu min/max");
    if (style == "heatmap")
        return localized(vi,"Color intensity represents the value","Độ đậm của màu biểu thị giá trị");
    if (style == "histogram")
        return localized(vi,"Bar height: observations in each value range","Chiều cao cột: số quan sát trong mỗi khoảng");
    QString note;
    if (trendStyle(style) && !hasAdjacentValues(series))
        note = localized(vi,"Isolated observations; no trend segment yet","Các điểm rời; chưa có đoạn xu hướng");
    else if (style == "area") note = localized(vi,"Filled area to zero","Miền tô từ giá trị đến 0");
    else if (style == "step") note = localized(vi,"Steps change at each observation","Bậc thay đổi tại mỗi quan sát");
    else if (style == "line") note = localized(vi,"Connected consecutive observations","Nối các quan sát liên tiếp");
    else if (style == "scatter") note = localized(vi,"Each circle is one observation","Mỗi vòng tròn là một quan sát");
    else note = localized(vi,"Bar height: recorded value","Chiều cao cột: giá trị ghi nhận");
    if (sortedValues(series.values).size() > 1)
        note += localized(vi," · Dashed: mean"," · Nét đứt: trung bình");
    return note;
}

class MetricPlot final : public QWidget {
public:
    MetricPlot(DashboardMetricSeries series, bool vi, QWidget *parent)
        : QWidget(parent), series_(std::move(series)), vi_(vi), sorted_(sortedValues(series_.values)) {
        QFont chartFont = font();
        chartFont.setPixelSize(qMax(14, QFontInfo(chartFont).pixelSize()));
        setFont(chartFont);
        setMinimumWidth(200);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(qMax(228, fontMetrics().height() * 13));
        setMouseTracking(true);
        setAccessibleName(series_.title);
    }
    void setStyle(const QString &style) {
        style_ = style;
        setAccessibleDescription(chartLegend(series_, style_, vi_));
        clearHover();
    }
    std::function<void(const QString &)> selectionChanged;
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (sorted_.isEmpty()) return;
        const QRectF graph = plot();
        if (graph.width() < 15 || graph.height() < 15) return;
        auto background = palette().color(QPalette::Text);
        background.setAlpha(9);
        p.fillRect(graph, background);
        if (style_ == "histogram") { paintHistogram(p, graph); return; }
        if (style_ == "box") { paintBox(p, graph); return; }
        if (style_ == "heatmap") { paintHeatmap(p, graph); return; }
        const auto color = chartAccent(this);
        const auto text = palette().color(QPalette::Text);
        const auto yScale = verticalScale();
        const auto xs = horizontalScale();
        const bool scatter = style_ == "scatter";
        const double mean = std::accumulate(sorted_.cbegin(), sorted_.cend(), 0.0) / sorted_.size();
        const auto y = [&](double v) { return graph.bottom() - yScale.fraction(v) * graph.height(); };
        const auto unit = chartUnit(series_, vi_);
        const bool count = QStringList{"count", "cases", "files", "số lượng", "số lần", "số lượt", "ca", "tệp"}.contains(unit);
        drawYAxis(p, graph, yScale, count);
        if (sorted_.size() > 1 && mean >= yScale.low && mean <= yScale.high) {
            p.setPen(QPen(text, 1, Qt::DashLine));
            p.drawLine(QPointF(graph.left(), y(mean)), QPointF(graph.right(), y(mean)));
        }
        if (scatter && pairedScatter(series_)) drawNumericXAxis(p, graph, xs);
        else drawIndexAxis(p, graph);
        drawAxes(p, graph, scatter && pairedScatter(series_) ? series_.correlationTitle : observationName(series_, vi_),
                 metricTitle(series_) + " (" + chartUnit(series_, vi_) + ")");
        QPainterPath path;
        bool connected = false;
        QPointF previous;
        const double step = graph.width() / series_.values.size();
        p.save();
        p.setClipRect(graph.adjusted(-4,-4,4,4));
        for (qsizetype i = 0; i < series_.values.size(); ++i) {
            const auto v = series_.values.at(i);
            if (!valid(v) || (scatter && pairedScatter(series_) && !valid(series_.correlation.at(i)))) {
                connected = false; continue;
            }
            const auto point = pointAt(i, graph);
            if (style_ == "bar") {
                const double barWidth = qBound(1.0, step * (sorted_.size() == 1 ? .25 : .55),
                                               sorted_.size() == 1 ? 98.0 : 38.0);
                p.fillRect(QRectF(point.x() - barWidth / 2, point.y(), barWidth, qMax(2.0, graph.bottom() - point.y())), color);
            } else if (scatter) {
                p.setPen(QPen(color, 2.5));
                p.setBrush(chartSurface(palette()));
                p.drawEllipse(point, 5, 5);
            } else {
                if (!connected) path.moveTo(point);
                else if (style_ == "step") { path.lineTo(point.x(), previous.y()); path.lineTo(point); }
                else path.lineTo(point);
                if (style_ == "area" && connected) {
                    auto fill = color; fill.setAlpha(100);
                    p.setPen(Qt::NoPen); p.setBrush(fill);
                    p.drawPolygon(QPolygonF{previous, point, QPointF(point.x(), graph.bottom()), QPointF(previous.x(), graph.bottom())});
                }
                p.setPen(Qt::NoPen);
                p.setBrush(color);
                if (style_ == "step") p.drawRect(QRectF(point.x()-3, point.y()-3, 6, 6));
                else if (style_ == "line") p.drawEllipse(point, 3.5, 3.5);
                else if (style_ == "area") {
                    const bool isolated = !connected && (i+1 == series_.values.size() || !valid(series_.values.at(i+1)));
                    if (isolated) p.drawPolygon(QPolygonF{point+QPointF(0,-5),point+QPointF(5,0),
                        point+QPointF(0,5),point+QPointF(-5,0)});
                }
                previous = point; connected = true;
            }
        }
        p.setPen(QPen(color, 2.5)); p.setBrush(Qt::NoBrush); p.drawPath(path);
        if (hovered_ >= 0 && hovered_ < series_.values.size() && valid(series_.values.at(hovered_))
            && (!scatter || !pairedScatter(series_) || valid(series_.correlation.at(hovered_)))) {
            const auto point = pointAt(hovered_, graph);
            p.setPen(QPen(text, 1, Qt::DotLine));
            p.drawLine(QPointF(point.x(), graph.top()), QPointF(point.x(), graph.bottom()));
            p.drawLine(QPointF(graph.left(), point.y()), QPointF(graph.right(), point.y()));
            p.setPen(QPen(text, 1)); p.setBrush(color); p.drawEllipse(point, 5, 5);
        }
        p.restore();
        if (sorted_.size() == 1) {
            for (qsizetype i = 0; i < series_.values.size(); ++i) {
                if (!valid(series_.values.at(i))) continue;
                const auto point = pointAt(i, graph);
                const QString label = valueWithUnit(series_.values.at(i), chartUnit(series_, vi_));
                const double w = qMin(graph.width(), double(fontMetrics().horizontalAdvance(label) + 12));
                const double left = qBound(graph.left(), point.x() - w / 2, graph.right() - w);
                const double top = point.y() - fontMetrics().height() - 7 < graph.top()
                    ? point.y() + 8 : point.y() - fontMetrics().height() - 7;
                const QRectF tag(left, top, w, fontMetrics().height() + 4);
                p.setPen(QPen(color, 1));
                p.setBrush(chartSurface(palette()));
                p.drawRoundedRect(tag, 4, 4);
                p.setPen(text);
                p.drawText(tag, Qt::AlignCenter, label);
                break;
            }
        }
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        const auto graph = plot();
        if (!graph.contains(event->position()) || sorted_.isEmpty()) { clearHover(); return; }
        QString detail;
        if (style_ == "box") {
            detail = localized(vi_, "Min %1 · Q1 %2 · Median %3 · Q3 %4 · Max %5",
                "Min %1 · Q1 %2 · Trung vị %3 · Q3 %4 · Max %5")
                .arg(valueWithUnit(sorted_.first(), series_.unit), number(quantile(sorted_,.25)), number(quantile(sorted_,.5)), number(quantile(sorted_,.75)), valueWithUnit(sorted_.last(), series_.unit));
        } else if (style_ == "histogram") {
            const auto counts = histogramCounts();
            const int bin = qBound(0, int((event->position().x() - graph.left()) / graph.width() * counts.size()), int(counts.size()-1));
            const double low = sorted_.first(), high = sorted_.last(), span = high - low;
            detail = localized(vi_, "%1 – %2 · %3 observations", "%1 – %2 · %3 quan sát")
                .arg(valueWithUnit(low + span * bin / counts.size(), series_.unit),
                     valueWithUnit(low + span * (bin+1) / counts.size(), series_.unit)).arg(counts.at(bin));
        } else {
            hovered_ = qBound<qsizetype>(0, qsizetype((event->position().x() - graph.left()) / graph.width() * series_.values.size()), series_.values.size()-1);
            if (style_ == "scatter" && pairedScatter(series_)) {
                double closest = std::numeric_limits<double>::infinity();
                hovered_ = -1;
                for (qsizetype i = 0; i < series_.values.size(); ++i) {
                    if (!valid(series_.values.at(i)) || !valid(series_.correlation.at(i))) continue;
                    const auto point = pointAt(i, graph);
                    const auto distance = std::hypot(point.x()-event->position().x(), point.y()-event->position().y());
                    if (distance < closest) { closest = distance; hovered_ = i; }
                }
            }
            if (hovered_ >= 0) {
                detail = localized(vi_, "#%1 · %2 · %3", "#%1 · %2 · %3").arg(hovered_+1)
                    .arg(series_.labels.value(hovered_, observationName(series_,vi_)), valueWithUnit(series_.values.at(hovered_),chartUnit(series_,vi_)));
                if (style_ == "scatter" && pairedScatter(series_))
                    detail += " · " + series_.correlationTitle + " = " + number(series_.correlation.at(hovered_));
            }
        }
        if (selectionChanged) selectionChanged(detail);
        // The card's detail row displays the observation without obscuring adjacent charts.
        update();
    }
    void leaveEvent(QEvent *) override { clearHover(); }
private:
    NumericScale verticalScale() const {
        return {0, niceCeiling(sorted_.last())};
    }
    NumericScale horizontalScale() const {
        if (style_ == "scatter" && pairedScatter(series_)) {
            QList<double> x;
            for (qsizetype i=0;i<series_.values.size();++i)
                if (valid(series_.values.at(i)) && valid(series_.correlation.at(i))) x.append(series_.correlation.at(i));
            const auto sorted=sortedValues(x);
            if (!sorted.isEmpty()) return {0, niceCeiling(sorted.last() * 1.05)};
        }
        return valueScale(1, double(series_.values.size()));
    }
    QRectF plot() const {
        const QFontMetrics fm(font());
        const auto scale = style_ == "histogram" ? valueScale(0,*std::max_element(histogramCountsCache().cbegin(),histogramCountsCache().cend()),true) : verticalScale();
        const int left = qMax(48, qMax(fm.horizontalAdvance(number(scale.high)), fm.horizontalAdvance(number(scale.high * .75))) + 15);
        return QRectF(rect()).adjusted(qMin(left, width()/3), fm.height()+12, -15, -(2*fm.height()+16));
    }
    QPointF pointAt(qsizetype i, const QRectF &graph) const {
        const auto ys=verticalScale();
        const double x = style_ == "scatter" && pairedScatter(series_)
            ? graph.left()+horizontalScale().fraction(series_.correlation.at(i))*graph.width()
            : graph.left()+(i+.5)*graph.width()/series_.values.size();
        return {x,graph.bottom()-ys.fraction(series_.values.at(i))*graph.height()};
    }
    void drawAxes(QPainter &p, const QRectF &g, const QString &xTitle, const QString &yTitle) const {
        const auto text = palette().color(QPalette::Text);
        p.setPen(QPen(text, 1.5));
        p.drawLine(g.topLeft(), g.bottomLeft());
        p.drawLine(g.bottomLeft(), g.bottomRight());
        const QFontMetrics fm(p.font());
        QFont bold = p.font();
        bold.setBold(true);
        p.setFont(bold);
        const QFontMetrics labels(bold);
        p.drawText(QRectF(2, 0, width()-4, g.top()-3), Qt::AlignLeft | Qt::AlignVCenter,
                   labels.elidedText("Y · "+yTitle, Qt::ElideMiddle, width()-4));
        p.drawText(QRectF(2, g.bottom()+fm.height()+11, width()-4, fm.height()+4),
                   Qt::AlignHCenter | Qt::AlignVCenter,
                   labels.elidedText("X · "+xTitle, Qt::ElideMiddle, width()-4));
        p.setFont(font());
    }
    void drawYAxis(QPainter &p, const QRectF &g, NumericScale scale, bool integer=false) const {
        const int divisions = integer ? qMax(1, int(qMin(4.0, scale.high))) : 4;
        const QFontMetrics fm(p.font());
        auto gridColor = palette().color(QPalette::Text);
        gridColor.setAlpha(42);
        double previous = -1;
        for (int i = 0; i <= divisions; ++i) {
            const double precise = scale.low + (scale.high-scale.low)*i/divisions;
            const double v = integer ? std::round(precise) : precise;
            if (v == previous) continue;
            previous = v;
            const double y = g.bottom()-scale.fraction(v)*g.height();
            p.setPen(QPen(gridColor, 1));
            p.drawLine(QPointF(g.left(),y), QPointF(g.right(),y));
            p.setPen(palette().color(QPalette::Text));
            p.drawLine(QPointF(g.left()-5,y), QPointF(g.left(),y));
            p.drawText(QRectF(0,y-fm.height()/2.0,g.left()-8,fm.height()),
                       Qt::AlignRight|Qt::AlignVCenter,number(v));
        }
    }
    void drawXTick(QPainter &p, const QRectF &g, double x, const QString &label,
                   double available, bool gridline=true) const {
        auto gridColor = palette().color(QPalette::Text);
        gridColor.setAlpha(32);
        if (gridline) {
            p.setPen(QPen(gridColor, 1));
            p.drawLine(QPointF(x,g.top()), QPointF(x,g.bottom()));
        }
        p.setPen(palette().color(QPalette::Text));
        p.drawLine(QPointF(x,g.bottom()), QPointF(x,g.bottom()+5));
        const QFontMetrics fm(p.font());
        const double w = qMin(available, double(fm.horizontalAdvance(label) + 8));
        const double left = qBound(0.0,x-w/2,double(width())-w);
        p.drawText(QRectF(left,g.bottom()+7,w,fm.height()+2), Qt::AlignCenter, label);
    }
    void drawNumericXAxis(QPainter &p, const QRectF &g, NumericScale scale) const {
        const auto left = number(scale.low), right = number(scale.high);
        const auto middle = number((scale.low+scale.high)/2);
        const bool three = g.width() > fontMetrics().horizontalAdvance(left+middle+right)+38;
        const double available = g.width() / (three ? 3 : 2);
        drawXTick(p,g,g.left(),left,available);
        if (three) drawXTick(p,g,g.center().x(),middle,available);
        drawXTick(p,g,g.right(),right,available);
    }
    void drawIndexAxis(QPainter &p, const QRectF &g, bool gridline=true) const {
        const qsizetype n = series_.values.size();
        const int ticks = qMin<int>(int(n),qMax(1,int(g.width()/58)));
        for (int t=0;t<ticks;++t) {
            const auto i = ticks==1 ? 0 : qsizetype(std::round(double(t)*(n-1)/(ticks-1)));
            const double x = g.left()+(i+.5)*g.width()/n;
            drawXTick(p,g,x,QString("#%1").arg(i+1),qMin(56.0,g.width()/ticks),gridline);
        }
    }
    QList<int> histogramCounts() const {
        const double low=sorted_.first(),high=sorted_.last();
        const int bins=low==high ? 1 : qBound(2,int(std::ceil(std::sqrt(double(sorted_.size())))),16);
        QList<int> counts(bins,0);
        for(double v:sorted_) ++counts[low==high ? 0 : qMin(bins-1,int((v-low)/(high-low)*bins))];
        return counts;
    }
    const QList<int> &histogramCountsCache() const {
        if (histogramCache_.isEmpty()) histogramCache_=histogramCounts();
        return histogramCache_;
    }
    void paintHistogram(QPainter &p,const QRectF &g) const {
        const auto counts=histogramCounts();
        const auto max=*std::max_element(counts.cbegin(),counts.cend());
        drawYAxis(p,g,{0,double(qMax(1,max))},true);
        drawAxes(p,g,metricTitle(series_)+" ("+chartUnit(series_,vi_)+")",
                 localized(vi_,"Frequency (observations)","Tần số (quan sát)"));
        const double w=g.width()/counts.size();
        for(int i=0;i<counts.size();++i){
            const double h=g.height()*counts.at(i)/qMax(1,max);
            const double bar=qMin(w*.85,counts.size()==1?52.0:w*.85);
            p.fillRect(QRectF(g.left()+(i+.5)*w-bar/2,g.bottom()-h,bar,h),chartAccent(this));
        }
        if(sorted_.first()==sorted_.last()){
            drawXTick(p,g,g.center().x(),number(sorted_.first()),g.width(),false);
        }else drawNumericXAxis(p,g,{sorted_.first(),sorted_.last()});
    }
    void paintBox(QPainter &p,const QRectF &g) const {
        const auto scale=valueScale(sorted_.first(),sorted_.last());
        const auto x=[&](double v){return g.left()+scale.fraction(v)*g.width();};
        const double q1=quantile(sorted_,.25),median=quantile(sorted_,.5),q3=quantile(sorted_,.75),y=g.center().y();
        const auto color=chartAccent(this);
        p.setPen(QPen(color,2));p.drawLine(QPointF(x(sorted_.first()),y),QPointF(x(sorted_.last()),y));
        for(double v:{sorted_.first(),sorted_.last()}) p.drawLine(QPointF(x(v),y-12),QPointF(x(v),y+12));
        auto fill=color;fill.setAlpha(70);p.setBrush(fill);
        p.drawRect(QRectF(x(q1)-1,y-20,qMax(2.0,x(q3)-x(q1)+2),40));
        p.setPen(QPen(palette().color(QPalette::Text),2));p.drawLine(QPointF(x(median),y-20),QPointF(x(median),y+20));
        const QString caption = sorted_.size() == 1
            ? localized(vi_,"All five statistics = %1","Cả năm thống kê = %1").arg(valueWithUnit(median,chartUnit(series_,vi_)))
            : localized(vi_,"Median %1","Trung vị %1").arg(number(median));
        p.drawText(QRectF(g.left(),g.top(),g.width(),21),Qt::AlignCenter,caption);
        drawNumericXAxis(p,g,scale);
        drawAxes(p,g,metricTitle(series_)+" ("+chartUnit(series_,vi_)+")",
                 localized(vi_,"Distribution (one series)","Phân bố (một chuỗi)"));
    }
    void paintHeatmap(QPainter &p,const QRectF &g) const {
        const double high=sorted_.last(),low=sorted_.first(),span=high-low;
        const double w=g.width()/series_.values.size();
        const auto color=chartAccent(this);
        const double top=g.top()+8,h=qMin(58.0,g.height()/2);
        for(qsizetype i=0;i<series_.values.size();++i){
            const auto v=series_.values.at(i);
            QColor fill=palette().color(QPalette::Mid);
            if(valid(v)){
                fill=color;fill.setAlpha(45+int(210*(span>0?(v-low)/span:.55)));
            }
            const double tileWidth = series_.values.size() == 1 ? qMin(w-1, 120.0) : qMax(1.0,w-1);
            const QRectF tile(g.left()+i*w+(w-tileWidth)/2,top,tileWidth,h);
            p.fillRect(tile,fill);
            const auto label = number(v);
            if (tile.width() >= fontMetrics().horizontalAdvance(label) + 8) {
                const auto background = chartSurface(palette());
                const double a = fill.alphaF();
                const QColor composite = QColor::fromRgbF(fill.redF()*a+background.redF()*(1-a),
                    fill.greenF()*a+background.greenF()*(1-a),fill.blueF()*a+background.blueF()*(1-a));
                p.setPen(DashboardColorContrast::contrastingText(composite));
                p.drawText(tile,Qt::AlignCenter,label);
            }
            if(i==hovered_){p.setPen(palette().color(QPalette::Text));p.drawRect(tile);}
        }
        const QRectF ramp(g.left(),g.bottom()-38,g.width(),10);
        QLinearGradient gradient(ramp.topLeft(),ramp.topRight());
        auto dim=color;dim.setAlpha(45);gradient.setColorAt(0,dim);gradient.setColorAt(1,color);
        if (span > 0) p.fillRect(ramp,gradient);
        else {
            auto constant=color; constant.setAlpha(160);
            const double swatchWidth = qMin(ramp.width(), 80.0);
            p.fillRect(QRectF(ramp.center().x()-swatchWidth/2,ramp.top(),swatchWidth,ramp.height()),constant);
        }
        p.setPen(palette().color(QPalette::Text));
        if(span==0) p.drawText(QRectF(g.left(),ramp.bottom(),g.width(),17),Qt::AlignCenter,
                              localized(vi_,"Single color · %1","Một màu · %1").arg(valueWithUnit(low,chartUnit(series_,vi_))));
        else {
            p.drawText(QRectF(g.left(),ramp.bottom(),g.width()/2,17),Qt::AlignLeft,number(low));
            p.drawText(QRectF(g.center().x(),ramp.bottom(),g.width()/2,17),Qt::AlignRight,number(high));
        }
        drawIndexAxis(p,g,false);
        drawAxes(p,g,observationName(series_,vi_),metricTitle(series_)+" ("+chartUnit(series_,vi_)+")");
    }
    void clearHover() {
        hovered_=-1;
        if(selectionChanged) selectionChanged({});
        update();
    }
    DashboardMetricSeries series_;
    bool vi_;
    QList<double> sorted_;
    mutable QList<int> histogramCache_;
    QString style_="line";
    qsizetype hovered_=-1;
};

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

static void inspectMetric(QWidget *parent, const DashboardMetricSeries &series, bool vi) {
    auto *dialog=new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(series.title);
    auto *layout=new QVBoxLayout(dialog);
    const bool paired=pairedScatter(series);
    auto *table=new QTableWidget(series.values.size(),paired?4:3,dialog);
    table->setObjectName("verificationMetricDataTable");
    QStringList headers{localized(vi,"No.","STT"),observationName(series,vi),metricTitle(series)+" ("+chartUnit(series,vi)+")"};
    if(paired) headers.append(series.correlationTitle);
    table->setHorizontalHeaderLabels(headers);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    enableDashboardTableRowHover(table);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
    for(qsizetype i=0;i<series.values.size();++i){
        table->setItem(i,0,new QTableWidgetItem(QString::number(i+1)));
        const auto label=series.labels.value(i,QString::number(i+1));
        auto *item=new QTableWidgetItem(label);item->setToolTip(label);table->setItem(i,1,item);
        const auto exact=[](double value){return valid(value)?QString::number(value,'g',15):QStringLiteral("—");};
        table->setItem(i,2,new QTableWidgetItem(exact(series.values.at(i))));
        if(paired) table->setItem(i,3,new QTableWidgetItem(exact(series.correlation.at(i))));
    }
    layout->addWidget(table);
    auto *close=new QPushButton(localized(vi,"Close","Đóng"),dialog);
    QObject::connect(close,&QPushButton::clicked,dialog,&QDialog::accept);
    layout->addWidget(close,0,Qt::AlignRight);
    dialog->resize(680,470);dialog->open();
}

bool DashboardTelemetryGrid::addSeries(const DashboardMetricSeries &series, const QString &defaultStyle, const QString &objectName) {
    const auto sorted = sortedValues(series.values);
    if (sorted.isEmpty()) return false;
    auto *frame = panel(series.title + (series.unit.isEmpty() ? QString() : " · " + series.unit));
    frame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    auto *layout = static_cast<QVBoxLayout *>(frame->layout());
    const double mean = std::accumulate(sorted.cbegin(), sorted.cend(), 0.0) / sorted.size();
    const auto unit = chartUnit(series, vietnamese_);
    const auto summaryText = sorted.size() == 1
        ? localized(vietnamese_, "Recorded value: %1", "Giá trị ghi nhận: %1").arg(valueWithUnit(sorted.first(),unit))
        : localized(vietnamese_, "Mean %1 · Min %2 · Max %3",
                    "TB %1 · Min %2 · Max %3").arg(valueWithUnit(mean,unit), valueWithUnit(sorted.first(),unit), valueWithUnit(sorted.last(),unit));
    auto *summary = new QLabel(summaryText, frame);
    summary->setWordWrap(true); summary->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    layout->addWidget(summary);
    auto *coverage = new QLabel(localized(vietnamese_, "%1/%2 observations available", "%1/%2 quan sát có dữ liệu").arg(sorted.size()).arg(series.values.size()), frame);
    const bool adjacent = hasAdjacentValues(series);
    if (sorted.size()==1) coverage->setText(coverage->text()+" · "+localized(vietnamese_,"Single value; no observed trend","Một giá trị; chưa có xu hướng"));
    else if (!adjacent) coverage->setText(coverage->text()+" · "+localized(vietnamese_,"No consecutive observations","Không có quan sát liên tiếp"));
    else if (sorted.first()==sorted.last()) coverage->setText(coverage->text()+" · "+localized(vietnamese_,"All values equal","Mọi giá trị bằng nhau"));
    coverage->setWordWrap(true); coverage->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    layout->addWidget(coverage);
    if (!series.description.isEmpty()) {
        auto *description=new QLabel(series.description,frame);
        description->setWordWrap(true);
        description->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        layout->addWidget(description);
    }
    auto *style = new QComboBox(frame);
    style->setObjectName("verificationChartStyle");
    style->setAccessibleName(localized(vietnamese_, "Chart type", "Kiểu biểu đồ") + " · " + series.title);
    for (const auto &item : QList<QPair<QString, QString>>{{"line", localized(vietnamese_, "Line", "Đường")}, {"step", localized(vietnamese_, "Step", "Bậc")},
        {"area", localized(vietnamese_, "Area", "Miền")}, {"bar", localized(vietnamese_, "Bars", "Cột")}, {"histogram", localized(vietnamese_, "Histogram", "Phân bố")},
        {"box", localized(vietnamese_, "Box plot", "Hộp")}, {"heatmap", localized(vietnamese_, "Heatmap", "Bản đồ nhiệt")}, {"scatter", localized(vietnamese_, "Scatter", "Phân tán")}}) {
        style->addItem(item.second, item.first);
    }
    const int preferred = style->findData(defaultStyle);
    const bool singleTrend = !adjacent && trendStyle(defaultStyle);
    style->setCurrentIndex(preferred >= 0 && !singleTrend ? preferred : style->findData("bar"));
    auto *control = new QHBoxLayout;
    control->addWidget(style,1);
    auto *data = new QPushButton(localized(vietnamese_,"Data…","Dữ liệu…"),frame);
    data->setObjectName("verificationMetricData");
    connect(data,&QPushButton::clicked,frame,[frame,series,vi=vietnamese_]{ inspectMetric(frame,series,vi); });
    control->addWidget(data);layout->addLayout(control);
    auto *legend = new QLabel(frame);
    legend->setTextFormat(Qt::PlainText);
    legend->setObjectName("verificationChartLegend");
    legend->setWordWrap(true);
    legend->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    legend->setMinimumHeight(legend->fontMetrics().lineSpacing()*2+4);
    legend->setAlignment(Qt::AlignLeft|Qt::AlignTop);
    layout->addWidget(legend);
    auto *plot = new MetricPlot(series, vietnamese_, frame);
    plot->setObjectName(objectName.isEmpty() ? "verificationMetricPlot" : objectName);
    auto *detail=new QLabel(frame);detail->setObjectName("verificationMetricDetail");detail->setWordWrap(true);
    detail->setTextFormat(Qt::PlainText);
    detail->setFixedHeight(qMax(36,detail->fontMetrics().lineSpacing()*2+2));
    const auto hint=localized(vietnamese_,"Hover over an observation for its value.","Rê chuột vào quan sát để xem giá trị.");
    detail->setText(hint);
    plot->selectionChanged=[detail,hint](const QString &text){detail->setText(text.isEmpty()?hint:text);};
    const auto changeStyle=[plot,style,legend,series,vi=vietnamese_]{
        const auto current=style->currentData().toString();
        plot->setStyle(current);
        legend->setText(chartNote(series,current,vi));
        legend->updateGeometry();
    };
    changeStyle();
    connect(style, &QComboBox::currentIndexChanged, plot, changeStyle);
    layout->addWidget(plot);
    layout->addWidget(detail);
    addPanel(frame); return true;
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
