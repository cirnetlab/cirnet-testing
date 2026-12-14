#include "dashboard_settings.h"
#include "dashboard_process.h"
#include "dashboard_icons.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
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
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QProcess>
#include <QScrollArea>
#include <QScreen>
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
    addChoices(accentPreset_, "Teal", "Xanh ngọc", QStringLiteral("#148e86"));
    addChoices(accentPreset_, "Violet", "Tím", QStringLiteral("#9167cd"));
    addChoices(accentPreset_, "Amber", "Hổ phách", QStringLiteral("#c66e28"));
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
        setWindowTitle(copy("Storage", "Lưu trữ"));
        setAttribute(Qt::WA_DeleteOnClose);
        resize(860, 690);
        auto *layout = new QVBoxLayout(this);
        layout->setSpacing(10);
        auto *form = new QFormLayout;
        layout->addLayout(form);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        root_ = folder(form, copy("Storage root", "Thư mục lưu trữ"), "storageRoot");
        discovery_ = folder(form, copy("Discover repositories in", "Tìm kho mã trong"), "storageDiscovery");
        discovery_->setText(QDir::toNativeSeparators(QFileInfo(connection_.repository).absolutePath()));
        auto *scan = new QPushButton(copy("Inspect", "Kiểm tra"));
        scan->setObjectName("storageInspect");
        scan->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
        form->addRow(QString{}, scan);

        table_ = new QTableWidget(0, 3);
        table_->setObjectName("storageRepositories");
        table_->setHorizontalHeaderLabels({copy("Repository", "Kho mã"), copy("Usage", "Dung lượng"), copy("Health", "Tình trạng")});
        table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (const int column : {1, 2}) {
            table_->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Fixed);
            const auto title = table_->horizontalHeaderItem(column)->text();
            table_->setColumnWidth(column, qMax(116, table_->horizontalHeader()->fontMetrics().horizontalAdvance(title) + 44));
        }
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->verticalHeader()->hide();
        layout->addWidget(table_, 2);

        auto *controls = new QFormLayout;
        controls->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        layout->addLayout(controls);
        action_ = new QComboBox;
        action_->setObjectName("storageOperation");
        action_->addItem(copy("Save shared root", "Lưu thư mục chung"), "Configure");
        action_->addItem(copy("Migrate", "Di chuyển"), "Migrate");
        action_->addItem(copy("Archive", "Lưu trữ"), "Archive");
        action_->addItem(copy("Restore", "Khôi phục"), "Restore");
        action_->addItem(copy("Clean interrupted copy", "Dọn bản sao gián đoạn"), "Cleanup");
        controls->addRow(copy("Operation", "Thao tác"), action_);
        area_ = new QComboBox;
        area_->addItem(copy("Repository checkpoints", "Điểm lưu của kho mã"), "checkpoints");
        area_->addItem(copy("Shared checkpoints", "Điểm lưu dùng chung"), "shared");
        area_->addItem(copy("Build output and evidence", "Bản dựng và bằng chứng"), "artifacts");
        controls->addRow(copy("Storage area", "Vùng lưu trữ"), area_);
        item_ = new QLineEdit;
        item_->setObjectName("storageItem");
        item_->setPlaceholderText(copy("Task ID, artifact folder or staging ID", "ID công việc, thư mục tạo phẩm hoặc ID giao dịch"));
        controls->addRow(copy("Item", "Dữ liệu"), item_);
        target_ = folder(controls, copy("Destination root", "Thư mục đích"), "storageDestination");

        details_ = new QPlainTextEdit;
        details_->setObjectName("storageDetails");
        details_->setReadOnly(true);
        details_->setMinimumHeight(120);
        layout->addWidget(details_, 2);
        status_ = new QLabel;
        status_->setWordWrap(true);
        status_->setTextFormat(Qt::PlainText);
        status_->setObjectName("storageResult");
        layout->addWidget(status_);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        buttons->button(QDialogButtonBox::Close)->setText(copy("Close", "Đóng"));
        auto *preview = buttons->addButton(copy("Preview", "Xem trước"), QDialogButtonBox::ActionRole);
        preview->setObjectName("storagePreview");
        apply_ = buttons->addButton(copy("Apply reviewed operation", "Áp dụng thao tác đã xem"), QDialogButtonBox::ActionRole);
        apply_->setObjectName("storageApply");
        apply_->setEnabled(false);
        layout->addWidget(buttons);

        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
        connect(scan, &QPushButton::clicked, this, [this] { inspect(); });
        connect(preview, &QPushButton::clicked, this, [this] { submit(arguments(false)); });
        connect(apply_, &QPushButton::clicked, this, [this] {
            if (fingerprint_.isEmpty() || process_) return;
            const bool configuring = action_->currentData() == "Configure";
            if (configuring && canConfigure_ && !canConfigure_()) {
                status_->setText(copy("Finish the active verification before switching roots.",
                                      "Hoàn tất lượt kiểm chứng đang chạy trước khi đổi thư mục."));
                return;
            }
            const auto confirmed = QMessageBox::question(this, windowTitle(),
                copy("Apply the reviewed operation to the paths shown above?",
                     "Áp dụng thao tác đã xem cho các đường dẫn hiển thị phía trên?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (confirmed == QMessageBox::Yes) submit(arguments(true), true);
        });
        connect(table_, &QTableWidget::currentCellChanged, this, [this](int row) { invalidate(); showRepository(row); });
        connect(action_, &QComboBox::currentIndexChanged, this, [this] { invalidate(); });
        connect(area_, &QComboBox::currentIndexChanged, this, [this] { invalidate(); });
        for (auto *field : {root_, discovery_, item_, target_})
            connect(field, &QLineEdit::textChanged, this, [this] { invalidate(); });
        invalidate();
        QTimer::singleShot(0, this, [this] { inspect(); });
    }

private:
    QString copy(const char *english, const char *vietnamese) const {
        return QString::fromUtf8(vietnamese_ ? vietnamese : english);
    }

    QLineEdit *folder(QFormLayout *form, const QString &labelText, const char *name) {
        auto *entry = new QLineEdit;
        entry->setObjectName(name);
        auto *browse = new QPushButton(copy("Browse…", "Duyệt…"));
        auto *field = new QWidget;
        auto *row = new QHBoxLayout(field);
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(entry, 1);
        row->addWidget(browse);
        form->addRow(labelText, field);
        connect(browse, &QPushButton::clicked, this, [this, entry, labelText] {
            const auto selected = QFileDialog::getExistingDirectory(this, labelText, entry->text());
            if (!selected.isEmpty()) entry->setText(QDir::toNativeSeparators(selected));
        });
        return entry;
    }

    void invalidate() {
        ++generation_;
        fingerprint_.clear();
        apply_->setEnabled(false);
        const auto action = action_->currentData().toString();
        item_->setEnabled(action != "Configure");
        area_->setEnabled(action != "Configure" && action != "Cleanup");
        target_->parentWidget()->setEnabled(action == "Migrate" || action == "Restore");
    }

    QStringList arguments(bool apply) const {
        const auto action = action_->currentData().toString();
        const auto row = table_->currentRow();
        const auto checkout = row >= 0 && action != "Configure" ? repositories_.at(row).toObject().value("checkout").toString()
                                                                 : connection_.repository;
        QStringList args{"-Repository", checkout, "-Action", action};
        if (!root_->text().trimmed().isEmpty()) args << "-Root" << root_->text().trimmed();
        if (action != "Configure") args << "-Area" << area_->currentData().toString() << "-Item" << item_->text().trimmed();
        if (target_->isEnabled() && !target_->text().trimmed().isEmpty()) args << "-TargetRoot" << target_->text().trimmed();
        if (apply) args << "-ConfirmChange" << "-ExpectedPreview" << fingerprint_;
        return args;
    }

    void inspect() {
        QStringList args{"-Repository", connection_.repository, "-Action", "Inspect"};
        if (!root_->text().trimmed().isEmpty() && root_->text() != inspectedRoot_)
            args << "-Root" << root_->text().trimmed();
        if (!discovery_->text().trimmed().isEmpty()) args << "-DiscoveryRoot" << discovery_->text().trimmed();
        submit(args);
    }

    void showRepository(int row) {
        QStringList lines{shared_.isEmpty() ? QString{} : copy("Shared checkpoints", "Điểm lưu dùng chung") + "\n" + shared_};
        if (!interrupted_.isEmpty()) lines << copy("Interrupted staging IDs", "ID giao dịch gián đoạn") + "\n" + interrupted_.join(", ");
        if (row >= 0 && row < repositories_.size()) {
            const auto repo = repositories_.at(row).toObject();
            for (const auto &[key, name] : QList<std::pair<QString, QString>>{
                {"checkout", copy("Worktree", "Thư mục làm việc")},
                {"checkpoints", copy("Checkpoints", "Điểm lưu")},
                {"artifacts", copy("Build output", "Bản dựng")},
                {"verification", copy("Testing and Benchmark", "Kiểm thử và đo kiểm")},
                {"legacyArtifacts", copy("Legacy build output", "Bản dựng lịch sử")},
                {"reason", copy("Health details", "Chi tiết tình trạng")}}) {
                const auto value = repo.value(key).toString();
                if (!value.isEmpty()) lines << name + "\n" + QDir::toNativeSeparators(value);
            }
        }
        details_->setPlainText(lines.join("\n\n").trimmed());
    }

    void showPlan(const QJsonObject &plan) {
        QStringList lines{copy("Source", "Nguồn") + "\n" + plan.value("source").toString(),
                          copy("Destination", "Đích") + "\n" + plan.value("destination").toString(),
                          copy("Size", "Dung lượng") + "  " + QLocale().formattedDataSize(plan.value("bytes").toInteger()),
                          copy("Integrity", "Toàn vẹn") + "  " + plan.value("integrity").toString()};
        if (const auto seal = plan.value("sha256").toString(); !seal.isEmpty()) lines << "SHA-256\n" + seal;
        for (const auto &value : plan.value("affected").toArray()) lines << value.toString();
        if (const auto values = plan.value("dependencies").toArray(); !values.isEmpty()) {
            lines << copy("References and original data", "Tham chiếu và dữ liệu gốc");
            for (const auto &value : values) lines << value.toString();
        }
        details_->setPlainText(lines.join("\n"));
    }

    void submit(const QStringList &arguments, bool mutation = false) {
        if (process_) return;
        const auto root = connection_.installed ? QDir::cleanPath(QCoreApplication::applicationDirPath() + "/..")
                                                : connection_.repository;
        const auto script = QDir(root).filePath("scripts/continuity/storage.ps1");
        if (!localFile(connection_.shell, true) || !worktreeRoot(connection_.repository) || !localFile(script)
            || (connection_.installed && !QFileInfo(QDir(root).filePath("operational.json")).isFile())) {
            status_->setText(copy("A trusted workspace and the Storage CLI are required.",
                                  "Cần không gian làm việc tin cậy và CLI lưu trữ."));
            return;
        }
        DashboardCommand command;
        command.program = connection_.shell;
        command.directory = root;
        command.arguments = QStringList{"-NoProfile", "-NonInteractive", "-File", script} + arguments;
        command.timeoutMs = 180000;
        command.outputLimit = 512 * 1024;
        command.parseJson = true;
        const auto generation = generation_;
        const auto selectedAction = arguments.at(3);
        status_->setText(copy("Checking storage…", "Đang kiểm tra lưu trữ…"));
        apply_->setEnabled(false);
        process_ = new DashboardProcess(std::move(command), this);
        connect(process_, &DashboardProcess::completed, this, [this, generation, selectedAction, mutation]
                (const DashboardCommandResult &reply) {
            process_->deleteLater();
            process_ = nullptr;
            if (generation != generation_ && !mutation) {
                status_->setText(copy("Inputs changed. Inspect or preview again.", "Thông tin đã đổi. Hãy kiểm tra hoặc xem trước lại."));
                return;
            }
            if (reply.json.value("status") != "PASS") {
                const auto reason = reply.json.value("reason").toString();
                status_->setText(reason.isEmpty() ? copy("Storage request failed or timed out.", "Yêu cầu lưu trữ thất bại hoặc quá thời gian.") : reason);
                fingerprint_.clear();
                return;
            }
            const auto result = reply.json.value("result").toObject();
            if (selectedAction == "Inspect") {
                inspectedRoot_ = QDir::toNativeSeparators(result.value("root").toString());
                root_->setText(inspectedRoot_);
                repositories_ = result.value("repositories").toArray();
                shared_ = result.value("shared").toString();
                interrupted_.clear();
                for (const auto &id : result.value("interrupted").toArray()) interrupted_ << id.toString();
                table_->setRowCount(repositories_.size());
                int current = 0;
                for (qsizetype row = 0; row < repositories_.size(); ++row) {
                    const auto repo = repositories_.at(row).toObject();
                    if (QDir::fromNativeSeparators(repo.value("checkout").toString())
                            .compare(QDir::fromNativeSeparators(connection_.repository), pathCase) == 0) current = row;
                    const auto health = repo.value("health").toString();
                    const auto name = health == "PASS" ? copy("Ready", "Sẵn sàng") :
                        health == "BLOCKED" ? copy("Blocked", "Bị chặn") : copy("Default paths", "Đường dẫn mặc định");
                    table_->setItem(row, 0, new QTableWidgetItem(repo.value("id").toString()));
                    table_->setItem(row, 1, new QTableWidgetItem(repo.value("bytes").isDouble()
                        ? QLocale().formattedDataSize(repo.value("bytes").toInteger()) : QStringLiteral("—")));
                    table_->setItem(row, 2, new QTableWidgetItem(name));
                }
                if (table_->rowCount()) table_->selectRow(current);
                showRepository(table_->currentRow());
                const auto source = result.value("source").toString();
                status_->setText(copy("Configuration source", "Nguồn cấu hình") + "  ·  " +
                    (source == "defaults" ? copy("Default local paths", "Đường dẫn cục bộ mặc định") :
                     source == "profile" ? copy("Saved profile", "Hồ sơ đã lưu") : source));
            } else {
                showPlan(result.value("plan").toObject());
                if (mutation) {
                    fingerprint_.clear();
                    status_->setText(copy("Confirmed operation completed. Inspect to update usage.",
                                          "Đã hoàn tất thao tác xác nhận. Kiểm tra lại để cập nhật dung lượng."));
                    if (selectedAction == "Configure" && configurationChanged_) configurationChanged_();
                } else {
                    fingerprint_ = result.value("fingerprint").toString();
                    apply_->setEnabled(!fingerprint_.isEmpty());
                    status_->setText(copy("Review the paths and integrity before applying.",
                                          "Hãy xem đường dẫn và kết quả toàn vẹn trước khi áp dụng."));
                }
            }
        });
    }

    DashboardConnection connection_;
    bool vietnamese_;
    std::function<bool()> canConfigure_;
    std::function<void()> configurationChanged_;
    QLineEdit *root_, *discovery_, *item_, *target_;
    QComboBox *action_, *area_;
    QTableWidget *table_;
    QPlainTextEdit *details_;
    QLabel *status_;
    QPushButton *apply_;
    QJsonArray repositories_;
    QString shared_, fingerprint_, inspectedRoot_;
    QStringList interrupted_;
    DashboardProcess *process_ = nullptr;
    unsigned generation_ = 0;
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
    const auto initial = before.isValid() ? before : fallback;
    auto *picker = new QDialog(this, Qt::Popup);
    picker->setObjectName("settingsColorPicker");
    picker->setAccessibleName(text("Workspace color", "Màu không gian làm việc"));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = new QVBoxLayout(picker);
    auto *panel = new QFrame(picker);
    panel->setObjectName("panel");
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(panel);
    auto *controls = new QVBoxLayout(panel);
    controls->setContentsMargins(16, 14, 16, 14);
    controls->setSpacing(10);
    auto *title = new QLabel(text("Workspace color", "Màu không gian làm việc"), panel);
    title->setObjectName("sectionTitle");
    controls->addWidget(title);
    auto *hex = new QLineEdit(initial.name().toUpper(), panel);
    hex->setObjectName("settingsColorHex");
    hex->setAccessibleName(text("Hexadecimal color", "Mã màu HEX"));
    hex->setMaxLength(7);
    hex->setPlaceholderText("#RRGGBB");
    auto *hexRow = new QHBoxLayout;
    auto *swatch = new QLabel(panel);
    swatch->setFixedSize(24, 24);
    hexRow->addWidget(swatch);
    hexRow->addWidget(hex, 1);
    controls->addLayout(hexRow);

    const auto channelRow = [this, panel, controls](const QString &name, int value) {
        auto *row = new QHBoxLayout;
        auto *label = new QLabel(name, panel);
        auto *slider = new QSlider(Qt::Horizontal, panel);
        slider->setAccessibleName(name);
        slider->setRange(0, 255);
        slider->setValue(value);
        label->setBuddy(slider);
        label->setMinimumWidth(52);
        row->addWidget(label);
        row->addWidget(slider, 1);
        controls->addLayout(row);
        return slider;
    };
    auto *red = channelRow(text("&Red", "Đỏ"), initial.red());
    auto *green = channelRow(text("&Green", "Lục"), initial.green());
    auto *blue = channelRow(text("&Blue", "Lam"), initial.blue());
    auto *error = new QLabel(text("Enter a color in #RRGGBB format.", "Nhập màu theo định dạng #RRGGBB."), panel);
    error->hide();
    controls->addWidget(error);
    auto *actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, panel);
    auto *apply = actions->button(QDialogButtonBox::Ok);
    apply->setText(text("Apply", "Áp dụng"));
    actions->button(QDialogButtonBox::Cancel)->setText(text("Cancel", "Hủy"));
    controls->addWidget(actions);
    picker->setMinimumWidth(300);
    swatch->setPixmap(colorSwatch(initial, swatch).pixmap(22, 22));

    auto *preview = new QTimer(picker);
    preview->setSingleShot(true);
    preview->setInterval(40);
    connect(hex, &QLineEdit::textChanged, picker, [=](const QString &value) {
        static const QRegularExpression format(QStringLiteral("^#[0-9a-fA-F]{6}$"));
        const bool valid = format.match(value).hasMatch();
        error->setVisible(!valid);
        apply->setEnabled(valid);
        if (!valid) { preview->stop(); return; }
        const QColor color(value);
        const QSignalBlocker r(red), g(green), b(blue);
        red->setValue(color.red());
        green->setValue(color.green());
        blue->setValue(color.blue());
        swatch->setPixmap(colorSwatch(color, swatch).pixmap(22, 22));
        if (!preview->isActive()) preview->start();
    });
    for (auto *slider : {red, green, blue})
        connect(slider, &QSlider::valueChanged, picker, [=] {
            hex->setText(QColor(red->value(), green->value(), blue->value()).name().toUpper());
        });
    connect(preview, &QTimer::timeout, this, [this, channel, hex] {
        draft_.*channel = QColor(hex->text());
        previewAppearance();
    });
    connect(actions, &QDialogButtonBox::accepted, picker, &QDialog::accept);
    connect(actions, &QDialogButtonBox::rejected, picker, &QDialog::reject);
    connect(picker, &QDialog::finished, this, [this, channel, before, hex, preview, apply](int result) {
        preview->stop();
        if (result == QDialog::Accepted && apply->isEnabled()) {
            draft_.*channel = QColor(hex->text());
            if (appearance_ == draft_) previewAppearance();
            else saveAppearance();
        } else {
            draft_.*channel = before;
            previewAppearance();
        }
    });
    // Keep the picker near its swatch without clipping it at the monitor edge.
    auto *anchor = channel == &DashboardAppearance::background ? backgroundColor_
        : channel == &DashboardAppearance::foreground ? foregroundColor_ : accentColor_;
    const auto point = anchor->mapToGlobal(QPoint(0, anchor->height() + 4));
    const auto bounds = anchor->screen()->availableGeometry();
    picker->adjustSize();
    picker->move(qBound(bounds.left(), point.x(), qMax(bounds.left(), bounds.right() + 1 - picker->width())),
                 qBound(bounds.top(), point.y(), qMax(bounds.top(), bounds.bottom() + 1 - picker->height())));
    picker->show();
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
