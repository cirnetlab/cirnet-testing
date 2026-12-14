#include "dashboard_settings.h"
#include "dashboard_process.h"
#include "dashboard_icons.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QLabel>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QTabWidget>
#include <QUrl>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QProcess>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyleOptionButton>
#include <QVBoxLayout>
#include <QDialog>
#include <QSlider>

#include <utility>
#include <QTimer>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QSettings>
#include <QStyleHints>
#include <QToolButton>

#include <cmath>


namespace {
#if defined(Q_OS_WIN)
constexpr auto pathCase = Qt::CaseInsensitive;
constexpr auto exeSuffix = ".exe";
#else
constexpr auto pathCase = Qt::CaseSensitive;
constexpr auto exeSuffix = "";
#endif

bool localPath(const QString &path)
{
    const auto normalized = QDir::fromNativeSeparators(path);
    static const QRegularExpression control(QStringLiteral("[\\x00-\\x1f]"));
#if defined(Q_OS_WIN)
    static const QRegularExpression localDrive(QStringLiteral("\\A[A-Za-z]:/"));
    if (!localDrive.match(normalized).hasMatch())
        return false;
#endif
    return QDir::isAbsolutePath(normalized) && !normalized.startsWith("//")
        && !normalized.contains(control);
}

bool validRevision(const QString &revision)
{
    static const QRegularExpression exactCommit(QStringLiteral("\\A[a-f0-9]{40}\\z"));
    return exactCommit.match(revision).hasMatch();
}

QString canonicalDirectory(const QString &path)
{
    if (!localPath(path))
        return {};
    const QFileInfo info(path);
    const auto canonical = info.canonicalFilePath();
    return info.isDir() && localPath(canonical) ? canonical : QString{};
}

bool localFile(const QString &path, bool executable = false)
{
    if (!localPath(path))
        return false;
    const QFileInfo info(path);
    return info.isFile() && localPath(info.canonicalFilePath()) && (!executable || info.isExecutable());
}

bool worktreeRoot(const QString &root)
{
    const QFileInfo marker(QDir(root).filePath(".git"));
    return marker.isDir() || marker.isFile();
}

QString configuredTool(const QString &directory, const QString &name)
{
    return localPath(directory) ? QDir(directory).filePath(name + exeSuffix) : QString{};
}

QString firstExecutable(const QStringList &candidates, const QString &excludedDirectory = {})
{
    for (const auto &path : candidates) {
        if (!localFile(path, true))
            continue;
        const auto canonical = QFileInfo(path).canonicalFilePath();
        if (excludedDirectory.isEmpty() || !canonical.startsWith(excludedDirectory + '/', pathCase))
            return canonical;
    }
    return {};
}

QStringList pathCandidates(const QString &name)
{
    QStringList candidates;
    for (const auto &directory : qEnvironmentVariable("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts))
        candidates << configuredTool(directory, name);
    return candidates;
}

QString findGit(const QString &repository)
{
#if defined(Q_OS_WIN)
    QStringList locations;
    for (const auto *variable : {"ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA"}) {
        const auto base = qEnvironmentVariable(variable);
        if (localPath(base))
            locations << configuredTool(QDir(base).filePath(variable == QByteArray("LOCALAPPDATA") ? "Programs/Git/cmd" : "Git/cmd"), "git");
    }
#else
    QStringList locations{"/usr/bin/git", "/usr/local/bin/git"};
#endif
    return firstExecutable(locations + pathCandidates("git"), repository);
}

QString suggestRepository()
{
    for (const auto &start : {QCoreApplication::applicationDirPath(), QDir::currentPath()}) {
        auto parent = QDir(start);
        for (int level = 0; level < 8; ++level) {
            for (const auto &candidate : {parent.absolutePath(), parent.filePath("cirnet-testing"),
                                          parent.filePath("cirnet-rules")}) {
                const auto root = canonicalDirectory(candidate);
                if (!root.isEmpty() && worktreeRoot(root)
                    && QFileInfo(QDir(root).filePath("desktop/read-core.ps1")).isFile()
                    && QFileInfo(QDir(root).filePath("management/context/migration-manifest.json")).isFile()) {
                    return root;
                }
            }
            if (!parent.cdUp())
                break;
        }
    }
    return {};
}

QString suggestEngine(const QString &repository)
{
    const auto application = QCoreApplication::applicationDirPath();
    QStringList candidates{configuredTool(application, "cirnet-task")};
    if (!repository.isEmpty()) {
        const QDir root(repository);
        candidates << configuredTool(root.filePath("target/release"), "cirnet-task")
                   << configuredTool(root.filePath("target/debug"), "cirnet-task");
    }
    return firstExecutable(candidates + pathCandidates("cirnet-task"));
}

QString suggestShell()
{
#if defined(Q_OS_WIN)
    QStringList candidates;
    const auto programFiles = qEnvironmentVariable("ProgramFiles");
    if (localPath(programFiles))
        candidates << configuredTool(QDir(programFiles).filePath("PowerShell/7"), "pwsh");
#else
    QStringList candidates{"/usr/bin/pwsh", "/usr/local/bin/pwsh", "/opt/microsoft/powershell/7/pwsh"};
#endif
    return firstExecutable(candidates + pathCandidates("pwsh"));
}

QLabel *label(const char *name)
{
    auto *widget = new QLabel;
    widget->setObjectName(name);
    widget->setTextFormat(Qt::PlainText);
    widget->setWordWrap(true);
    return widget;
}

QVBoxLayout *panel(QVBoxLayout *page)
{
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    auto *contents = new QVBoxLayout(frame);
    contents->setContentsMargins(20, 17, 20, 18);
    contents->setSpacing(10);
    page->addWidget(frame);
    return contents;
}

QPushButton *button(const char *name, const char *style = "")
{
    auto *widget = new QPushButton;
    widget->setObjectName(name);
    if (*style)
        widget->setProperty(style, true);
    return widget;
}

QString pickerStart(const QString &path, bool folder)
{
    if (!localPath(path))
        return {};
    return folder ? canonicalDirectory(path) : canonicalDirectory(QFileInfo(path).absolutePath());
}


double contrastRatio(const QColor &first, const QColor &second)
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

QColor contrastingText(const QColor &background)
{
    return contrastRatio(Qt::black, background) >= contrastRatio(Qt::white, background) ? Qt::black : Qt::white;
}

constexpr auto tealAccent = "#148e86";
constexpr auto violetAccent = "#9167cd";
constexpr auto amberAccent = "#c66e28";

QColor configuredColor(const QSettings &preferences, const char *key)
{
    const auto value = preferences.value(QLatin1String(key)).toString();
    static const QRegularExpression hex(QStringLiteral("\\A#[0-9a-fA-F]{6}\\z"));
    return hex.match(value).hasMatch() ? QColor(value) : QColor();
}

QIcon colorSwatch(const QColor &color, QWidget *widget)
{
    // Render at the monitor's device-pixel ratio so swatches stay crisp on scaled desktops.
    const qreal ratio = widget->devicePixelRatioF();
    QPixmap tile(qRound(16 * ratio), qRound(16 * ratio));
    tile.setDevicePixelRatio(ratio);
    tile.fill(Qt::transparent);
    QPainter painter(&tile);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(widget->palette().color(QPalette::Mid));
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(1, 1, 14, 14), 3, 3);
    return QIcon(tile);
}

class ColorPlane final : public QWidget {
public:
    std::function<void(qreal, qreal)> changed;

    ColorPlane()
    {
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setMinimumSize(216, 190);
    }

    qreal saturation() const { return saturation_; }
    qreal brightness() const { return value_; }

    void setHsv(int hue, qreal saturation, qreal value)
    {
        hue_ = hue;
        saturation_ = saturation;
        value_ = value;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto area = colorRect();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;
        clip.addRoundedRect(area, 7, 7);
        painter.save();
        painter.setClipPath(clip);
        QLinearGradient saturation(area.topLeft(), area.topRight());
        saturation.setColorAt(0, Qt::white);
        saturation.setColorAt(1, QColor::fromHsv(hue_, 255, 255));
        painter.fillRect(area, saturation);
        QLinearGradient value(area.topLeft(), area.bottomLeft());
        value.setColorAt(0, QColor(0, 0, 0, 0));
        value.setColorAt(1, Qt::black);
        painter.fillRect(area, value);
        painter.restore();
        painter.setPen(hasFocus() ? palette().color(QPalette::Highlight) : palette().color(QPalette::Mid));
        painter.drawRoundedRect(area, 7, 7);
        const QPointF cursor(area.left() + area.width() * saturation_, area.bottom() - area.height() * value_);
        painter.setPen(QPen(Qt::black, 3));
        painter.drawEllipse(cursor, 6, 6);
        painter.setPen(QPen(Qt::white, 1.5));
        painter.drawEllipse(cursor, 6, 6);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        setFocus(Qt::MouseFocusReason);
        select(event->position());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons().testFlag(Qt::LeftButton)) select(event->position());
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        qreal saturation = saturation_, value = value_;
        const qreal step = event->modifiers().testFlag(Qt::ShiftModifier) ? .1 : .01;
        switch (event->key()) {
        case Qt::Key_Left: saturation -= step; break;
        case Qt::Key_Right: saturation += step; break;
        case Qt::Key_Up: value += step; break;
        case Qt::Key_Down: value -= step; break;
        default: QWidget::keyPressEvent(event); return;
        }
        if (changed) changed(qBound(0., saturation, 1.), qBound(0., value, 1.));
    }

private:
    QRectF colorRect() const { return QRectF(rect()).adjusted(8, 8, -8, -8); }

    void select(const QPointF &point)
    {
        const auto area = colorRect();
        if (changed) changed(qBound(0., (point.x() - area.left()) / area.width(), 1.),
                             qBound(0., (area.bottom() - point.y()) / area.height(), 1.));
    }

    int hue_ = 0;
    qreal saturation_ = 0, value_ = 0;
};

class HueSlider final : public QSlider {
public:
    HueSlider() : QSlider(Qt::Vertical)
    {
        setRange(0, 359);
        setFixedWidth(26);
        setInvertedAppearance(true);
        setInvertedControls(true);
        setFocusPolicy(Qt::StrongFocus);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto track = spectrumRect();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QLinearGradient spectrum(track.topLeft(), track.bottomLeft());
        for (int stop = 0; stop <= 6; ++stop)
            spectrum.setColorAt(stop / 6., QColor::fromHsv((stop * 60) % 360, 255, 255));
        painter.setBrush(spectrum);
        painter.setPen(hasFocus() ? palette().color(QPalette::Highlight) : palette().color(QPalette::Mid));
        painter.drawRoundedRect(track, 8, 8);
        const QPointF cursor(track.center().x(), track.top() + track.height() * value() / maximum());
        painter.setBrush(QColor::fromHsv(value(), 255, 255));
        painter.setPen(QPen(Qt::black, 3));
        painter.drawEllipse(cursor, 7, 7);
        painter.setPen(QPen(Qt::white, 1.5));
        painter.drawEllipse(cursor, 7, 7);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        setFocus(Qt::MouseFocusReason);
        select(event->position().y());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons().testFlag(Qt::LeftButton)) select(event->position().y());
    }

private:
    QRectF spectrumRect() const { return QRectF(rect()).adjusted(4, 8, -4, -8); }

    void select(qreal y)
    {
        const auto track = spectrumRect();
        setValue(qRound(qBound(0., (y - track.top()) / track.height(), 1.) * maximum()));
    }
};

class SuggestedColor final : public QPushButton {
public:
    SuggestedColor(const QColor &color, const QString &name) : color_(color)
    {
        setFixedSize(30, 30);
        setCheckable(true);
        setAutoDefault(false);
        setCursor(Qt::PointingHandCursor);
        const auto description = name + " · " + color_.name().toUpper();
        setAccessibleName(description);
        setToolTip(description);
    }

    QColor color() const { return color_; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto bounds = QRectF(rect()).adjusted(1, 1, -1, -1);
        if (isChecked() || hasFocus() || underMouse()) {
            const auto outline = palette().color(hasFocus() ? QPalette::WindowText : QPalette::Highlight);
            painter.setPen(QPen(outline, hasFocus() ? 2 : 1.5));
            painter.drawRoundedRect(bounds, 7, 7);
        }
        painter.setPen(palette().color(QPalette::Mid));
        painter.setBrush(color_);
        painter.drawRoundedRect(bounds.adjusted(3, 3, -3, -3), 5, 5);
        if (isChecked()) {
            const auto center = bounds.center();
            QPainterPath check;
            check.moveTo(center + QPointF(-4, 0));
            check.lineTo(center + QPointF(-1, 3));
            check.lineTo(center + QPointF(5, -3));
            painter.setPen(QPen(contrastingText(color_), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(check);
        }
    }

private:
    QColor color_;
};

class ColorExample final : public QWidget {
public:
    ColorExample(QString sample, QString action) : sample_(std::move(sample)), action_(std::move(action))
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        setAccessibleName(sample_ + " · " + action_);
    }

    QSize sizeHint() const override
    {
        const auto metrics = fontMetrics();
        return QSize(metrics.horizontalAdvance(sample_) + metrics.horizontalAdvance(action_) + 50,
                     qMax(48, metrics.height() + 22));
    }

    void showAppearance(const DashboardAppearance &appearance)
    {
        surface_ = appearance.effectiveBackground();
        foreground_ = appearance.effectiveForeground();
        accent_ = appearance.effectiveAccent();
        setAccessibleDescription(accent_.name().toUpper());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(palette().color(QPalette::Mid));
        painter.setBrush(surface_);
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 8, 8);
        const auto metrics = fontMetrics();
        const int badgeWidth = metrics.horizontalAdvance(action_) + 20;
        const int badgeHeight = metrics.height() + 10;
        const QRect badge(width() - badgeWidth - 10, (height() - badgeHeight) / 2, badgeWidth, badgeHeight);
        const QRect caption(12, 0, badge.left() - 22, height());
        painter.setPen(foreground_);
        painter.drawText(caption, Qt::AlignVCenter, metrics.elidedText(sample_, Qt::ElideRight, caption.width()));
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent_);
        painter.drawRoundedRect(badge, 5, 5);
        painter.setPen(contrastingText(accent_));
        painter.drawText(badge, Qt::AlignCenter, action_);
    }

private:
    QString sample_, action_;
    QColor surface_, foreground_, accent_;
};

class ThemeCard final : public QPushButton {
public:
    explicit ThemeCard(DashboardAppearance::Mode mode) : mode_(mode)
    {
        setCheckable(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override { return {150, fontMetrics().height() + 70}; }
    QSize minimumSizeHint() const override { return {82, sizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStyleOptionButton option;
        initStyleOption(&option);
        option.text.clear();
        QPainter painter(this);
        style()->drawControl(QStyle::CE_PushButton, &option, &painter, this);
        painter.setRenderHint(QPainter::Antialiasing);

        const QRectF preview(12, 9, width() - 24, 42);
        const auto draw = [&painter](const QRectF &area, bool light) {
            const QColor surface(light ? "#eef3f9" : "#182535");
            const QColor pane(light ? "#ffffff" : "#263749");
            const QColor line(light ? "#b3c1d4" : "#657b92");
            painter.setPen(line);
            painter.setBrush(surface);
            painter.drawRoundedRect(area, 4, 4);
            const auto panel = area.adjusted(area.width() * .25 + 3, 6, -4, -6);
            painter.setBrush(pane);
            painter.drawRoundedRect(panel, 3, 3);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(light ? "#135ec0" : "#76b8ff"));
            painter.drawRoundedRect(QRectF(area.x() + 3, area.y() + 10, area.width() * .15, 3), 1.5, 1.5);
            painter.setBrush(line);
            painter.drawRoundedRect(QRectF(panel.x() + 4, panel.y() + 7, (panel.width() - 8) * .85, 3), 1.5, 1.5);
            painter.drawRoundedRect(QRectF(panel.x() + 4, panel.y() + 15, (panel.width() - 8) * .6, 3), 1.5, 1.5);
        };
        if (mode_ == DashboardAppearance::Mode::System) {
            draw(preview.adjusted(0, 0, -.5 * preview.width() - 1, 0), true);
            draw(preview.adjusted(.5 * preview.width() + 1, 0, 0, 0), false);
        } else {
            draw(preview, mode_ == DashboardAppearance::Mode::Light);
        }

        const auto caption = rect().adjusted(14, 58, -32, -7);
        painter.setPen(palette().color(QPalette::ButtonText));
        painter.drawText(caption, Qt::AlignVCenter | Qt::AlignLeft, fontMetrics().elidedText(text(), Qt::ElideRight, caption.width()));
        const QPoint indicator(width() - 21, caption.center().y());
        if (isChecked()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(palette().color(QPalette::Highlight));
            painter.drawEllipse(indicator, 7, 7);
            painter.setPen(QPen(palette().color(QPalette::HighlightedText), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(QPolygon{indicator + QPoint(-3, 0), indicator + QPoint(-1, 2),
                                          indicator + QPoint(3, -2)});
        } else {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(palette().color(QPalette::Mid), 1.5));
            painter.drawEllipse(indicator, 6, 6);
        }
    }

private:
    DashboardAppearance::Mode mode_;
};
}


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

template<class T>
void DashboardSettings::caption(T *widget, const char *english, const char *vietnamese)
{
    captions_.append([widget, english, vietnamese](bool localized) {
        widget->setText(QString::fromUtf8(localized ? vietnamese : english));
    });
}

DashboardSettings::DashboardSettings(const DashboardConnection &connection, bool light, bool vietnamese,
                                     int fontSize, bool autoRefresh, QWidget *parent)
    : QWidget(parent), appliedConnection_(connection)
{
    setObjectName("dashboardSettings");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *scroll = new QScrollArea;
    scroll->setObjectName("settingsScroll");
    scroll->viewport()->setObjectName("dashboardViewport");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setSizeAdjustPolicy(QAbstractScrollArea::AdjustIgnored);
    auto *body = new QWidget;
    body->setObjectName("dashboardContent");
    auto *page = new QVBoxLayout(body);
    page->setContentsMargins(0, 0, 0, 0);
    page->setSpacing(14);
    scroll->setWidget(body);
    layout->addWidget(scroll, 1);


    auto *appearance = panel(page);
    auto *appearanceHeader = new QHBoxLayout;
    auto *appearanceTitle = label("panelTitle");
    caption(appearanceTitle, "Appearance", "Giao diện");
    appearanceHeader->addWidget(appearanceTitle, 1);
    auto *reset = button("settingsResetAppearance", "textAction");
    caption(reset, "Reset appearance", "Khôi phục giao diện");
    appearanceHeader->addWidget(reset);
    appearance->addLayout(appearanceHeader);

    auto *themes = new QHBoxLayout;
    themes->setSpacing(10);
    themes_ = new QButtonGroup(this);
    using Mode = DashboardAppearance::Mode;
    using Density = DashboardAppearance::Density;
    const auto themeCard = [this, themes](Mode mode, const char *name, const char *english, const char *vietnamese) {
        auto *card = new ThemeCard(mode);
        card->setObjectName(name);
        themes_->addButton(card, static_cast<int>(mode));
        caption(card, english, vietnamese);
        themes->addWidget(card, 1);
    };
    themeCard(Mode::System, "settingsSystem", "System", "Hệ thống");
    themeCard(Mode::Light, "settingsLight", "Light", "Sáng");
    themeCard(Mode::Dark, "settingsDark", "Dark", "Tối");
    appearance->addLayout(themes);

    const auto row = [this](QVBoxLayout *panel, QWidget *control, QWidget *buddy,
                           const char *english, const char *vietnamese, const char *description, const char *moTa) {
        auto *line = new QFrame;
        line->setObjectName("panelDivider");
        line->setFrameShape(QFrame::HLine);
        panel->addWidget(line);
        auto *layout = new QHBoxLayout;
        layout->setSpacing(16);
        layout->setContentsMargins(0, 3, 0, 3);
        auto *copy = new QVBoxLayout;
        copy->setSpacing(3);
        auto *title = label("");
        caption(title, english, vietnamese);
        title->setBuddy(buddy);
        copy->addWidget(title);
        auto *subtitle = label("meta");
        caption(subtitle, description, moTa);
        copy->addWidget(subtitle);
        layout->addLayout(copy, 1);
        layout->addWidget(control, 0, Qt::AlignVCenter);
        panel->addLayout(layout);
    };
    const auto choice = [](const char *name) {
        auto *box = new QComboBox;
        box->setObjectName(name);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(11);
        return box;
    };
    const auto addChoices = [this](QComboBox *box, const char *english, const char *vietnamese, const QVariant &data) {
        const auto index = box->count();
        box->addItem(QString{}, data);
        captions_.append([box, index, english, vietnamese](bool localized) {
            box->setItemText(index, QString::fromUtf8(localized ? vietnamese : english));
        });
    };

    auto *accentControls = new QWidget;
    auto *accentLayout = new QHBoxLayout(accentControls);
    accentLayout->setContentsMargins(0, 0, 0, 0);
    accentLayout->setSpacing(7);
    accentPreset_ = choice("settingsAccentPreset");
    addChoices(accentPreset_, "CIRNET", "CIRNET", QString{});
    addChoices(accentPreset_, "Teal", "Xanh ngọc", QString::fromLatin1(tealAccent));
    addChoices(accentPreset_, "Violet", "Tím", QString::fromLatin1(violetAccent));
    addChoices(accentPreset_, "Amber", "Hổ phách", QString::fromLatin1(amberAccent));
    addChoices(accentPreset_, "Custom", "Tùy chỉnh", QStringLiteral("custom"));
    accentLayout->addWidget(accentPreset_);
    accentColor_ = button("settingsAccentColor");
    accentLayout->addWidget(accentColor_);
    row(appearance, accentControls, accentPreset_, "&Accent", "&Màu nhấn",
        "Used for selection, links and focus.", "Dùng cho lựa chọn, liên kết và tiêu điểm.");

    fontFamily_ = choice("settingsFont");
    addChoices(fontFamily_, "Default", "Mặc định", QString{});
    for (const auto &family : QFontDatabase::families()) {
        if (!family.startsWith(u'@') && QFontDatabase::isSmoothlyScalable(family))
            fontFamily_->addItem(family, family);
    }
    row(appearance, fontFamily_, fontFamily_, "Interface &font", "&Phông chữ giao diện",
        "Applies to the whole workspace.", "Áp dụng cho toàn bộ không gian làm việc.");

    auto *advanced = new QToolButton;
    advanced->setObjectName("settingsAdvanced");
    advanced->setCheckable(true);
    advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setDashboardDisclosureIcon(advanced, false);
    advanced->setFocusPolicy(Qt::StrongFocus);
    caption(advanced, "Advanced", "Nâng cao");
    appearance->addWidget(advanced, 0, Qt::AlignLeft);
    auto *advancedOptions = new QWidget;
    advancedOptions->setObjectName("settingsAdvancedOptions");
    auto *advancedRows = new QVBoxLayout(advancedOptions);
    advancedRows->setContentsMargins(0, 0, 0, 0);
    advancedRows->setSpacing(9);
    appearance->addWidget(advancedOptions);
    advancedOptions->hide();
    connect(advanced, &QToolButton::toggled, advancedOptions, [advanced, advancedOptions](bool expanded) {
        setDashboardDisclosureIcon(advanced, expanded);
        advancedOptions->setVisible(expanded);
    });
    backgroundColor_ = button("settingsBackground");
    foregroundColor_ = button("settingsForeground");
    row(advancedRows, backgroundColor_, backgroundColor_, "&Background", "Màu &nền",
        "Canvas and workspace surfaces.", "Nền và các vùng làm việc.");
    row(advancedRows, foregroundColor_, foregroundColor_, "Fore&ground", "Màu &chữ",
        "Text color with automatic contrast fallback.", "Màu chữ có màu dự phòng theo độ tương phản.");

    textSize_ = choice("settingsTextSize");
    detailSize_ = choice("settingsDetailSize");
    codeSize_ = choice("settingsCodeSize");
    for (int size = 9; size <= 20; ++size) {
        if (size <= 16)
            textSize_->addItem(QStringLiteral("%1 pt").arg(size), size);
        detailSize_->addItem(QStringLiteral("%1 pt").arg(size), size);
        codeSize_->addItem(QStringLiteral("%1 pt").arg(size), size);
    }
    row(advancedRows, textSize_, textSize_, "Interface text si&ze", "Cỡ chữ &giao diện",
        "Navigation and workspace controls.", "Điều hướng và các nút điều khiển.");
    row(advancedRows, detailSize_, detailSize_, "&Document text", "Cỡ chữ &tài liệu",
        "Documents and evidence in the reader.", "Tài liệu và bằng chứng trong khung đọc.");
    row(advancedRows, codeSize_, codeSize_, "&Code and log text", "Cỡ chữ mã và &nhật ký",
        "Command output, logs and editable code.", "Đầu ra lệnh, nhật ký và mã có thể sửa.");

    density_ = choice("settingsDensity");
    addChoices(density_, "Compact", "Gọn", static_cast<int>(Density::Compact));
    addChoices(density_, "Standard", "Tiêu chuẩn", static_cast<int>(Density::Standard));
    addChoices(density_, "Comfortable", "Thoáng", static_cast<int>(Density::Comfortable));
    row(advancedRows, density_, density_, "&Density", "Mật độ &hiển thị",
        "Controls the spacing of rows and actions.", "Điều chỉnh khoảng cách của hàng và thao tác.");

    contrastNotice_ = label("notice");
    captions_.append([this](bool localized) {
        contrastNotice_->setAccessibleName(QString::fromUtf8(localized ? "Độ tương phản giao diện" : "Appearance contrast"));
    });
    appearance->addWidget(contrastNotice_);
    connect(themes_, &QButtonGroup::idClicked, this, [this](int id) {
        draft_.mode = static_cast<Mode>(id);
        saveAppearance();
    });
    connect(accentPreset_, &QComboBox::activated, this, [this](int index) {
        const auto selection = accentPreset_->itemData(index).toString();
        if (selection == "custom")
            pickAppearanceColor(&DashboardAppearance::accent, draft_.effectiveAccent());
        else {
            draft_.accent = QColor(selection);
            saveAppearance();
        }
    });
    connect(accentColor_, &QPushButton::clicked, this, [this] {
        pickAppearanceColor(&DashboardAppearance::accent, draft_.effectiveAccent());
    });
    connect(backgroundColor_, &QPushButton::clicked, this, [this] {
        pickAppearanceColor(&DashboardAppearance::background, draft_.effectiveBackground());
    });
    connect(foregroundColor_, &QPushButton::clicked, this, [this] {
        pickAppearanceColor(&DashboardAppearance::foreground, draft_.effectiveForeground());
    });
    for (auto *box : {fontFamily_, textSize_, detailSize_, codeSize_, density_}) {
        connect(box, &QComboBox::currentIndexChanged, this, [this] {
            if (updatingAppearance_)
                return;
            draft_.fontFamily = fontFamily_->currentData().toString();
            draft_.interfaceSize = textSize_->currentData().toInt();
            draft_.detailSize = detailSize_->currentData().toInt();
            draft_.codeSize = codeSize_->currentData().toInt();
            draft_.density = static_cast<Density>(density_->currentData().toInt());
            saveAppearance();
        });
    }
    connect(reset, &QPushButton::clicked, this, [this] {
        draft_ = DashboardAppearance{};
        saveAppearance();
    });


    auto *workspace = panel(page);
    auto *workspaceTitle = label("panelTitle");
    caption(workspaceTitle, "Workspace", "Không gian làm việc");
    workspace->addWidget(workspaceTitle);
    auto *workspaceIntro = label("meta");
    caption(workspaceIntro, "Choose trusted local paths and pin the CIRNET Testing commit used for historical records.",
            "Chọn các đường dẫn cục bộ tin cậy và cố định commit CIRNET Testing dùng cho hồ sơ lịch sử.");
    workspace->addWidget(workspaceIntro);
    useSuggestions_ = button("workspaceUseSuggestions", "textAction");
    caption(useSuggestions_, "Use suggested paths", "Dùng đường dẫn đề xuất");
    workspace->addWidget(useSuggestions_, 0, Qt::AlignLeft);

    const auto field = [this, workspace](const char *name, const QString &value,
                                        const char *english, const char *vietnamese, QPushButton *action) {
        auto *entry = new QLineEdit(value);
        entry->setObjectName(name);
        entry->setMinimumWidth(75);
        entry->setClearButtonEnabled(true);
        auto *title = label("");
        caption(title, english, vietnamese);
        title->setBuddy(entry);
        auto *row = new QVBoxLayout;
        row->setSpacing(4);
        row->addWidget(title);
        auto *controls = new QHBoxLayout;
        controls->setSpacing(8);
        controls->addWidget(entry, 1);
        controls->addWidget(action);
        row->addLayout(controls);
        workspace->addLayout(row);
        return entry;
    };
    const auto browseAction = [this](const char *name) {
        auto *action = button(name);
        caption(action, "Browse…", "Duyệt…");
        return action;
    };

    auto *browseRepository = browseAction("workspaceBrowseRepository");
    repository_ = field("workspaceRepository", connection.repository, "&CIRNET Testing checkout", "Kho &CIRNET Testing", browseRepository);
    connect(browseRepository, &QPushButton::clicked, this, [this] {
        const auto selected = QFileDialog::getExistingDirectory(this, text("Select the CIRNET Testing checkout", "Chọn kho CIRNET Testing"),
                                                                 pickerStart(repository_->text(), true));
        if (selected.isEmpty()) return;
        repository_->setText(QDir::toNativeSeparators(selected));
        connectionSaveTimer_.start();
    });

    resolveHead_ = button("workspaceResolveHead");
    caption(resolveHead_, "Use current HEAD", "Dùng HEAD hiện tại");
    revision_ = field("workspaceRevision", connection.revision, "Pinned source &commit", "&Commit nguồn đã cố định", resolveHead_);
    auto *browseEngine = browseAction("workspaceBrowseEngine");
    engine_ = field("workspaceEngine", connection.engine, "Task &Engine", "Task &Engine", browseEngine);
    auto *browseShell = browseAction("workspaceBrowsePowerShell");
    shell_ = field("workspacePowerShell", connection.shell, "&PowerShell", "&PowerShell", browseShell);
    auto *browseProfile = browseAction("workspaceBrowseProfile");
    profile_ = field("workspaceProfile", connection.profile, "&Evidence profile (optional)",
                     "Hồ sơ &bằng chứng (tùy chọn)", browseProfile);

    const auto pickFile = [this](QPushButton *action, QLineEdit *entry,
                                 const char *english, const char *vietnamese, bool profile) {
        connect(action, &QPushButton::clicked, this, [this, entry, english, vietnamese, profile] {
            const auto filter = profile ? text("JSON profiles (*.json);;All files (*)", "Hồ sơ JSON (*.json);;Tất cả tệp (*)")
                                       : text("All files (*)", "Tất cả tệp (*)");
            const auto selected = QFileDialog::getOpenFileName(this, text(english, vietnamese),
                                                               pickerStart(entry->text(), false), filter);
            if (selected.isEmpty()) return;
            entry->setText(QDir::toNativeSeparators(selected));
            connectionSaveTimer_.start();
        });
    };
    pickFile(browseEngine, engine_, "Select the Task Engine", "Chọn Task Engine", false);
    pickFile(browseShell, shell_, "Select PowerShell", "Chọn PowerShell", false);
    pickFile(browseProfile, profile_, "Select the evidence profile", "Chọn hồ sơ bằng chứng", true);

    fixture_ = new QCheckBox;
    fixture_->setObjectName("workspaceFixture");
    fixture_->setChecked(connection.fixture);
    caption(fixture_, "Isolated fixtures (this session)",
            "Dữ liệu thử nghiệm cô lập (phiên này)");
    workspace->addWidget(fixture_);
    status_ = label("workspaceStatus");
    status_->setWordWrap(true);
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    workspace->addWidget(status_);

    auto *storage = panel(page);
    auto *storageTitle = label("panelTitle");
    caption(storageTitle, "Storage", "Lưu trữ");
    storage->addWidget(storageTitle);
    storagePath_ = label("workspaceStoragePath");
    storagePath_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    storagePath_->setWordWrap(true);
    storage->addWidget(storagePath_);
    auto *manageStorage = new QPushButton;
    manageStorage->setObjectName("manageStorage");
    caption(manageStorage, "Manage storage", "Quản lý lưu trữ");
    storage->addWidget(manageStorage, 0, Qt::AlignLeft);
    connect(manageStorage, &QPushButton::clicked, this, &DashboardSettings::openStorage);

    auto *preferences = panel(page);
    auto *preferencesTitle = label("panelTitle");
    caption(preferencesTitle, "Preferences", "Tùy chọn");
    preferences->addWidget(preferencesTitle);
    language_ = choice("settingsLanguage");
    language_->addItems({QStringLiteral("English"), QStringLiteral("Tiếng Việt")});
    language_->setCurrentIndex(vietnamese ? 1 : 0);
    row(preferences, language_, language_, "&Language", "&Ngôn ngữ",
        "Language of Dashboard controls and status messages.", "Ngôn ngữ của nút điều khiển và thông báo trạng thái.");
    autoRefresh_ = new QCheckBox;
    autoRefresh_->setObjectName("settingsAutoRefresh");
    autoRefresh_->setChecked(autoRefresh);
    caption(autoRefresh_, "Enabled", "Bật");
    row(preferences, autoRefresh_, autoRefresh_, "Auto-&refresh", "Tự làm &mới",
        "Refresh workspace data in the background.", "Làm mới dữ liệu không gian làm việc trong nền.");

    page->addStretch(1);

    lookupTimer_.setSingleShot(true);
    connect(&lookupTimer_, &QTimer::timeout, this, [this] {
        stopGit();
        showMessage(Message::HeadTimedOut);
    });
    connect(useSuggestions_, &QPushButton::clicked, this, &DashboardSettings::useSuggestions);
    connect(resolveHead_, &QPushButton::clicked, this, [this] { resolveRevision(); });
    connectionSaveTimer_.setSingleShot(true);
    connect(&connectionSaveTimer_, &QTimer::timeout, this, [this] { saveConnection(); });
    for (auto *entry : {repository_, revision_, engine_, shell_, profile_})
        connect(entry, &QLineEdit::editingFinished, this, [this] { connectionSaveTimer_.start(); });
    const auto savePreferences = [this] {
        emit preferencesChanged(language_->currentIndex() == 1, autoRefresh_->isChecked());
    };
    connect(language_, &QComboBox::currentIndexChanged, this, savePreferences);
    connect(autoRefresh_, &QCheckBox::toggled, this, savePreferences);
    connect(repository_, &QLineEdit::textChanged, this, [this] {
        if (!inferredRevision_.isEmpty() && revision_->text() == inferredRevision_)
            revision_->clear();
        inferredRevision_.clear();
        connectionEdited();
    });
    connect(revision_, &QLineEdit::textChanged, this, [this] {
        inferredRevision_.clear();
        connectionEdited();
    });
    for (auto *entry : {engine_, shell_, profile_})
        connect(entry, &QLineEdit::textChanged, this, &DashboardSettings::connectionEdited);
    connect(fixture_, &QCheckBox::toggled, this, [this] {
        connectionEdited();
        connectionSaveTimer_.start();
    });
    DashboardAppearance initial;
    initial.mode = light ? Mode::Light : Mode::Dark;
    initial.interfaceSize = qBound(9, fontSize, 16);
    setAppearance(initial);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { updateAppearanceControls(); });
    retranslate(vietnamese);
}

DashboardSettings::~DashboardSettings()
{
    stopGit();
}

QString DashboardSettings::text(const char *english, const char *vietnamese) const
{
    return QString::fromUtf8(vietnamese_ ? vietnamese : english);
}

void DashboardSettings::retranslate(bool vietnamese)
{
    vietnamese_ = vietnamese;
    for (const auto &setCaption : captions_)
        setCaption(vietnamese_);

    revision_->setPlaceholderText(text("40-character commit SHA", "Mã SHA của commit gồm 40 ký tự"));
    updateAppearanceControls();
    showMessage(message_);
}

void DashboardSettings::showMessage(Message message)
{
    message_ = message;
    QString description;
    switch (message) {
    case Message::ActiveVerification:
        description = text("Connection changes will be saved after the active run ends.",
                           "Thay đổi kết nối sẽ được lưu sau khi lượt chạy hiện tại kết thúc.");
        break;
    case Message::None:
        break;
    case Message::NoSuggestions:
        description = text("No local suggestions for the empty fields. Browse to choose the paths.",
                           "Không tìm thấy đường dẫn cục bộ cho các mục trống. Chọn đường dẫn bằng nút Duyệt.");
        break;
    case Message::SuggestionsUsed:
        description = text("Suggested paths filled in. Complete the workspace fields to save them.",
                           "Đã điền đường dẫn đề xuất. Hoàn tất các trường kết nối để lưu.");
        break;
    case Message::InvalidRepository:
        description = text("Choose the root of an existing local CIRNET Testing worktree.",
                           "Chọn thư mục gốc của một cây làm việc CIRNET Testing cục bộ hiện có.");
        break;
    case Message::InvalidRevision:
        description = text("Enter a lowercase, 40-character commit SHA or choose Use current HEAD.",
                           "Nhập mã SHA của commit gồm 40 ký tự viết thường hoặc chọn Dùng HEAD hiện tại.");
        break;
    case Message::InvalidEngine:
        description = text("Choose the local cirnet-task executable.", "Chọn tệp thực thi cirnet-task cục bộ.");
        break;
    case Message::InvalidShell:
        description = text("Choose a local PowerShell 7.2 or newer executable.",
                           "Chọn tệp thực thi PowerShell 7.2 trở lên trên máy này.");
        break;
    case Message::InvalidProfile:
        description = text("Choose an existing local evidence profile. Developer fixtures require a profile.",
                           "Chọn hồ sơ bằng chứng cục bộ hiện có. Chế độ thử nghiệm yêu cầu hồ sơ.");
        break;
    case Message::GitMissing:
        description = text("Local Git was unavailable. Enter the exact commit SHA.",
                           "Không tìm thấy Git cục bộ. Nhập mã SHA của commit chính xác.");
        break;
    case Message::ResolvingHead:
        description = text("Reading local HEAD…", "Đang đọc HEAD cục bộ…");
        break;
    case Message::HeadUnavailable:
        description = text("Git could not verify a 40-character HEAD commit in this worktree.",
                           "Git không thể xác minh commit HEAD có mã SHA 40 ký tự trong cây làm việc này.");
        break;
    case Message::HeadTimedOut:
        description = text("Reading local HEAD timed out. Try again or enter the exact commit SHA.",
                           "Đã hết thời gian đọc HEAD cục bộ. Hãy thử lại hoặc nhập mã SHA của commit chính xác.");
        break;
    case Message::HeadResolved:
        description = text("Local HEAD resolved.", "Đã tìm thấy HEAD cục bộ.");
        break;
    case Message::CheckingRevision:
        description = text("Checking the pinned commit…", "Đang xác minh commit đã ghim…");
        break;
    case Message::RevisionUnavailable:
        description = text("The pinned commit is unavailable in this worktree.", "Commit đã ghim không có trong cây làm việc này.");
        break;
    case Message::ConnectionSaved:
        description = text("Connection saved.", "Đã lưu kết nối.");
        break;
    }
    status_->setText(description);
    status_->setVisible(!description.isEmpty());
    const bool missingPath = repository_->text().trimmed().isEmpty() || engine_->text().trimmed().isEmpty()
                          || shell_->text().trimmed().isEmpty();
    useSuggestions_->setEnabled(missingPath && !git_);
}

void DashboardSettings::useSuggestions()
{
    bool filled = false;
    const auto fillBlank = [&filled](QLineEdit *field, const QString &path) {
        if (field->text().trimmed().isEmpty() && !path.isEmpty()) {
            field->setText(QDir::toNativeSeparators(path));
            filled = true;
        }
    };

    if (repository_->text().trimmed().isEmpty())
        fillBlank(repository_, suggestRepository());
    if (engine_->text().trimmed().isEmpty())
        fillBlank(engine_, suggestEngine(canonicalDirectory(repository_->text().trimmed())));
    if (shell_->text().trimmed().isEmpty())
        fillBlank(shell_, suggestShell());
    showMessage(filled ? Message::SuggestionsUsed : Message::NoSuggestions);
    if (filled && validRevision(revision_->text().trimmed())) connectionSaveTimer_.start();
}

void DashboardSettings::resolveRevision(const QString &revision)
{
    connectionSaveTimer_.stop();
    lookupRevision_ = revision;
    lookupRepository_ = canonicalDirectory(repository_->text().trimmed());
    if (lookupRepository_.isEmpty() || !worktreeRoot(lookupRepository_)) {
        showMessage(Message::InvalidRepository);
        return;
    }
    gitProgram_ = findGit(lookupRepository_);
    if (gitProgram_.isEmpty()) {
        showMessage(Message::GitMissing);
        return;
    }
    lookupTimer_.start(4000);
    runGit(true);
}

void DashboardSettings::runGit(bool verifyRoot)
{
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto &name : environment.keys()) {
        if (name.startsWith("GIT_", Qt::CaseInsensitive))
            environment.remove(name);
    }
    // Ignore ambient Git overrides and disable transports, including partial clone fetch.
    environment.insert("GIT_CONFIG_NOSYSTEM", "1");
#if defined(Q_OS_WIN)
    // Git for Windows expects NUL for its config path.
    environment.insert("GIT_CONFIG_GLOBAL", "NUL");
#else
    environment.insert("GIT_CONFIG_GLOBAL", QProcess::nullDevice());
#endif
    environment.insert("GIT_NO_LAZY_FETCH", "1");
    environment.insert("GIT_ALLOW_PROTOCOL", "");
    environment.insert("GIT_TERMINAL_PROMPT", "0");

    DashboardCommand command;
    command.program = gitProgram_;
    command.directory = lookupRepository_;
    command.environment = std::move(environment);
    command.outputLimit = command.diagnosticLimit = 8192;
    command.arguments = {"--no-optional-locks", "--no-replace-objects", "--no-pager", "-c", "core.fsmonitor=false", "rev-parse"};
    if (verifyRoot)
        command.arguments << "--show-toplevel";
    else
        command.arguments << "--verify" << (lookupRevision_.isEmpty() ? "HEAD" : lookupRevision_) + "^{commit}";

    auto *process = new DashboardProcess(std::move(command), this);
    git_ = process;
    connect(process, &DashboardProcess::completed, this,
            [this, process, verifyRoot](const DashboardCommandResult &reply) {
        if (process != git_) return;
        const auto result = QString::fromUtf8(reply.output.trimmed());
        if (reply.failure == DashboardCommandResult::Failure::FailedToStart) {
            stopGit();
            showMessage(Message::GitMissing);
            return;
        }
        if (reply.exitCode != 0 || reply.failure != DashboardCommandResult::Failure::None
            || (verifyRoot ? canonicalDirectory(result).compare(lookupRepository_, pathCase) != 0
                           : !validRevision(result) || (!lookupRevision_.isEmpty() && result != lookupRevision_))) {
            stopGit();
            showMessage(lookupRevision_.isEmpty() ? Message::HeadUnavailable : Message::RevisionUnavailable);
            return;
        }
        if (verifyRoot) {
            git_ = nullptr;
            process->deleteLater();
            runGit(false);
            return;
        }
        stopGit();
        if (lookupRevision_.isEmpty()) {
            inferredRevision_ = result;
            const QSignalBlocker revisionSignals(revision_);
            revision_->setText(result);
        }
        auto next = connectionDraft();
        next.repository = QDir::toNativeSeparators(lookupRepository_);
        if (lookupRevision_.isEmpty()) saveConnection(true);
        else commitConnection(next, Message::ConnectionSaved);
    });

    resolveHead_->setEnabled(false);
    showMessage(lookupRevision_.isEmpty() ? Message::ResolvingHead : Message::CheckingRevision);
}

void DashboardSettings::stopGit()
{
    lookupTimer_.stop();
    if (auto *process = std::exchange(git_, nullptr)) {
        process->cancel();
        process->deleteLater();
    }
    resolveHead_->setEnabled(true);
}


void DashboardSettings::setAppearance(const DashboardAppearance &appearance)
{
    appearance_ = draft_ = appearance;
    updateAppearanceControls();
}

void DashboardSettings::previewAppearance()
{
    updateAppearanceControls();
    emit appearancePreviewRequested(draft_);
}

void DashboardSettings::saveAppearance()
{
    updateAppearanceControls();
    if (appearance_ == draft_) return;
    appearance_ = draft_;
    emit appearanceApplied(appearance_);
}

void DashboardSettings::updateColorButton(QPushButton *control, const QColor &requested, const QColor &effective)
{
    const auto current = requested.isValid() ? requested : effective;
    control->setText(current.name().toUpper());
    control->setIcon(colorSwatch(effective, control));
    control->setToolTip(requested.isValid()
        ? text("Change this color", "Đổi màu này")
        : text("Change the default color for this theme", "Đổi màu mặc định của giao diện này"));
}

void DashboardSettings::updateAppearanceControls()
{
    updatingAppearance_ = true;
    if (auto *theme = themes_->button(static_cast<int>(draft_.mode)))
        theme->setChecked(true);
    fontFamily_->setCurrentIndex(qMax(0, fontFamily_->findData(draft_.fontFamily)));
    textSize_->setCurrentIndex(textSize_->findData(draft_.interfaceSize));
    detailSize_->setCurrentIndex(detailSize_->findData(draft_.detailSize));
    codeSize_->setCurrentIndex(codeSize_->findData(draft_.codeSize));
    density_->setCurrentIndex(density_->findData(static_cast<int>(draft_.density)));
    const auto index = accentPreset_->findData(draft_.accent.isValid() ? draft_.accent.name() : QString());
    accentPreset_->setCurrentIndex(index < 0 ? accentPreset_->findData("custom") : index);

    auto defaultTheme = draft_;
    defaultTheme.accent = QColor();
    accentPreset_->setItemIcon(0, colorSwatch(defaultTheme.effectiveAccent(), accentPreset_));
    for (int index = 1; index + 1 < accentPreset_->count(); ++index)
        accentPreset_->setItemIcon(index, colorSwatch(QColor(accentPreset_->itemData(index).toString()), accentPreset_));
    accentPreset_->setItemIcon(accentPreset_->count() - 1, colorSwatch(draft_.effectiveAccent(), accentPreset_));

    updateColorButton(accentColor_, draft_.accent, draft_.effectiveAccent());
    updateColorButton(backgroundColor_, draft_.background, draft_.effectiveBackground());
    updateColorButton(foregroundColor_, draft_.foreground, draft_.effectiveForeground());
    contrastNotice_->setText(text("A requested color has low contrast. The preview uses an accessible fallback.",
                                  "Màu đã chọn có độ tương phản thấp. Bản xem trước dùng màu thay thế dễ đọc."));
    contrastNotice_->setVisible((draft_.foreground.isValid() && draft_.foreground != draft_.effectiveForeground())
        || (draft_.accent.isValid() && draft_.accent != draft_.effectiveAccent()));
    storagePath_->setText(appliedConnection_.verificationStorage.isEmpty()
        ? text("Configure the shared root and inspect checkpoints, build output and verification evidence.",
               "Cấu hình thư mục chung và kiểm tra điểm lưu, bản dựng và bằng chứng kiểm chứng.")
        : text("Verification evidence: ", "Bằng chứng kiểm chứng: ")
            + QDir::toNativeSeparators(appliedConnection_.verificationStorage));
    updatingAppearance_ = false;
}

namespace {
class StorageDialog final : public QDialog {
public:
    StorageDialog(DashboardConnection connection, bool vietnamese, std::function<bool()> canConfigure,
                  std::function<void()> configurationChanged, QWidget *parent)
        : QDialog(parent), connection_(std::move(connection)), vietnamese_(vietnamese),
          canConfigure_(std::move(canConfigure)), configurationChanged_(std::move(configurationChanged))
    {
        setObjectName("storageManager");
        setWindowTitle(trText("Storage management", "Quản lý lưu trữ"));
        setAttribute(Qt::WA_DeleteOnClose);
        resize(900, 650);
        auto *layout = new QVBoxLayout(this);
        auto *heading = label("panelTitle");
        heading->setText(windowTitle());
        layout->addWidget(heading);
        tabs_ = new QTabWidget;
        tabs_->setObjectName("storageTabs");
        layout->addWidget(tabs_, 1);

        buildGeneral();
        buildRepositories();
        buildLifecycle();

        auto *footer = new QDialogButtonBox(QDialogButtonBox::Close);
        footer->button(QDialogButtonBox::Close)->setText(trText("Close", "Đóng"));
        connect(footer, &QDialogButtonBox::rejected, this, &StorageDialog::reject);
        layout->addWidget(footer);
        connect(tabs_, &QTabWidget::currentChanged, this, &StorageDialog::loadVisibleCatalog);
        updateControls();
        QTimer::singleShot(0, this, [this] { inspect(true); });
    }

    void reject() override
    {
        if (!mutating_) QDialog::reject();
    }

private:
    struct Review {
        QStringList arguments;
        QString fingerprint;
    };

    QString trText(const char *english, const char *vietnamese) const
    {
        return QString::fromUtf8(vietnamese_ ? vietnamese : english);
    }

    QLabel *message(const char *name)
    {
        auto *widget = label(name);
        widget->setTextFormat(Qt::PlainText);
        widget->setTextInteractionFlags(Qt::TextSelectableByMouse);
        widget->setWordWrap(true);
        return widget;
    }

    QPushButton *button(const QString &text, const char *name, bool primary = false)
    {
        auto *widget = new QPushButton(text);
        widget->setObjectName(name);
        if (primary) widget->setProperty("primary", true);
        return widget;
    }

    QVBoxLayout *page(const QString &title, QVBoxLayout **footer = nullptr)
    {
        auto *scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->viewport()->setObjectName("dashboardViewport");
        auto *body = new QWidget;
        body->setObjectName("dashboardContent");
        auto *layout = new QVBoxLayout(body);
        layout->setContentsMargins(12, 12, 12, 8);
        scroll->setWidget(body);
        if (footer) {
            auto *surface = new QWidget;
            *footer = new QVBoxLayout(surface);
            (*footer)->setContentsMargins(0, 0, 0, 0);
            (*footer)->addWidget(scroll, 1);
            tabs_->addTab(surface, title);
        } else {
            tabs_->addTab(scroll, title);
        }
        return layout;
    }

    QFormLayout *form(QVBoxLayout *parent)
    {
        auto *layout = new QFormLayout;
        layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
        parent->addLayout(layout);
        return layout;
    }

    QLineEdit *folder(QFormLayout *parent, const QString &title, const char *name)
    {
        auto *field = new QWidget;
        auto *line = new QHBoxLayout(field);
        line->setContentsMargins(0, 0, 0, 0);
        auto *entry = new QLineEdit;
        entry->setObjectName(name);
        entry->setAccessibleName(title);
        auto *browse = button(trText("Browse…", "Duyệt…"), "storageBrowse");
        browse->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
        connect(entry, &QLineEdit::textChanged, entry, &QWidget::setToolTip);
        line->addWidget(entry, 1);
        line->addWidget(browse);
        parent->addRow(title, field);
        connect(browse, &QPushButton::clicked, this, [this, title, entry] {
            const auto chosen = QFileDialog::getExistingDirectory(this, title, entry->text());
            if (!chosen.isEmpty()) entry->setText(QDir::toNativeSeparators(chosen));
        });
        return entry;
    }

    QPlainTextEdit *readout(QVBoxLayout *parent, const QString &title, const char *name)
    {
        auto *heading = label("sectionTitle");
        heading->setText(title);
        parent->addWidget(heading);
        auto *view = new QPlainTextEdit;
        view->setObjectName(name);
        view->setAccessibleName(title);
        view->setReadOnly(true);
        view->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        view->setMinimumHeight(120);
        parent->addWidget(view, 1);
        return view;
    }

    void actions(QVBoxLayout *parent, QPushButton *first, QPushButton *second)
    {
        auto *row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(first);
        row->addWidget(second);
        parent->addLayout(row);
    }

    void buildGeneral()
    {
        auto *layout = page(trText("General", "Chung"));
        auto *configuration = panel(layout);
        auto *fields = form(configuration);
        root_ = folder(fields, trText("Shared storage root", "Thư mục lưu trữ chung"), "storageRoot");
        discovery_ = folder(fields, trText("Repository discovery root", "Thư mục dò tìm kho mã"), "storageDiscovery");
        source_ = message("storageSource");
        configuration->addWidget(source_);
        generalStatus_ = message("storageGeneralStatus");
        configuration->addWidget(generalStatus_);
        validate_ = button(trText("Validate", "Xác thực"), "storageValidate");
        save_ = button(trText("Save configuration", "Lưu cấu hình"), "storageSave", true);
        actions(configuration, validate_, save_);
        structure_ = readout(panel(layout), trText("Resolved directory structure", "Cấu trúc thư mục đã phân giải"), "storageStructure");
        layout->setStretch(1, 1);
        for (auto *field : {root_, discovery_})
            connect(field, &QLineEdit::textChanged, this, [this] {
                configuration_ = {};
                showStructure();
                generalStatus_->setText(trText("Validate changes before saving.", "Xác thực thay đổi trước khi lưu."));
                updateControls();
            });
        connect(validate_, &QPushButton::clicked, this, &StorageDialog::validateConfiguration);
        connect(save_, &QPushButton::clicked, this, [this] { applyReview(configuration_, generalStatus_, true); });
    }

    void buildRepositories()
    {
        auto *layout = page(trText("Repositories", "Kho mã"));
        auto *toolbar = new QHBoxLayout;
        search_ = new QLineEdit;
        search_->setObjectName("storageSearch");
        search_->setPlaceholderText(trText("Search by repository or path", "Tìm theo kho mã hoặc đường dẫn"));
        search_->setAccessibleName(search_->placeholderText());
        search_->setClearButtonEnabled(true);
        refresh_ = button(trText("Refresh", "Làm mới"), "storageInspect");
        toolbar->addWidget(search_, 1);
        toolbar->addWidget(refresh_);
        layout->addLayout(toolbar);
        table_ = new QTableWidget(0, 3);
        table_->setObjectName("storageRepositories");
        table_->setAccessibleName(trText("Repository storage usage", "Dung lượng lưu trữ theo kho mã"));
        table_->setHorizontalHeaderLabels({trText("Repository", "Kho mã"), trText("Usage", "Dung lượng"), trText("Health", "Tình trạng")});
        table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int column : {1, 2}) {
            table_->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Fixed);
            table_->setColumnWidth(column, qMax(128, table_->horizontalHeader()->fontMetrics()
                .horizontalAdvance(table_->horizontalHeaderItem(column)->text()) + 44));
        }
        table_->setMinimumHeight(140);
        table_->setAlternatingRowColors(true);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->verticalHeader()->hide();
        layout->addWidget(table_, 1);
        repositoryStatus_ = message("storageRepositoryStatus");
        layout->addWidget(repositoryStatus_);

        auto *locations = panel(layout);
        pathType_ = new QComboBox;
        pathType_->setObjectName("storagePathType");
        pathType_->setAccessibleName(trText("Repository location", "Vị trí trong kho mã"));
        locations->addWidget(pathType_);
        auto *row = new QHBoxLayout;
        repositoryPath_ = new QLineEdit;
        repositoryPath_->setObjectName("storageRepositoryPath");
        repositoryPath_->setAccessibleName(trText("Resolved path", "Đường dẫn đã phân giải"));
        repositoryPath_->setReadOnly(true);
        openPath_ = button(trText("Open folder", "Mở thư mục"), "storageOpenPath");
        openPath_->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
        connect(repositoryPath_, &QLineEdit::textChanged, repositoryPath_, &QWidget::setToolTip);
        row->addWidget(repositoryPath_, 1);
        row->addWidget(openPath_);
        locations->addLayout(row);
        repositoryHealth_ = message("storageRepositoryHealth");
        locations->addWidget(repositoryHealth_);
        connect(refresh_, &QPushButton::clicked, this, [this] { inspect(false); });
        connect(search_, &QLineEdit::textChanged, this, &StorageDialog::showRepositories);
        connect(table_, &QTableWidget::currentCellChanged, this, [this] { showRepositoryPaths(); });
        connect(pathType_, &QComboBox::currentIndexChanged, this, &StorageDialog::showPath);
        connect(openPath_, &QPushButton::clicked, this, [this] {
            if (!canOpenPath() || !QDesktopServices::openUrl(QUrl::fromLocalFile(repositoryPath_->text())))
                repositoryHealth_->setText(trText("The folder could not be opened.", "Không thể mở thư mục."));
        });
    }

    void buildLifecycle()
    {
        QVBoxLayout *footer = nullptr;
        auto *layout = page(trText("Lifecycle", "Vòng đời"), &footer);
        auto *controls = panel(layout);
        lifecycleForm_ = form(controls);
        const auto select = [this](const char *name, const QString &title) {
            auto *combo = new QComboBox;
            combo->setObjectName(name);
            combo->setAccessibleName(title);
            return combo;
        };
        operation_ = select("storageOperation", trText("Operation", "Thao tác"));
        operation_->addItem(trText("Migrate", "Di chuyển"), "Migrate");
        operation_->addItem(trText("Archive", "Lưu trữ"), "Archive");
        operation_->addItem(trText("Restore", "Khôi phục"), "Restore");
        operation_->addItem(trText("Cleanup interrupted copy", "Dọn bản sao gián đoạn"), "Cleanup");
        owner_ = select("storageLifecycleRepository", trText("Repository worktree", "Worktree của kho mã"));
        area_ = select("storageArea", trText("Data type", "Loại dữ liệu"));
        area_->addItem(trText("Repository checkpoints", "Điểm lưu của kho mã"), "checkpoints");
        area_->addItem(trText("Shared checkpoints", "Điểm lưu dùng chung"), "shared");
        area_->addItem(trText("Build output and evidence", "Bản dựng và bằng chứng"), "artifacts");
        for (auto *combo : {operation_, owner_, area_})
            lifecycleForm_->addRow(combo->accessibleName(), combo);

        item_ = select("storageItem", trText("Storage item", "Mục lưu trữ"));
        item_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        item_->setMinimumContentsLength(20);
        item_->setPlaceholderText(trText("Select an item", "Chọn một mục"));
        auto *listing = new QWidget;
        auto *row = new QHBoxLayout(listing);
        row->setContentsMargins(0, 0, 0, 0);
        reload_ = button(trText("Reload list", "Tải lại"), "storageReloadItems");
        more_ = button(trText("Load more", "Tải thêm"), "storageMoreItems");
        row->addWidget(item_, 1);
        row->addWidget(reload_);
        row->addWidget(more_);
        lifecycleForm_->addRow(item_->accessibleName(), listing);
        target_ = folder(lifecycleForm_, trText("Destination root", "Thư mục đích"), "storageDestination");
        catalogStatus_ = message("storageCatalogStatus");
        controls->addWidget(catalogStatus_);

        auto *review = panel(layout);
        transferDetails_ = readout(review, trText("Operation preview", "Xem trước thao tác"), "storageDetails");
        lifecycleStatus_ = message("storageLifecycleStatus");
        footer->addWidget(lifecycleStatus_);
        preview_ = button(trText("Preview", "Xem trước"), "storagePreview");
        apply_ = button(trText("Confirm operation", "Xác nhận thao tác"), "storageApply", true);
        actions(footer, preview_, apply_);
        layout->setStretch(1, 1);

        for (auto *combo : {operation_, owner_, area_})
            connect(combo, &QComboBox::currentIndexChanged, this, [this] { clearCatalog(); loadVisibleCatalog(); });
        connect(item_, &QComboBox::currentIndexChanged, this, &StorageDialog::clearTransfer);
        connect(target_, &QLineEdit::textChanged, this, &StorageDialog::clearTransfer);
        connect(reload_, &QPushButton::clicked, this, [this] { clearCatalog(); loadVisibleCatalog(); });
        connect(more_, &QPushButton::clicked, this, [this] { loadItems(nextOffset_); });
        connect(preview_, &QPushButton::clicked, this, &StorageDialog::previewOperation);
        connect(apply_, &QPushButton::clicked, this, [this] { applyReview(transfer_, lifecycleStatus_, false); });
        clearCatalog();
    }

    QStringList command(const QString &action, const QString &checkout = {}) const
    {
        return {"-Repository", checkout.isEmpty() ? connection_.repository : checkout, "-Action", action};
    }

    QString operation() const { return operation_->currentData().toString(); }

    bool overridden() const
    {
        return inventory_.value("source").toString().startsWith("CIRNET_");
    }

    QString size(qint64 bytes) const
    {
        return QLocale(vietnamese_ ? QLocale::Vietnamese : QLocale::English).formattedDataSize(bytes);
    }

    void inspect(bool syncDraft)
    {
        submit(command("Inspect"), repositoryStatus_, [this, syncDraft](const QJsonObject &result) {
            if (syncDraft || inventory_.value("root") != result.value("root") || inventory_.value("source") != result.value("source"))
                configuration_ = {};
            inventory_ = result;
            const auto source = result.value("source").toString();
            const auto name = source == "profile" ? trText("Saved profile", "Hồ sơ đã lưu") :
                source == "defaults" ? trText("Local defaults", "Đường dẫn cục bộ mặc định") : source;
            source_->setText(trText("Effective source", "Nguồn cấu hình hiệu lực") + "  ·  " + name);
            if (syncDraft) {
                const QSignalBlocker rootBlock(root_), discoveryBlock(discovery_);
                root_->setText(QDir::toNativeSeparators(result.value("root").toString()));
                discovery_->setText(QDir::toNativeSeparators(result.value("discovery").toString()));
                for (auto *entry : {root_, discovery_}) {
                    entry->setToolTip(entry->text());
                    entry->setCursorPosition(0);
                }
                generalStatus_->setText(overridden()
                    ? trText("An environment override controls the root. The profile is read-only here.",
                             "Biến môi trường xác định thư mục hiệu lực. Hồ sơ tại đây chỉ đọc.")
                    : trText("Validate a shared root before saving.", "Xác thực thư mục chung trước khi lưu."));
            }
            showStructure();
            showRepositories();
            const QSignalBlocker ownerBlock(owner_);
            const auto previous = owner_->currentData().toString();
            owner_->clear();
            int selected = 0;
            for (const auto &value : result.value("repositories").toArray()) {
                const auto repo = value.toObject();
                const auto worktrees = repo.value("worktrees").toArray();
                for (const auto &worktree : worktrees) {
                    const auto path = worktree.toString();
                    auto name = repo.value("id").toString();
                    if (worktrees.size() > 1) name += "  ·  " + QFileInfo(path).fileName();
                    owner_->addItem(name, path);
                    owner_->setItemData(owner_->count() - 1, path, Qt::ToolTipRole);
                    if (QDir::fromNativeSeparators(path).compare(QDir::fromNativeSeparators(connection_.repository), pathCase) == 0)
                        selected = owner_->count() - 1;
                }
            }
            owner_->setCurrentIndex(owner_->findData(previous) >= 0 ? owner_->findData(previous) : selected);
            clearCatalog();
        }, false, syncDraft ? generalStatus_ : nullptr);
    }

    void showStructure()
    {
        QStringList paths;
        for (const auto &[key, title] : QList<std::pair<QString, QString>>{
                {"checkpointsRoot", trText("Repository checkpoints", "Điểm lưu của kho mã")},
                {"shared", trText("Shared checkpoints", "Điểm lưu dùng chung")},
                {"artifactsRoot", trText("Build output and verification", "Bản dựng và kiểm chứng")},
                {"archiveRoot", trText("Archives", "Bản lưu")},
                {"stagingRoot", trText("Interrupted staging", "Bản sao tạm")}}) {
            const auto path = inventory_.value(key).toString();
            if (!path.isEmpty()) paths << title + "\n" + QDir::toNativeSeparators(path);
        }
        structure_->setPlainText(paths.isEmpty()
            ? trText("Configure a shared root to resolve these paths.", "Cấu hình thư mục chung để phân giải các đường dẫn.")
            : paths.join("\n\n"));
    }

    void validateConfiguration()
    {
        auto args = command("Configure");
        args << "-Root" << root_->text().trimmed();
        const auto discovery = discovery_->text().trimmed();
        args << "-DiscoveryRoot" << (discovery.isEmpty() ? QFileInfo(connection_.repository).absolutePath() : discovery);
        configuration_ = {};
        submit(args, generalStatus_, [this, args](const QJsonObject &result) {
            configuration_ = {args, result.value("fingerprint").toString()};
            QStringList paths;
            const auto plan = result.value("plan").toObject();
            for (const auto &path : plan.value("affected").toArray()) paths << QDir::toNativeSeparators(path.toString());
            structure_->setPlainText(paths.join("\n\n"));
            generalStatus_->setText(trText("Validated. Review the paths before saving.",
                                           "Đã xác thực. Kiểm tra các đường dẫn trước khi lưu."));
        });
    }

    void showRepositories()
    {
        const auto term = QDir::fromNativeSeparators(search_->text().trimmed());
        const auto current = table_->currentRow() >= 0 ? table_->item(table_->currentRow(), 0)->text() : QString{};
        const QSignalBlocker blocker(table_);
        table_->setRowCount(0);
        rows_ = {};
        int selected = 0;
        const auto repositories = inventory_.value("repositories").toArray();
        for (const auto &value : repositories) {
            const auto repo = value.toObject();
            const auto id = repo.value("id").toString();
            const auto path = QDir::fromNativeSeparators(repo.value("checkout").toString());
            if (!id.contains(term, Qt::CaseInsensitive) && !path.contains(term, Qt::CaseInsensitive)) continue;
            const auto index = table_->rowCount();
            table_->insertRow(index);
            rows_.append(repo);
            const auto health = repo.value("health").toString();
            const auto measured = repo.value("bytes").isDouble();
            auto *name = new QTableWidgetItem(id);
            name->setToolTip(QDir::toNativeSeparators(path));
            table_->setItem(index, 0, name);
            table_->setItem(index, 1, new QTableWidgetItem(measured ? size(repo.value("bytes").toInteger()) : QStringLiteral("—")));
            auto *state = new QTableWidgetItem(health == "PASS" ? trText("Ready", "Sẵn sàng")
                : health == "BLOCKED" ? (measured ? trText("Partial", "Một phần") : trText("Blocked", "Bị chặn"))
                : trText("Local defaults", "Mặc định"));
            state->setToolTip(repo.value("reason").toString());
            table_->setItem(index, 2, state);
            if (id == current || (current.isEmpty() && path.compare(QDir::fromNativeSeparators(connection_.repository), pathCase) == 0))
                selected = index;
        }
        if (table_->rowCount()) table_->selectRow(selected);
        showRepositoryPaths();
        if (!inventory_.isEmpty()) {
            repositoryStatus_->setText(table_->rowCount()
                ? trText("%1 of %2 repositories", "%1 trên %2 kho mã").arg(table_->rowCount()).arg(repositories.size())
                : term.isEmpty() ? trText("No eligible repositories found.", "Không tìm thấy kho mã hợp lệ.")
                : trText("No repositories match the search.", "Không có kho mã khớp từ khóa."));
        }
    }

    void showRepositoryPaths()
    {
        const auto index = table_->currentRow();
        const auto selected = index < 0 ? QJsonObject{} : rows_.at(index).toObject();
        const QSignalBlocker blocker(pathType_);
        pathType_->clear();
        for (const auto &[key, title] : QList<std::pair<QString, QString>>{
                {"checkout", trText("Worktree", "Thư mục làm việc")},
                {"checkpoints", trText("Checkpoints", "Điểm lưu")},
                {"artifacts", trText("Build output", "Bản dựng")},
                {"verification", trText("Testing and Benchmark evidence", "Bằng chứng Kiểm thử và Đo kiểm")},
                {"legacyArtifacts", trText("Historical build output", "Bản dựng lịch sử")}}) {
            const auto path = selected.value(key).toString();
            if (!path.isEmpty()) pathType_->addItem(title, path);
        }
        repositoryHealth_->setText(selected.value("reason").toString());
        showPath();
    }

    bool canOpenPath() const
    {
        const auto path = QDir::fromNativeSeparators(repositoryPath_->text());
        const auto canonical = canonicalDirectory(path);
        return !canonical.isEmpty() && QDir::cleanPath(path).compare(canonical, pathCase) == 0;
    }

    void showPath()
    {
        repositoryPath_->setText(QDir::toNativeSeparators(pathType_->currentData().toString()));
        openPath_->setEnabled(canOpenPath());
        openPath_->setToolTip(openPath_->isEnabled() ? QString{} :
            trText("This location has no accessible folder yet.", "Vị trí này chưa có thư mục có thể mở."));
    }

    void clearTransfer()
    {
        transfer_ = {};
        transferDetails_->clear();
        lifecycleStatus_->setText(trText("Select an item and preview the operation.", "Chọn một mục và xem trước thao tác."));
        updateControls();
    }

    void clearCatalog()
    {
        catalogLoaded_ = false;
        nextOffset_ = -1;
        const QSignalBlocker blocker(item_);
        item_->clear();
        const auto action = operation();
        lifecycleForm_->setRowVisible(owner_, action != "Cleanup");
        lifecycleForm_->setRowVisible(area_, action != "Cleanup");
        lifecycleForm_->setRowVisible(target_->parentWidget(), action == "Migrate" || action == "Restore");
        target_->setPlaceholderText(action == "Restore" ? trText("Current root when blank", "Để trống để dùng thư mục hiện tại") : QString{});
        catalogStatus_->clear();
        clearTransfer();
    }

    void loadVisibleCatalog()
    {
        if (tabs_->currentIndex() != 2 || catalogLoaded_ || process_) return;
        if (inventory_.value("root").toString().isEmpty()) {
            catalogStatus_->setText(trText("Configure the shared root on General to list items.",
                                          "Cấu hình thư mục chung ở tab Chung để xem danh sách."));
            return;
        }
        loadItems(0);
    }

    void loadItems(int offset)
    {
        if (offset < 0) return;
        const auto action = operation();
        auto args = command("List", action == "Cleanup" ? QString{} : owner_->currentData().toString());
        args << "-Operation" << action << "-Area" << area_->currentData().toString() << "-Offset" << QString::number(offset);
        catalogLoaded_ = true; // Failed reads are retried through Reload, never in a loop.
        submit(args, catalogStatus_, [this, offset](const QJsonObject &result) {
            if (result.value("root") != inventory_.value("root")) {
                catalogStatus_->setText(trText("The storage root changed. Refresh Repositories.",
                                               "Thư mục lưu trữ đã đổi. Hãy làm mới tab Kho mã."));
                clearTransfer();
                return;
            }
            const QSignalBlocker blocker(item_);
            for (const auto &value : result.value("items").toArray()) {
                const auto item = value.toObject();
                const auto id = item.value("id").toString();
                item_->addItem(id, id);
                item_->setItemData(item_->count() - 1, QDir::toNativeSeparators(item.value("path").toString()), Qt::ToolTipRole);
            }
            if (offset == 0) item_->setCurrentIndex(-1);
            nextOffset_ = result.value("nextOffset").toInt(-1);
            auto status = item_->count() ? trText("%1 available items", "%1 mục có thể chọn").arg(item_->count())
                : trText("No eligible items for this operation.", "Không có mục hợp lệ cho thao tác này.");
            if (result.value("partial").toBool() || result.value("excluded").toInt())
                status += trText(" · Some entries could not be listed.", " · Một số mục không thể liệt kê.");
            catalogStatus_->setText(status);
        });
    }

    void previewOperation()
    {
        const auto action = operation();
        auto args = command(action, action == "Cleanup" ? QString{} : owner_->currentData().toString());
        args << "-Item" << item_->currentData().toString();
        if (action != "Cleanup") args << "-Area" << area_->currentData().toString();
        if ((action == "Migrate" || action == "Restore") && !target_->text().trimmed().isEmpty())
            args << "-TargetRoot" << target_->text().trimmed();
        clearTransfer();
        auto listedPath = QDir::fromNativeSeparators(item_->currentData(Qt::ToolTipRole).toString());
        if (action == "Restore") listedPath = QDir(listedPath).filePath("payload");
        submit(args, lifecycleStatus_, [this, args, listedPath](const QJsonObject &result) {
            const auto plan = result.value("plan").toObject();
            if (QDir::fromNativeSeparators(plan.value("source").toString()).compare(listedPath, pathCase) != 0) {
                lifecycleStatus_->setText(trText("The source location changed. Reload the item list.",
                                                 "Vị trí nguồn đã đổi. Hãy tải lại danh sách."));
                return;
            }
            transfer_ = {args, result.value("fingerprint").toString()};
            QStringList preview{trText("Integrity passed", "Kiểm tra toàn vẹn đạt"),
                                trText("Source", "Nguồn") + "\n" + QDir::toNativeSeparators(plan.value("source").toString())};
            const auto destination = plan.value("destination").toString();
            if (!destination.isEmpty())
                preview << trText("Destination", "Đích") + "\n" + QDir::toNativeSeparators(destination);
            preview << trText("Affected data", "Dữ liệu bị tác động") + "  ·  " + size(plan.value("bytes").toInteger())
                + trText("  ·  %1 entries", "  ·  %1 mục").arg(plan.value("entries").toInteger());
            const auto dependencies = plan.value("dependencies").toArray();
            if (!dependencies.isEmpty()) {
                preview << trText("Dependencies and retained references", "Phụ thuộc và tham chiếu được giữ");
                for (const auto &value : dependencies) preview << value.toString();
            }
            preview << "SHA-256  " + plan.value("sha256").toString();
            transferDetails_->setPlainText(preview.join("\n\n"));
            lifecycleStatus_->setText(trText("Review the preview before confirming.", "Kiểm tra bản xem trước trước khi xác nhận."));
        });
    }

    void applyReview(const Review &review, QLabel *status, bool configuring)
    {
        if (review.fingerprint.isEmpty() || process_) return;
        if (configuring && canConfigure_ && !canConfigure_()) {
            status->setText(trText("Finish the active verification before switching roots.",
                                   "Hoàn tất lượt kiểm chứng đang chạy trước khi đổi thư mục."));
            return;
        }
        QMessageBox confirm(QMessageBox::Question, windowTitle(),
            configuring ? trText("Save this validated configuration for all eligible repositories?",
                                 "Lưu cấu hình đã xác thực cho tất cả kho mã hợp lệ?")
                        : trText("Apply the operation to the paths in the reviewed preview?",
                                 "Áp dụng thao tác cho các đường dẫn trong bản xem trước?"),
            QMessageBox::Yes | QMessageBox::No, this);
        confirm.setObjectName("storageConfirmation");
        confirm.button(QMessageBox::Yes)->setText(trText("Confirm", "Xác nhận"));
        confirm.button(QMessageBox::No)->setText(trText("Cancel", "Hủy"));
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec() != QMessageBox::Yes) return;
        auto args = review.arguments;
        args << "-ConfirmChange" << "-ExpectedPreview" << review.fingerprint;
        if (configuring) configuration_ = {};
        else transfer_ = {};
        submit(args, status, [this, status, configuring](const QJsonObject &) {
            if (configuring) {
                if (configurationChanged_) configurationChanged_();
                inspect(true);
            } else {
                clearCatalog();
                status->setText(trText("Operation completed.", "Đã hoàn tất thao tác."));
            }
        }, true);
    }

    void updateControls()
    {
        if (!preview_) return;
        const bool idle = !process_;
        const bool editable = idle && !overridden();
        root_->parentWidget()->setEnabled(editable);
        discovery_->parentWidget()->setEnabled(editable);
        validate_->setEnabled(editable && !root_->text().trimmed().isEmpty());
        save_->setEnabled(editable && !configuration_.fingerprint.isEmpty());
        refresh_->setEnabled(idle);
        operation_->setEnabled(idle);
        owner_->setEnabled(idle);
        area_->setEnabled(idle);
        item_->setEnabled(idle && item_->count());
        target_->parentWidget()->setEnabled(idle);
        reload_->setEnabled(idle && !inventory_.value("root").toString().isEmpty());
        more_->setVisible(nextOffset_ >= 0);
        more_->setEnabled(idle);
        preview_->setEnabled(idle && !item_->currentData().toString().isEmpty()
            && (operation() != "Migrate" || !target_->text().trimmed().isEmpty()));
        apply_->setEnabled(idle && !transfer_.fingerprint.isEmpty());
    }

    void submit(const QStringList &args, QLabel *status, std::function<void(const QJsonObject &)> complete,
                bool mutation = false, QLabel *also = nullptr)
    {
        if (process_) return;
        const auto workspace = connection_.installed ? QDir::cleanPath(QCoreApplication::applicationDirPath() + "/..")
                                                      : connection_.repository;
        const auto script = QDir(workspace).filePath("scripts/continuity/storage.ps1");
        if (!localFile(connection_.shell, true) || !worktreeRoot(connection_.repository) || !localFile(script)
            || (connection_.installed && !QFileInfo(QDir(workspace).filePath("operational.json")).isFile())) {
            const auto missing = trText("A trusted workspace and the Storage CLI are required.",
                                        "Cần không gian làm việc tin cậy và CLI lưu trữ.");
            status->setText(missing);
            if (also) also->setText(missing);
            updateControls();
            return;
        }
        DashboardCommand request;
        request.program = connection_.shell;
        request.directory = workspace;
        request.arguments = QStringList{"-NoProfile", "-NonInteractive", "-File", script} + args;
        request.timeoutMs = 180000;
        request.outputLimit = 512 * 1024;
        request.parseJson = true;
        request.loading = args.value(3) == "Inspect" || args.value(3) == "List" ? DashboardLoad::Background
                                                                               : DashboardLoad::Foreground;
        mutating_ = mutation;
        const auto loading = mutation ? trText("Applying confirmed operation…", "Đang áp dụng thao tác đã xác nhận…")
                                      : trText("Checking storage…", "Đang kiểm tra lưu trữ…");
        status->setText(loading);
        if (also) also->setText(loading);
        process_ = new DashboardProcess(std::move(request), this);
        updateControls();
        connect(process_, &DashboardProcess::completed, this,
                [this, status, also, complete = std::move(complete)](const DashboardCommandResult &reply) {
            process_->deleteLater();
            process_ = nullptr;
            mutating_ = false;
            if (reply.json.value("status") == "PASS") complete(reply.json.value("result").toObject());
            else {
                const auto reason = reply.json.value("reason").toString();
                const auto failure = reason.isEmpty() ? trText("Storage request failed or timed out.", "Yêu cầu lưu trữ thất bại hoặc quá thời gian.")
                                                      : trText("Blocked · ", "Bị chặn · ") + reason;
                status->setText(failure);
                if (also) also->setText(failure);
            }
            updateControls();
            loadVisibleCatalog();
        });
    }

    DashboardConnection connection_;
    bool vietnamese_;
    std::function<bool()> canConfigure_;
    std::function<void()> configurationChanged_;
    QTabWidget *tabs_ = nullptr;
    QLineEdit *root_ = nullptr, *discovery_ = nullptr, *search_ = nullptr, *repositoryPath_ = nullptr, *target_ = nullptr;
    QLabel *source_ = nullptr, *generalStatus_ = nullptr, *repositoryStatus_ = nullptr, *repositoryHealth_ = nullptr;
    QLabel *catalogStatus_ = nullptr, *lifecycleStatus_ = nullptr;
    QPlainTextEdit *structure_ = nullptr, *transferDetails_ = nullptr;
    QTableWidget *table_ = nullptr;
    QComboBox *pathType_ = nullptr, *operation_ = nullptr, *owner_ = nullptr, *area_ = nullptr, *item_ = nullptr;
    QFormLayout *lifecycleForm_ = nullptr;
    QPushButton *validate_ = nullptr, *save_ = nullptr, *refresh_ = nullptr, *openPath_ = nullptr;
    QPushButton *reload_ = nullptr, *more_ = nullptr, *preview_ = nullptr, *apply_ = nullptr;
    DashboardProcess *process_ = nullptr;
    QJsonObject inventory_;
    QJsonArray rows_;
    Review configuration_, transfer_;
    bool mutating_ = false;
    bool catalogLoaded_ = false;
    int nextOffset_ = -1;
};
}

void DashboardSettings::openStorage()
{
    auto *dialog = new StorageDialog(appliedConnection_, vietnamese_, connectionChangeAllowed,
        [this] { emit connectionSaved(appliedConnection_); }, this);
    dialog->open();
}

void DashboardSettings::pickAppearanceColor(QColor DashboardAppearance::*channel, const QColor &fallback)
{
    const auto before = draft_.*channel;
    const bool accent = channel == &DashboardAppearance::accent;
    const bool background = channel == &DashboardAppearance::background;
    const auto title = accent ? text("Accent color", "Màu nhấn")
        : background ? text("Background color", "Màu nền") : text("Text color", "Màu chữ");
    auto *picker = new QDialog(this);
    picker->setObjectName("settingsColorPicker");
    picker->setWindowTitle(title);
    picker->setAccessibleName(title);
    picker->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = new QVBoxLayout(picker);
    layout->setContentsMargins(16, 12, 18, 14);
    layout->setSpacing(12);

    auto *content = new QHBoxLayout;
    content->setSpacing(14);
    auto *palette = new QHBoxLayout;
    palette->setSpacing(0);
    auto *plane = new ColorPlane;
    plane->setObjectName("settingsColorPlane");
    if (accent) plane->setMinimumHeight(166);
    plane->setAccessibleName(text("Saturation and brightness", "Độ bão hòa và độ sáng"));
    plane->setToolTip(text("Use arrow keys to adjust. Hold Shift for larger steps.",
                           "Dùng phím mũi tên để chỉnh. Giữ Shift để tăng bước."));
    palette->addWidget(plane, 1);
    auto *hue = new HueSlider;
    hue->setObjectName("settingsColorHue");
    hue->setAccessibleName(text("Hue", "Sắc độ"));
    palette->addWidget(hue);
    content->addLayout(palette, 1);

    auto *values = new QVBoxLayout;
    values->setSpacing(6);
    values->setContentsMargins(0, 6, 0, 6);
    if (accent) values->addStretch(1);
    const auto initial = before.isValid() ? before : fallback;
    auto *hex = new QLineEdit;
    hex->setObjectName("settingsColorHex");
    hex->setPlaceholderText("#RRGGBB");
    auto *hexLabel = new QLabel(text("&HEX color", "Mã màu &HEX"));
    hexLabel->setBuddy(hex);
    values->addWidget(hexLabel);
    auto *hexRow = new QHBoxLayout;
    hexRow->setSpacing(8);
    auto *swatch = new QFrame;
    swatch->setFixedSize(32, 32);
    hexRow->addWidget(swatch);
    hexRow->addWidget(hex, 1);
    values->addLayout(hexRow);

    auto *error = label("meta");
    error->setText(text("Enter six HEX digits.", "Nhập 6 chữ số HEX."));
    error->hide();
    values->addWidget(error);

    QList<SuggestedColor *> suggestions;
    if (accent) {
        values->addSpacing(6);
        values->addWidget(new QLabel(text("Suggested colors", "Màu đề xuất")));
        auto *samples = new QHBoxLayout;
        samples->setSpacing(5);
        const auto add = [&](const char *color, const char *english, const char *vietnamese) {
            auto *sample = new SuggestedColor(QColor(color), text(english, vietnamese));
            samples->addWidget(sample);
            suggestions.append(sample);
        };
        add("#3478DD", "Blue", "Xanh dương");
        add(violetAccent, "Violet", "Tím");
        add("#C03980", "Pink", "Hồng");
        add("#C74C51", "Red", "Đỏ");
        add(amberAccent, "Amber", "Hổ phách");
        add("#318047", "Green", "Xanh lá");
        add(tealAccent, "Teal", "Xanh ngọc");
        samples->addStretch();
        values->addLayout(samples);
    }
    values->addStretch(1);
    ColorExample *example = nullptr;
    QLabel *contrast = nullptr;
    if (!accent) {
        example = new ColorExample(text("Preview", "Xem trước"), text("Selected", "Đang chọn"));
        example->setObjectName("settingsColorPreview");
        values->addWidget(example);
        contrast = label("meta");
        contrast->setObjectName("settingsColorContrast");
        contrast->setText(text("Preview adjusts colors for contrast.", "Bản xem trước điều chỉnh màu để dễ đọc."));
        contrast->setWordWrap(true);
        values->addWidget(contrast);
    }
    content->addLayout(values, 1);
    layout->addLayout(content);

    auto *divider = new QFrame;
    divider->setObjectName("panelDivider");
    divider->setFrameShape(QFrame::HLine);
    layout->addWidget(divider);
    auto *footer = new QHBoxLayout;
    auto *reset = button("settingsColorDefault");
    reset->setText(text("Restore default", "Khôi phục mặc định"));
    reset->setFlat(true);
    reset->setAutoDefault(false);
    reset->setCursor(Qt::PointingHandCursor);
    footer->addWidget(reset);
    footer->addStretch();
    auto *actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *apply = actions->button(QDialogButtonBox::Ok);
    apply->setText(text("Apply", "Áp dụng"));
    apply->setProperty("primary", true);
    apply->setDefault(true);
    actions->button(QDialogButtonBox::Cancel)->setText(text("Cancel", "Hủy"));
    footer->addWidget(actions);
    layout->addLayout(footer);

    auto *throttle = new QTimer(picker);
    throttle->setSingleShot(true);
    throttle->setInterval(45);
    const auto updateSample = [this, example, contrast] {
        if (!example) return;
        example->showAppearance(draft_);
        const bool fallbackUsed = (draft_.accent.isValid() && draft_.accent != draft_.effectiveAccent())
            || (draft_.foreground.isValid() && draft_.foreground != draft_.effectiveForeground());
        contrast->setVisible(fallbackUsed);
    };
    const auto schedulePreview = [accent, updateSample, throttle] {
        if (accent) return;
        updateSample();
        if (!throttle->isActive()) throttle->start();
    };
    const auto showColor = [=](const QColor &color, bool updateHex, bool updateHue = true) {
        const QSignalBlocker blockHex(hex), blockHue(hue);
        const auto code = color.name().toUpper();
        if (updateHex) hex->setText(code);
        if (updateHue && color.hsvHue() >= 0) hue->setValue(color.hsvHue());
        plane->setHsv(hue->value(), color.hsvSaturationF(), color.valueF());
        swatch->setStyleSheet(QStringLiteral("QFrame { background-color: %1; border: 1px solid palette(mid); border-radius: 6px; }").arg(code));
        for (auto *sample : suggestions)
            sample->setChecked(sample->color().rgb() == color.rgb());
        error->hide();
        apply->setEnabled(true);
    };
    const auto changeColor = [this, channel, showColor, schedulePreview](const QColor &color, bool updateHex = true, bool updateHue = true) {
        draft_.*channel = QColor::fromRgb(color.rgb());
        showColor(color, updateHex, updateHue);
        schedulePreview();
    };

    showColor(initial, true);
    updateSample();
    connect(hex, &QLineEdit::textChanged, picker, [=](const QString &value) {
        static const QRegularExpression format(QStringLiteral("\\A#?[0-9a-fA-F]{6}\\z"));
        if (!format.match(value).hasMatch()) {
            error->show();
            apply->setEnabled(false);
            return;
        }
        changeColor(QColor(value.startsWith('#') ? value : "#" + value), false);
    });
    for (auto *sample : suggestions)
        connect(sample, &QPushButton::clicked, picker, [changeColor, sample] { changeColor(sample->color()); });
    plane->changed = [=](qreal saturation, qreal value) {
        changeColor(QColor::fromHsvF(hue->value() / 360., saturation, value), true, false);
    };
    connect(hue, &QSlider::valueChanged, picker, [=](int angle) {
        changeColor(QColor::fromHsvF(angle / 360., plane->saturation(), plane->brightness()), true, false);
    });
    connect(reset, &QPushButton::clicked, picker, [this, channel, accent, background, showColor, schedulePreview] {
        draft_.*channel = QColor();
        showColor(accent ? draft_.effectiveAccent() : background ? draft_.effectiveBackground() : draft_.effectiveForeground(), true);
        schedulePreview();
    });
    const auto syncPalette = [this, picker, plane, hue, swatch, example, suggestions] {
        // The styled top-level dialog does not pass the Dashboard palette through to custom-painted controls.
        const auto colors = window()->palette();
        for (auto *control : QList<QWidget *>{picker, plane, hue, swatch})
            control->setPalette(colors);
        if (example) example->setPalette(colors);
        for (auto *sample : suggestions)
            sample->setPalette(colors);
    };
    connect(throttle, &QTimer::timeout, picker, [this, syncPalette] {
        previewAppearance();
        syncPalette();
    });
    connect(actions, &QDialogButtonBox::accepted, picker, &QDialog::accept);
    connect(actions, &QDialogButtonBox::rejected, picker, &QDialog::reject);
    connect(picker, &QDialog::finished, this, [this, channel, before, accent, throttle, apply](int result) {
        throttle->stop();
        if (result == QDialog::Accepted && apply->isEnabled() && appearance_ != draft_) {
            saveAppearance();
            return;
        }
        if (result != QDialog::Accepted || !apply->isEnabled()) draft_.*channel = before;
        if (accent) updateAppearanceControls();
        else previewAppearance();
    });
    picker->resize(picker->sizeHint());
    picker->open();
    syncPalette();
    hex->setFocus();
    hex->selectAll();
}

DashboardConnection DashboardSettings::connectionDraft() const
{
    return {repository_->text().trimmed(), revision_->text().trimmed(),
            engine_->text().trimmed(), shell_->text().trimmed(),
            profile_->text().trimmed(), fixture_->isChecked(), appliedConnection_.installed,
            appliedConnection_.isolatedAuthoring, appliedConnection_.verificationStorage};
}

bool DashboardSettings::connectionChanged(const DashboardConnection &next) const
{
    return next.repository != appliedConnection_.repository || next.revision != appliedConnection_.revision
        || next.engine != appliedConnection_.engine || next.shell != appliedConnection_.shell
        || next.profile != appliedConnection_.profile || next.fixture != appliedConnection_.fixture;
}

void DashboardSettings::connectionEdited()
{
    pendingConnection_ = false;
    connectionSaveTimer_.stop();
    stopGit();
    showMessage(Message::None);
}

void DashboardSettings::retryPendingConnection()
{
    if (pendingConnection_) saveConnection();
}

void DashboardSettings::saveConnection(bool resolvedHead)
{
    if (git_) return;
    auto next = connectionDraft();
    if (!connectionChanged(next)) {
        pendingConnection_ = false;
        if (resolvedHead) showMessage(Message::HeadResolved);
        return;
    }
    const bool workspaceChosen = !next.repository.isEmpty() || !next.revision.isEmpty() || !next.engine.isEmpty()
                              || !next.shell.isEmpty() || !next.profile.isEmpty() || next.fixture;
    const auto repository = canonicalDirectory(next.repository);
    if (workspaceChosen) {
        const auto bridge = QDir(repository).filePath("desktop/read-core.ps1");
        if (repository.isEmpty() || !worktreeRoot(repository) || (!next.installed && !localFile(bridge))) {
            showMessage(Message::InvalidRepository);
            return;
        }
        if (!validRevision(next.revision)) {
            showMessage(Message::InvalidRevision);
            return;
        }
        const auto executable = QFileInfo(next.engine).fileName();
        if (!localFile(next.engine, true) || (executable != "cirnet-task" && executable != "cirnet-task.exe")) {
            showMessage(Message::InvalidEngine);
            return;
        }
        if (!localFile(next.shell, true)) {
            showMessage(Message::InvalidShell);
            return;
        }
        if ((next.fixture || !next.profile.isEmpty()) && !localFile(next.profile)) {
            showMessage(Message::InvalidProfile);
            return;
        }
        next.repository = QDir::toNativeSeparators(repository);
        if (!resolvedHead && (QDir::fromNativeSeparators(appliedConnection_.repository).compare(repository, pathCase) != 0
                             || next.revision != appliedConnection_.revision)) {
            resolveRevision(next.revision);
            return;
        }
    }
    commitConnection(next, resolvedHead ? Message::HeadResolved : Message::ConnectionSaved);
}

void DashboardSettings::commitConnection(const DashboardConnection &next, Message message)
{
    if (connectionChangeAllowed && !connectionChangeAllowed()) {
        pendingConnection_ = true;
        showMessage(Message::ActiveVerification);
        return;
    }
    pendingConnection_ = false;
    const QSignalBlocker repositorySignals(repository_);
    repository_->setText(next.repository);
    if (!connectionChanged(next)) {
        if (message == Message::HeadResolved) showMessage(message);
        return;
    }
    appliedConnection_ = next;
    showMessage(message);
    emit connectionSaved(next);
}
