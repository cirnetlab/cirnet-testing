#include "settings_controls.h"
namespace {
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
        description = text("Choose an existing local evidence profile.",
                           "Chọn hồ sơ bằng chứng cục bộ hiện có.");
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
            profile_->text().trimmed(), appliedConnection_.fixture, appliedConnection_.installed,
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
