#include "dashboard_settings.h"
#include "dashboard_typography.h"
#include "dashboard_revision_picker.h"
#include "dashboard_color_contrast.h"
#include "dashboard_color_picker.h"
#include "dashboard_columns.h"
#include "dashboard_process.h"
#include "dashboard_status.h"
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
#include <QTextDocument>
#include <QUrl>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QProcess>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyleOptionButton>
#include <QVBoxLayout>
#include <QDialog>

#include <array>
#include <utility>
#include <QTimer>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QSettings>
#include <QStyleHints>
#include <QToolButton>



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


using DashboardColorContrast::contrastRatio;
using DashboardColorContrast::contrastingText;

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

class ThemeCard final : public QPushButton {
public:
    explicit ThemeCard(DashboardAppearance::Mode mode) : mode_(mode)
    {
        setCheckable(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        return {qMax(150, fontMetrics().horizontalAdvance(text()) + 46), fontMetrics().height() + 70};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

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

    auto *themes = new DashboardControlRow;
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
        auto *box = new DashboardComboBox;
        box->setObjectName(name);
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
            pickAppearanceColor(&DashboardAppearance::accent);
        else {
            draft_.accent = QColor(selection);
            saveAppearance();
        }
    });
    connect(accentColor_, &QPushButton::clicked, this, [this] {
        pickAppearanceColor(&DashboardAppearance::accent);
    });
    connect(backgroundColor_, &QPushButton::clicked, this, [this] {
        pickAppearanceColor(&DashboardAppearance::background);
    });
    connect(foregroundColor_, &QPushButton::clicked, this, [this] {
        pickAppearanceColor(&DashboardAppearance::foreground);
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
                                        const char *english, const char *vietnamese, QPushButton *action,
                                        DashboardRevisionPicker *picker = nullptr) {
        auto *entry = picker ? picker->editor() : new QLineEdit;
        entry->setText(value);
        entry->setObjectName(name);
        entry->setMinimumWidth(75);
        entry->setClearButtonEnabled(true);
        auto *title = label("");
        caption(title, english, vietnamese);
        title->setBuddy(entry);
        auto *row = new QVBoxLayout;
        row->setSpacing(4);
        row->addWidget(title);
        auto *controls = new DashboardControlRow;
        controls->setSpacing(8);
        controls->addWidget(picker ? static_cast<QWidget *>(picker) : entry, 1);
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
    revisionPicker_ = new DashboardRevisionPicker("workspaceRevision", vietnamese);
    revisionPicker_->setRepository(connection.repository);
    revision_ = field("workspaceRevision", connection.revision, "Pinned source &commit", "&Commit nguồn đã cố định", resolveHead_, revisionPicker_);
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
    connect(revisionPicker_, &DashboardRevisionPicker::commitSelected, this, [this] { connectionSaveTimer_.start(); });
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
        if (revisionPicker_->setRepository(repository_->text()))
            revision_->clear();
        connectionEdited();
    });
    connect(revision_, &QLineEdit::textChanged, this, [this] {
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

    revisionPicker_->retranslate(vietnamese_);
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
    contrastNotice_->setText(text("A requested color has low contrast. The Dashboard uses a more readable color.",
                                  "Màu đã chọn có độ tương phản thấp. Dashboard dùng màu dễ đọc hơn."));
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
class StorageUsageItem final : public QTableWidgetItem {
public:
    bool operator<(const QTableWidgetItem &other) const override
    {
        return data(Qt::UserRole).toLongLong() < other.data(Qt::UserRole).toLongLong();
    }
};

class StorageDialog final : public QDialog {
public:
    StorageDialog(DashboardConnection connection, bool vietnamese, std::function<bool()> canConfigure,
                  std::function<void()> configurationChanged,
                  std::function<bool(const QStringList &)> applyConfiguration, QString storageScript,
                  QSettings *preferences, QWidget *parent)
        : QDialog(parent), connection_(std::move(connection)), vietnamese_(vietnamese),
          canConfigure_(std::move(canConfigure)), configurationChanged_(std::move(configurationChanged)),
          applyConfiguration_(std::move(applyConfiguration)), storageScript_(std::move(storageScript)), preferences_(preferences)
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
        tabs_->setUsesScrollButtons(false);
        layout->addWidget(tabs_, 1);

        buildGeneral();
        buildRepositories();
        buildLifecycle();

        auto *footer = new QDialogButtonBox(QDialogButtonBox::Close);
        close_ = footer->button(QDialogButtonBox::Close);
        close_->setText(trText("Close", "Đóng"));
        connect(footer, &QDialogButtonBox::rejected, this, &StorageDialog::reject);
        layout->addWidget(footer);
        connect(tabs_, &QTabWidget::currentChanged, this, &StorageDialog::loadVisibleCatalog);
        updateControls();
        QTimer::singleShot(0, this, [this] { inspect(true); });
    }

    void reject() override
    {
        if (mutating_) return;
        closing_ = true;
        for (auto *&process : jobs_) cancel(process);
        cancel(pathProbe_);
        QDialog::reject();
    }

private:
    using Status = DashboardStatus::State;
    enum class Work { Inventory, Configuration, Catalog, Transfer, Count };

    DashboardProcess *&job(Work work) { return jobs_[static_cast<size_t>(work)]; }
    bool pending(Work work) const { return jobs_[static_cast<size_t>(work)] != nullptr; }

    bool anyWork() const
    {
        for (auto *process : jobs_)
            if (process) return true;
        return false;
    }

    static void cancel(DashboardProcess *&process)
    {
        if (auto *active = std::exchange(process, nullptr)) {
            active->cancel();
            active->deleteLater();
        }
    }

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

    QVBoxLayout *page(const QString &title, QVBoxLayout **footer = nullptr, bool reserveScrollGutter = false)
    {
        auto *scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        if (reserveScrollGutter) scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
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
        browse->setIcon(dashboardFeatureIcon(QStyle::SP_DirOpenIcon, this));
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
        keepDashboard_ = new QCheckBox(trText("Keep Dashboard settings at the destination",
                                              "Giữ cấu hình Dashboard tại đích"));
        keepDashboard_->setObjectName("storageKeepDashboard");
        fields->addRow(keepDashboard_);
        source_ = message("storageSource");
        source_->setMinimumHeight(source_->fontMetrics().lineSpacing());
        configuration->addWidget(source_);
        generalStatus_ = new DashboardStatus("storageGeneralStatus");
        configuration->addWidget(generalStatus_);
        validate_ = button(trText("Validate", "Xác thực"), "storageValidate");
        save_ = button(trText("Save configuration", "Lưu cấu hình"), "storageSave", true);
        actions(configuration, validate_, save_);
        structure_ = readout(panel(layout), trText("Resolved directory structure", "Cấu trúc thư mục đã phân giải"), "storageStructure");
        generalStatus_->attachPlaceholder(structure_->viewport());
        layout->setStretch(1, 1);
        for (auto *field : {root_, discovery_})
            connect(field, &QLineEdit::textChanged, this, [this] {
                configuration_ = {};
                showStructure();
                generalStatus_->setStatus(Status::Idle,
                    trText("Validate changes before saving.", "Xác thực thay đổi trước khi lưu."));
                updateControls();
            });
        connect(keepDashboard_, &QCheckBox::toggled, this, [this] {
            configuration_ = {};
            updateControls();
        });
        connect(validate_, &QPushButton::clicked, this, &StorageDialog::validateConfiguration);
        connect(save_, &QPushButton::clicked, this, [this] { applyReview(configuration_, generalStatus_, true); });
    }

    void buildRepositories()
    {
        auto *layout = page(trText("Repositories", "Kho mã"), nullptr, true);
        auto *toolbar = new DashboardControlRow;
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
        enableDashboardTableRowHover(table_);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->verticalHeader()->hide();
        if (preferences_) {
            auto *header = table_->horizontalHeader();
            const QString key = QStringLiteral("workspace/storageRepositoryColumns");
            header->setSectionsMovable(true);
            table_->setSortingEnabled(true);
            if (!header->restoreState(preferences_->value(key).toByteArray())) table_->sortItems(0, Qt::AscendingOrder);
            new DashboardColumns(table_, *preferences_, key + "Widths", {310, 130, 135});
            const auto save = [this, header, key] { preferences_->setValue(key, header->saveState()); };
            connect(header, &QHeaderView::sectionMoved, this, save);
            connect(header, &QHeaderView::sortIndicatorChanged, this, save);
        }
        layout->addWidget(table_, 1);
        repositoryStatus_ = new DashboardStatus("storageRepositoryStatus");
        layout->addWidget(repositoryStatus_);
        repositoryStatus_->attachPlaceholder(table_->viewport());

        auto *locations = panel(layout);
        pathType_ = new DashboardComboBox;
        pathType_->setObjectName("storagePathType");
        pathType_->setAccessibleName(trText("Repository location", "Vị trí trong kho mã"));
        locations->addWidget(pathType_);
        auto *row = new QHBoxLayout;
        repositoryPath_ = new QLineEdit;
        repositoryPath_->setObjectName("storageRepositoryPath");
        repositoryPath_->setAccessibleName(trText("Resolved path", "Đường dẫn đã phân giải"));
        repositoryPath_->setReadOnly(true);
        openPath_ = button(trText("Open folder", "Mở thư mục"), "storageOpenPath");
        openPath_->setEnabled(false);
        openPath_->setIcon(dashboardFeatureIcon(QStyle::SP_DirOpenIcon, this));
        connect(repositoryPath_, &QLineEdit::textChanged, repositoryPath_, &QWidget::setToolTip);
        row->addWidget(repositoryPath_, 1);
        row->addWidget(openPath_);
        locations->addLayout(row);
        repositoryHealth_ = new DashboardStatus("storageRepositoryHealth");
        locations->addWidget(repositoryHealth_);
        connect(refresh_, &QPushButton::clicked, this, [this] { inspect(false); });
        filter_.setSingleShot(true);
        filter_.setInterval(100);
        connect(search_, &QLineEdit::textChanged, this, [this] { filter_.start(); });
        connect(&filter_, &QTimer::timeout, this, &StorageDialog::showRepositories);
        connect(table_, &QTableWidget::currentCellChanged, this, [this] { showRepositoryPaths(); });
        connect(pathType_, &QComboBox::currentIndexChanged, this, &StorageDialog::showPath);
        connect(openPath_, &QPushButton::clicked, this, [this] { probePath(true); });
    }

    void buildLifecycle()
    {
        QVBoxLayout *footer = nullptr;
        auto *layout = page(trText("Lifecycle", "Vòng đời"), &footer);
        auto *controls = panel(layout);
        lifecycleForm_ = form(controls);
        const auto select = [this](const char *name, const QString &title) {
            auto *combo = new DashboardComboBox;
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
        item_->setPlaceholderText(trText("Select an item", "Chọn một mục"));
        auto *listing = new QWidget;
        auto *row = new DashboardControlRow(listing);
        row->setContentsMargins(0, 0, 0, 0);
        reload_ = button(trText("Reload list", "Tải lại"), "storageReloadItems");
        more_ = button(trText("Load more", "Tải thêm"), "storageMoreItems");
        auto moreSize = more_->sizePolicy();
        moreSize.setRetainSizeWhenHidden(true);
        more_->setSizePolicy(moreSize);
        row->addWidget(item_, 1);
        row->addWidget(reload_);
        row->addWidget(more_);
        lifecycleForm_->addRow(item_->accessibleName(), listing);
        target_ = folder(lifecycleForm_, trText("Destination root", "Thư mục đích"), "storageDestination");
        catalogStatus_ = new DashboardStatus("storageCatalogStatus");
        controls->addWidget(catalogStatus_);

        auto *review = panel(layout);
        transferDetails_ = readout(review, trText("Operation preview", "Xem trước thao tác"), "storageDetails");
        lifecycleStatus_ = new DashboardStatus("storageLifecycleStatus");
        catalogStatus_->attachPlaceholder(transferDetails_->viewport());
        lifecycleStatus_->attachPlaceholder(transferDetails_->viewport());
        footer->addWidget(lifecycleStatus_);
        preview_ = button(trText("Preview", "Xem trước"), "storagePreview");
        apply_ = button(trText("Confirm operation", "Xác nhận thao tác"), "storageApply", true);
        actions(footer, preview_, apply_);
        layout->setStretch(1, 1);

        for (auto *combo : {operation_, owner_, area_})
            connect(combo, &QComboBox::currentIndexChanged, this, [this] {
                if (mutating_) return;
                cancel(job(Work::Catalog));
                cancel(job(Work::Transfer));
                clearCatalog();
                loadVisibleCatalog();
            });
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
        if (pending(Work::Inventory) || pending(Work::Catalog) || pending(Work::Transfer) || mutating_) return;
        syncDraft |= inventory_.isEmpty();
        syncInspect_ = syncDraft;
        if (tabs_->currentIndex() == 2 && item_->count() == 0)
            catalogStatus_->setStatus(Status::Loading,
                trText("Discovering repositories…", "Đang dò tìm kho mã…"), transferDetails_->document()->isEmpty());
        submit(Work::Inventory, command("Inspect"), repositoryStatus_,
               trText("Discovering repositories…", "Đang dò tìm kho mã…"), table_->rowCount() == 0,
               [this, syncDraft](const QJsonObject &result) {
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
                generalStatus_->setStatus(Status::Success, overridden()
                    ? trText("An environment override controls the root. The profile is read-only here.",
                             "Biến môi trường xác định thư mục hiệu lực. Hồ sơ tại đây chỉ đọc.")
                    : trText("Validate a shared root before saving.", "Xác thực thư mục chung trước khi lưu."));
                const auto issue = result.value("dashboardIssue").toString();
                if (!issue.isEmpty()) generalStatus_->setStatus(Status::Error, issue);
            }
            showStructure();
            checkedPath_.clear();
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
                {"sharedBuildsRoot", trText("Shared builds and verification", "Bản dựng và kiểm chứng dùng chung")},
                {"dashboardSettings", trText("Dashboard settings", "Cấu hình Dashboard")},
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
        if (pending(Work::Configuration) || mutating_ || (pending(Work::Inventory) && syncInspect_)) return;
        if (preferences_) preferences_->sync();
        auto args = command("Configure");
        args << "-Root" << root_->text().trimmed();
        const auto discovery = discovery_->text().trimmed();
        args << "-DiscoveryRoot" << (discovery.isEmpty() ? QFileInfo(connection_.repository).absolutePath() : discovery);
        if (keepDashboard_->isChecked()) args << "-KeepDashboardSettings";
        configuration_ = {};
        submit(Work::Configuration, args, generalStatus_,
               trText("Validating configuration…", "Đang xác thực cấu hình…"), structure_->document()->isEmpty(),
               [this, args](const QJsonObject &result) {
            configuration_ = {args, result.value("fingerprint").toString()};
            if (configuration_.fingerprint.isEmpty()) {
                generalStatus_->setStatus(Status::Error,
                    trText("Storage returned no validation receipt.", "Lưu trữ không trả về biên nhận xác thực."));
                return;
            }
            QStringList paths;
            const auto plan = result.value("plan").toObject();
            const auto transfer = plan.value("dashboard").toObject();
            for (const auto &path : plan.value("affected").toArray()) paths << QDir::toNativeSeparators(path.toString());
            if (transfer.value("decision") == "copy") {
                paths << trText("Copy Dashboard preferences from", "Sao chép tùy chọn Dashboard từ")
                    + "\n" + QDir::toNativeSeparators(transfer.value("source").toString());
            }
            if (plan.value("repairProfile").toBool() || plan.value("repairStorage").toBool())
                paths << trText("Repair damaged configuration and retain a backup.",
                                "Sửa cấu hình bị hỏng và giữ lại bản sao lưu.");
            structure_->setPlainText(paths.join("\n\n"));
            if (plan.value("integrity") == "CONFLICT") {
                configuration_ = {};
                generalStatus_->setStatus(Status::Error,
                    trText("Dashboard settings differ. Choose an empty root or select Keep Dashboard settings at the destination, then validate again.",
                           "Cấu hình Dashboard khác nhau. Chọn thư mục trống hoặc chọn Giữ cấu hình Dashboard tại đích, rồi xác thực lại."));
                return;
            }
            generalStatus_->setStatus(Status::Success, trText("Validated. Review the paths before saving.",
                                           "Đã xác thực. Kiểm tra các đường dẫn trước khi lưu."));
        });
    }

    void showRepositories()
    {
        filter_.stop();
        const auto term = QDir::fromNativeSeparators(search_->text().trimmed());
        const auto *current = table_->item(table_->currentRow(), 0);
        const auto selectedPath = current ? current->data(Qt::UserRole).toJsonObject().value("checkout").toString() : QString{};
        const int scroll = table_->verticalScrollBar()->value();
        const QSignalBlocker blocker(table_);
        table_->setUpdatesEnabled(false);
        const bool sorted = table_->isSortingEnabled();
        table_->setSortingEnabled(false);
        int count = 0;
        const auto repositories = inventory_.value("repositories").toArray();
        for (const auto &value : repositories) {
            const auto repo = value.toObject();
            const auto id = repo.value("id").toString();
            const auto path = QDir::fromNativeSeparators(repo.value("checkout").toString());
            if (!id.contains(term, Qt::CaseInsensitive) && !path.contains(term, Qt::CaseInsensitive)) continue;
            const int index = count++;
            if (index == table_->rowCount()) {
                table_->insertRow(index);
                table_->setItem(index, 0, new QTableWidgetItem);
                table_->setItem(index, 1, new StorageUsageItem);
                table_->setItem(index, 2, new QTableWidgetItem);
            }
            const auto health = repo.value("health").toString();
            const auto measured = repo.value("bytes").isDouble();
            auto *name = table_->item(index, 0);
            name->setText(id);
            name->setData(Qt::UserRole, repo);
            name->setToolTip(QDir::toNativeSeparators(path));
            auto *usage = table_->item(index, 1);
            usage->setText(measured ? size(repo.value("bytes").toInteger()) : QStringLiteral("—"));
            usage->setData(Qt::UserRole, repo.value("bytes").toInteger(-1));
            auto *state = table_->item(index, 2);
            state->setText(health == "PASS" ? trText("Ready", "Sẵn sàng")
                : health == "BLOCKED" ? (measured ? trText("Partial", "Một phần") : trText("Blocked", "Bị chặn"))
                : trText("Local defaults", "Mặc định"));
            state->setToolTip(repo.value("reason").toString());
        }
        table_->setRowCount(count);
        table_->setSortingEnabled(sorted);
        int selected = 0;
        const auto preferred = selectedPath.isEmpty() ? connection_.repository : selectedPath;
        for (int index = 0; index < count; ++index) {
            const auto path = table_->item(index, 0)->data(Qt::UserRole).toJsonObject().value("checkout").toString();
            if (QDir::fromNativeSeparators(path).compare(QDir::fromNativeSeparators(preferred), pathCase) == 0) {
                selected = index;
                break;
            }
        }
        if (count) table_->selectRow(selected);
        table_->verticalScrollBar()->setValue(scroll);
        table_->setUpdatesEnabled(true);
        showRepositoryPaths();
        if (!inventory_.isEmpty() && !pending(Work::Inventory)) {
            repositoryStatus_->setStatus(table_->rowCount() ? Status::Success : Status::Empty, table_->rowCount()
                ? trText("%1 of %2 repositories", "%1 trên %2 kho mã").arg(table_->rowCount()).arg(repositories.size())
                : term.isEmpty() ? trText("No eligible repositories found.", "Không tìm thấy kho mã hợp lệ.")
                : trText("No repositories match the search.", "Không có kho mã khớp từ khóa."));
        }
    }

    void showRepositoryPaths()
    {
        const auto index = table_->currentRow();
        const auto *row = table_->item(index, 0);
        const auto selected = row ? row->data(Qt::UserRole).toJsonObject() : QJsonObject{};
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
        pathReason_ = selected.value("reason").toString();
        showPath();
    }

    void showPath()
    {
        repositoryPath_->setText(QDir::toNativeSeparators(pathType_->currentData().toString()));
        probePath(false);
    }

    void probePath(bool open)
    {
        if (open && pathProbe_) return;
        const auto path = QDir::fromNativeSeparators(repositoryPath_->text());
        if (!open && !path.isEmpty() && checkedPath_ == path) return;
        cancel(pathProbe_);
        openPath_->setEnabled(false);
        checkedPath_ = path;
        if (path.isEmpty()) {
            repositoryHealth_->setStatus(Status::Idle, pathReason_);
            return;
        }
        DashboardCommand request;
        request.timeoutMs = 5000;
        request.loading = DashboardLoad::Background;
        request.preflight = [path, missing = trText("This location has no accessible folder yet.",
                                                    "Vị trí này chưa có thư mục có thể mở.")] {
            const auto canonical = canonicalDirectory(path);
            return !canonical.isEmpty() && QDir::cleanPath(path).compare(canonical, pathCase) == 0
                ? QString{} : missing;
        };
        repositoryHealth_->setStatus(Status::Loading, trText("Checking folder…", "Đang kiểm tra thư mục…"));
        pathProbe_ = new DashboardProcess(std::move(request), this);
        connect(pathProbe_, &DashboardProcess::completed, this, [this, path, open](const DashboardCommandResult &reply) {
            std::exchange(pathProbe_, nullptr)->deleteLater();
            const bool available = reply.failure == DashboardCommandResult::Failure::None;
            openPath_->setEnabled(available);
            if (!available) {
                repositoryHealth_->setStatus(reply.failure == DashboardCommandResult::Failure::Preflight ? Status::Empty : Status::Error,
                    reply.detail.isEmpty() ? trText("Folder check timed out.", "Kiểm tra thư mục quá thời gian.") : reply.detail);
            } else if (open && !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
                repositoryHealth_->setStatus(Status::Error, trText("The folder could not be opened.", "Không thể mở thư mục."));
            } else {
                repositoryHealth_->setStatus(Status::Success, pathReason_);
            }
            openPath_->setToolTip(available ? QString{} : repositoryHealth_->text());
        });
    }

    void clearTransfer()
    {
        transfer_ = {};
        transferDetails_->clear();
        lifecycleStatus_->setStatus(Status::Idle,
            trText("Select an item and preview the operation.", "Chọn một mục và xem trước thao tác."));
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
        catalogStatus_->setStatus(Status::Idle, {});
        clearTransfer();
    }

    void loadVisibleCatalog()
    {
        if (closing_ || tabs_->currentIndex() != 2 || catalogLoaded_ || pending(Work::Catalog) || pending(Work::Transfer)) return;
        if (pending(Work::Inventory)) {
            if (!item_->count())
                catalogStatus_->setStatus(Status::Loading,
                    trText("Discovering repositories…", "Đang dò tìm kho mã…"), transferDetails_->document()->isEmpty());
            return;
        }
        if (inventoryFailed_ && inventory_.isEmpty()) {
            catalogStatus_->setStatus(Status::Error,
                trText("Storage could not be read. Refresh Repositories to retry.",
                       "Không thể đọc lưu trữ. Hãy làm mới tab Kho mã để thử lại."));
            return;
        }
        if (inventory_.value("root").toString().isEmpty()) {
            catalogStatus_->setStatus(Status::Empty, trText("Configure the shared root on General to list items.",
                                          "Cấu hình thư mục chung ở tab Chung để xem danh sách."));
            return;
        }
        loadItems(0);
    }

    void loadItems(int offset)
    {
        if (offset < 0 || mutating_ || pending(Work::Inventory) || pending(Work::Catalog) || pending(Work::Transfer)) return;
        const auto action = operation();
        if (action != "Cleanup" && owner_->currentIndex() < 0) {
            catalogStatus_->setStatus(Status::Empty, trText("No eligible repositories found.", "Không tìm thấy kho mã hợp lệ."));
            return;
        }
        auto args = command("List", action == "Cleanup" ? QString{} : owner_->currentData().toString());
        args << "-Operation" << action << "-Area" << area_->currentData().toString() << "-Offset" << QString::number(offset);
        catalogLoaded_ = true; // Failed reads are retried through Reload, never in a loop.
        submit(Work::Catalog, args, catalogStatus_,
               trText("Loading storage items…", "Đang tải mục lưu trữ…"), item_->count() == 0,
               [this, offset](const QJsonObject &result) {
            if (result.value("root") != inventory_.value("root")) {
                catalogStatus_->setStatus(Status::Error, trText("The storage root changed. Refresh Repositories.",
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
            catalogStatus_->setStatus(item_->count() ? Status::Success : Status::Empty, status);
        });
    }

    void previewOperation()
    {
        if (mutating_ || pending(Work::Inventory) || pending(Work::Catalog) || pending(Work::Transfer)) return;
        const auto action = operation();
        auto args = command(action, action == "Cleanup" ? QString{} : owner_->currentData().toString());
        args << "-Item" << item_->currentData().toString();
        if (action != "Cleanup") args << "-Area" << area_->currentData().toString();
        if ((action == "Migrate" || action == "Restore") && !target_->text().trimmed().isEmpty())
            args << "-TargetRoot" << target_->text().trimmed();
        clearTransfer();
        auto listedPath = QDir::fromNativeSeparators(item_->currentData(Qt::ToolTipRole).toString());
        if (action == "Restore") listedPath = QDir(listedPath).filePath("payload");
        submit(Work::Transfer, args, lifecycleStatus_,
               trText("Preparing operation preview…", "Đang chuẩn bị bản xem trước…"), true,
               [this, args, listedPath](const QJsonObject &result) {
            const auto plan = result.value("plan").toObject();
            if (QDir::fromNativeSeparators(plan.value("source").toString()).compare(listedPath, pathCase) != 0) {
                lifecycleStatus_->setStatus(Status::Error, trText("The source location changed. Reload the item list.",
                                                 "Vị trí nguồn đã đổi. Hãy tải lại danh sách."));
                return;
            }
            transfer_ = {args, result.value("fingerprint").toString()};
            if (transfer_.fingerprint.isEmpty()) {
                lifecycleStatus_->setStatus(Status::Error,
                    trText("Storage returned no preview receipt.", "Lưu trữ không trả về biên nhận xem trước."));
                return;
            }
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
            lifecycleStatus_->setStatus(Status::Success,
                trText("Review the preview before confirming.", "Kiểm tra bản xem trước trước khi xác nhận."));
        });
    }

    void applyReview(const Review &review, DashboardStatus *status, bool configuring)
    {
        if (review.fingerprint.isEmpty() || anyWork()) return;
        if (configuring && canConfigure_ && !canConfigure_()) {
            status->setStatus(Status::Error,
                trText("Finish the active verification before switching roots.",
                       "Hoàn tất lượt kiểm chứng đang chạy trước khi đổi thư mục."));
            return;
        }
        const auto approved = review;
        QMessageBox confirm(QMessageBox::Question, windowTitle(),
            configuring ? (applyConfiguration_ ? trText("Save this validated configuration and reopen the Dashboard?",
                                                         "Lưu cấu hình đã xác thực và mở lại Dashboard?")
                : trText("Save this validated configuration for all eligible repositories?",
                         "Lưu cấu hình đã xác thực cho tất cả kho mã hợp lệ?"))
                        : trText("Apply the operation to the paths in the reviewed preview?",
                                 "Áp dụng thao tác cho các đường dẫn trong bản xem trước?"),
            QMessageBox::Yes | QMessageBox::No, this);
        confirm.setObjectName("storageConfirmation");
        confirm.button(QMessageBox::Yes)->setText(trText("Confirm", "Xác nhận"));
        confirm.button(QMessageBox::No)->setText(trText("Cancel", "Hủy"));
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec() != QMessageBox::Yes || anyWork() || review.fingerprint != approved.fingerprint) return;
        if (configuring && canConfigure_ && !canConfigure_()) {
            status->setStatus(Status::Error,
                trText("Finish the active verification before switching roots.",
                       "Hoàn tất lượt kiểm chứng đang chạy trước khi đổi thư mục."));
            return;
        }
        auto args = approved.arguments;
        args << "-ConfirmChange" << "-ExpectedPreview" << approved.fingerprint;
        if (configuring && applyConfiguration_) {
            if (!applyConfiguration_(args))
                status->setStatus(Status::Error, trText("Dashboard settings could not be flushed.",
                                                       "Không thể ghi cấu hình Dashboard."));
            return;
        }
        if (configuring) configuration_ = {};
        else transfer_ = {};
        submit(configuring ? Work::Configuration : Work::Transfer, args, status,
               configuring ? trText("Saving storage configuration…", "Đang lưu cấu hình lưu trữ…")
                           : trText("Applying confirmed operation…", "Đang áp dụng thao tác đã xác nhận…"),
               false, [this, status, configuring](const QJsonObject &) {
            if (configuring) {
                status->setStatus(Status::Success, trText("Configuration saved.", "Đã lưu cấu hình."));
                if (configurationChanged_) configurationChanged_();
                inspect(true);
            } else {
                clearCatalog();
                status->setStatus(Status::Success, trText("Operation completed.", "Đã hoàn tất thao tác."));
            }
        }, true);
    }

    void updateControls()
    {
        if (!preview_) return;
        const bool scanning = pending(Work::Inventory);
        const bool listing = pending(Work::Catalog);
        const bool transferring = pending(Work::Transfer);
        const bool hasInventory = !inventory_.value("root").toString().isEmpty();
        const bool editable = !pending(Work::Configuration) && !(scanning && syncInspect_) && !overridden();
        const bool lifecycleInputs = !mutating_ && !listing && !transferring;
        const bool lifecycleAction = lifecycleInputs && !scanning && hasInventory;
        root_->parentWidget()->setEnabled(editable);
        discovery_->parentWidget()->setEnabled(editable);
        keepDashboard_->setEnabled(editable);
        validate_->setEnabled(editable && !mutating_ && !root_->text().trimmed().isEmpty());
        save_->setEnabled(editable && !anyWork() && !configuration_.fingerprint.isEmpty());
        refresh_->setEnabled(!scanning && !listing && !transferring && !mutating_);
        operation_->setEnabled(lifecycleInputs);
        owner_->setEnabled(lifecycleInputs && !scanning && owner_->count() > 0);
        area_->setEnabled(lifecycleInputs);
        item_->setEnabled(lifecycleAction && item_->count());
        target_->parentWidget()->setEnabled(!mutating_ && !transferring);
        reload_->setEnabled(lifecycleAction && (operation() == "Cleanup" || owner_->count() > 0));
        more_->setVisible(nextOffset_ >= 0);
        more_->setEnabled(lifecycleAction && nextOffset_ >= 0);
        preview_->setEnabled(lifecycleAction && !item_->currentData().toString().isEmpty()
            && (operation() != "Migrate" || !target_->text().trimmed().isEmpty()));
        apply_->setEnabled(lifecycleAction && !anyWork() && !transfer_.fingerprint.isEmpty());
        if (close_) close_->setEnabled(!mutating_);
    }

    void submit(Work work, const QStringList &args, DashboardStatus *status, const QString &loading, bool placeholder,
                std::function<void(const QJsonObject &)> complete, bool mutation = false, DashboardStatus *also = nullptr)
    {
        if (closing_ || pending(work) || mutating_) return;
        const auto workspace = connection_.installed ? QDir::cleanPath(QCoreApplication::applicationDirPath() + "/..")
                                                      : connection_.repository;
        const auto script = storageScript_.isEmpty() ? QDir(workspace).filePath("scripts/continuity/storage.ps1") : storageScript_;
        DashboardCommand request;
        request.program = connection_.shell;
        request.directory = workspace;
        request.arguments = QStringList{"-NoProfile", "-NonInteractive", "-File", script} + args;
        request.preflight = [connection = connection_, script, workspace,
                             missing = trText("A trusted workspace and the Storage CLI are required.",
                                              "Cần không gian làm việc tin cậy và CLI lưu trữ.")] {
            return localFile(connection.shell, true) && worktreeRoot(connection.repository) && localFile(script)
                && (!connection.installed || QFileInfo(QDir(workspace).filePath("operational.json")).isFile())
                ? QString{} : missing;
        };
        request.timeoutMs = mutation ? 180000 : work == Work::Configuration ? 60000 : 120000;
        request.outputLimit = 512 * 1024;
        request.parseJson = true;
        request.loading = DashboardLoad::Background;
        request.interactive = true;
        if (mutation) request.mutationKey = "storage";
        mutating_ = mutation;
        status->setStatus(Status::Loading, loading, placeholder);
        if (also) also->setStatus(Status::Loading, trText("Checking storage…", "Đang kiểm tra lưu trữ…"),
                                  structure_->document()->isEmpty());
        job(work) = new DashboardProcess(std::move(request), this);
        updateControls();
        connect(job(work), &DashboardProcess::completed, this,
                [this, work, status, also, mutation, complete = std::move(complete)](const DashboardCommandResult &reply) {
            std::exchange(job(work), nullptr)->deleteLater();
            if (mutation) mutating_ = false;
            const bool success = reply.failure == DashboardCommandResult::Failure::None
                && reply.exitCode == 0 && reply.json.value("status") == "PASS" && reply.json.value("result").isObject();
            if (work == Work::Inventory) inventoryFailed_ = !success;
            if (success) {
                complete(reply.json.value("result").toObject());
            } else {
                const auto reason = reply.json.value("reason").toString();
                QString failure = trText("Storage request failed.", "Yêu cầu lưu trữ thất bại.");
                if (reply.failure == DashboardCommandResult::Failure::TimedOut)
                    failure = trText("Storage request timed out. ", "Yêu cầu lưu trữ quá thời gian. ")
                        + (mutation ? trText("Refresh and review the result before retrying.", "Làm mới và kiểm tra kết quả trước khi thử lại.")
                                    : trText("Try again when storage is available.", "Thử lại khi có thể truy cập lưu trữ."));
                else if (reply.failure == DashboardCommandResult::Failure::Preflight)
                    failure = reply.detail;
                else if (!reason.isEmpty())
                    failure = trText("Blocked · ", "Bị chặn · ") + reason;
                status->setStatus(Status::Error, failure);
                if (also) also->setStatus(Status::Error, failure);
                if (work == Work::Inventory && catalogStatus_->property("statusState").toString() == "loading")
                    catalogStatus_->setStatus(Status::Error, failure);
            }
            updateControls();
            loadVisibleCatalog();
        });
    }

    DashboardConnection connection_;
    bool vietnamese_;
    std::function<bool()> canConfigure_;
    std::function<void()> configurationChanged_;
    std::function<bool(const QStringList &)> applyConfiguration_;
    QString storageScript_;
    QSettings *preferences_;
    QTabWidget *tabs_ = nullptr;
    QLineEdit *root_ = nullptr, *discovery_ = nullptr, *search_ = nullptr, *repositoryPath_ = nullptr, *target_ = nullptr;
    QLabel *source_ = nullptr;
    QCheckBox *keepDashboard_ = nullptr;
    DashboardStatus *generalStatus_ = nullptr, *repositoryStatus_ = nullptr, *repositoryHealth_ = nullptr;
    DashboardStatus *catalogStatus_ = nullptr, *lifecycleStatus_ = nullptr;
    QPlainTextEdit *structure_ = nullptr, *transferDetails_ = nullptr;
    QTableWidget *table_ = nullptr;
    QComboBox *pathType_ = nullptr, *operation_ = nullptr, *owner_ = nullptr, *area_ = nullptr, *item_ = nullptr;
    QFormLayout *lifecycleForm_ = nullptr;
    QPushButton *validate_ = nullptr, *save_ = nullptr, *refresh_ = nullptr, *openPath_ = nullptr;
    QPushButton *reload_ = nullptr, *more_ = nullptr, *preview_ = nullptr, *apply_ = nullptr, *close_ = nullptr;
    std::array<DashboardProcess *, static_cast<size_t>(Work::Count)> jobs_{};
    DashboardProcess *pathProbe_ = nullptr;
    QJsonObject inventory_;
    QTimer filter_;
    Review configuration_, transfer_;
    QString pathReason_, checkedPath_;
    bool closing_ = false;
    bool syncInspect_ = false;
    bool inventoryFailed_ = false;
    bool mutating_ = false;
    bool catalogLoaded_ = false;
    int nextOffset_ = -1;
};
}

void DashboardSettings::openStorage()
{
    auto *dialog = new StorageDialog(appliedConnection_, vietnamese_, connectionChangeAllowed,
        [this] { emit connectionSaved(appliedConnection_); }, storageConfigurationHandler, storageScript, tablePreferences_, this);
    dialog->open();
}

void DashboardSettings::pickAppearanceColor(QColor DashboardAppearance::*channel)
{
    const bool accent = channel == &DashboardAppearance::accent;
    const bool background = channel == &DashboardAppearance::background;
    auto defaults = draft_;
    defaults.*channel = QColor();

    ColorPickerDialog::Options options;
    options.vietnamese = vietnamese_;
    options.current = draft_.*channel;
    options.title = accent ? text("Accent color", "Màu nhấn")
        : background ? text("Background color", "Màu nền") : text("Text color", "Màu chữ");
    options.defaultColor = accent ? defaults.effectiveAccent()
        : background ? defaults.effectiveBackground() : defaults.effectiveForeground();

    const auto preset = [this](const char *color, const char *english, const char *vietnamese) {
        return ColorPickerDialog::Preset{QColor(color), text(english, vietnamese)};
    };
    if (accent) {
        options.presets = {
            preset(violetAccent, "Violet", "Tím"), preset("#C03980", "Pink", "Hồng"),
            preset("#C74C51", "Red", "Đỏ"), preset(amberAccent, "Amber", "Hổ phách"),
            preset("#318047", "Green", "Xanh lá"), preset(tealAccent, "Teal", "Xanh ngọc")
        };
    } else {
        const bool pale = background ? draft_.isLight() : draft_.effectiveBackground().lightness() < 128;
        options.presets = {
            preset(pale ? "#FFFFFF" : "#0B1220", "Neutral", "Trung tính"),
            preset(pale ? "#E7EDF4" : "#233044", "Slate", "Xám xanh"),
            preset(pale ? "#E6EEFA" : "#172E4D", "Blue", "Xanh dương"),
            preset(pale ? "#EDE9F8" : "#302544", "Violet", "Tím"),
            preset(pale ? "#E6F0EC" : "#17342E", "Green", "Xanh lá"),
            preset(pale ? "#F4EDE4" : "#392D25", "Sand", "Màu cát")
        };
    }

    auto *picker = new ColorPickerDialog(options, this);
    picker->setAttribute(Qt::WA_DeleteOnClose);
    connect(picker, &QDialog::accepted, this, [this, channel, picker] {
        draft_.*channel = picker->selectedColor();
        saveAppearance();
    });
    connect(picker, &QDialog::rejected, this, &DashboardSettings::updateAppearanceControls);
    picker->open();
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
