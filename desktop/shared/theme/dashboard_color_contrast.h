#pragma once

#include <QColor>

#include <cmath>

namespace DashboardColorContrast {
inline double contrastRatio(const QColor &first, const QColor &second)
{
    const auto luminance = [](const QColor &color) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return .2126 * linear(color.redF()) + .7152 * linear(color.greenF()) + .0722 * linear(color.blueF());
    };
    const auto one = luminance(first) + .05;
    const auto two = luminance(second) + .05;
    return qMax(one, two) / qMin(one, two);
}

inline QColor contrastingText(const QColor &background)
{
    return contrastRatio(Qt::black, background) >= contrastRatio(Qt::white, background) ? Qt::black : Qt::white;
}
}
