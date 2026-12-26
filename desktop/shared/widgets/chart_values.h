#pragma once
#include "dashboard_color_contrast.h"
#include <QLocale>
#include <QWidget>
#include <cmath>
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

}
