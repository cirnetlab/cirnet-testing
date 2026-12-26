#include "settings_controls.h"
bool DashboardAppearance::isLight() const
{
    return mode == Mode::Light || (mode == Mode::System && QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Dark);
}

QColor DashboardAppearance::effectiveBackground() const
{
    return background.isValid() ? background : QColor(isLight() ? "#eef3f9" : "#101925");
}

QColor DashboardAppearance::effectiveForeground() const
{
    const auto surface = effectiveBackground();
    if (foreground.isValid() && contrastRatio(foreground, surface) >= 4.5)
        return foreground;
    const QColor themeText(isLight() ? "#17263a" : "#e6eef9");
    return contrastRatio(themeText, surface) >= 4.5 ? themeText : contrastingText(surface);
}

QColor DashboardAppearance::effectiveAccent() const
{
    const auto surface = effectiveBackground();
    if (accent.isValid() && contrastRatio(accent, surface) >= 3.0)
        return accent;
    const QColor themeAccent(isLight() ? "#135ec0" : "#76b8ff");
    return contrastRatio(themeAccent, surface) >= 3.0 ? themeAccent : effectiveForeground();
}

DashboardAppearance DashboardAppearance::load(const QSettings &preferences)
{
    DashboardAppearance result;
    const auto mode = preferences.value("appearance/mode").toString();
    if (mode == "light" || (mode.isEmpty() && preferences.contains("light") && preferences.value("light").toBool()))
        result.mode = Mode::Light;
    else if (mode == "dark" || (mode.isEmpty() && preferences.contains("light") && !preferences.value("light").toBool()))
        result.mode = Mode::Dark;

    const auto density = preferences.value("appearance/density").toString();
    if (density == "compact")
        result.density = Density::Compact;
    else if (density == "comfortable")
        result.density = Density::Comfortable;
    result.accent = configuredColor(preferences, "appearance/accent");
    result.background = configuredColor(preferences, "appearance/background");
    result.foreground = configuredColor(preferences, "appearance/foreground");
    const auto family = preferences.value("appearance/fontFamily").toString();
    if (QFontDatabase::families().contains(family))
        result.fontFamily = family;
    result.interfaceSize = qBound(9, preferences.value("fontSize", result.interfaceSize).toInt(), 16);
    result.detailSize = qBound(9, preferences.value("appearance/detailSize", result.detailSize).toInt(), 20);
    result.codeSize = qBound(9, preferences.value("appearance/codeSize", result.detailSize).toInt(), 20);
    return result;
}

void DashboardAppearance::save(QSettings &preferences) const
{
    preferences.setValue("appearance/mode", mode == Mode::System ? "system" : mode == Mode::Light ? "light" : "dark");
    preferences.setValue("appearance/density", density == Density::Compact ? "compact" : density == Density::Comfortable ? "comfortable" : "standard");
    preferences.setValue("appearance/accent", accent.isValid() ? accent.name() : QString());
    preferences.setValue("appearance/background", background.isValid() ? background.name() : QString());
    preferences.setValue("appearance/foreground", foreground.isValid() ? foreground.name() : QString());
    preferences.setValue("appearance/fontFamily", fontFamily);
    preferences.setValue("appearance/detailSize", detailSize);
    preferences.setValue("appearance/codeSize", codeSize);
    preferences.setValue("light", isLight());
    preferences.setValue("fontSize", interfaceSize);
}
