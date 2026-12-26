#include "workflow_controls.h"

namespace {
QColor testingStatusColor(const QString &state, const QPalette &palette)
{
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    if (state == "PASS") return QColor(dark ? "#8cdbb9" : "#17664b");
    if (state == "FAIL" || state == "ERROR") return QColor(dark ? "#ffabb1" : "#a92c38");
    if (state == "BLOCKED") return QColor(dark ? "#ffd083" : "#925516");
    if (state == "AVAILABLE" || state == "RUNNING" || state == "STARTING" || state == "CANCELLING" || state == "FINISHING")
        return QColor(dark ? "#a4caff" : "#174e91");
    return palette.color(QPalette::Text);
}

void paintTestingBadge(QPainter &painter, const QRect &rect, const QString &label, const QString &state,
                       const QPalette &palette, const QFontMetrics &metrics)
{
    auto color = testingStatusColor(state, palette);
    auto background = color;
    background.setAlpha(32);
    painter.setPen(Qt::NoPen);
    painter.setBrush(background);
    painter.drawRoundedRect(rect, 6, 6);
    painter.setPen(color);
    painter.drawText(rect, Qt::AlignCenter, metrics.elidedText(label, Qt::ElideRight, qMax(0, rect.width() - 10)));
}

class TestingBadge final : public QLabel {
public:
    explicit TestingBadge(const char *name)
    {
        setObjectName(name);
        setTextFormat(Qt::PlainText);
        setAlignment(Qt::AlignCenter);
        setContentsMargins(7, 3, 7, 3);
    }

    void setBadge(const QString &label, const QString &code)
    {
        setProperty("statusCode", code);
        setText(label);
        setToolTip(label);
        setVisible(!label.isEmpty());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        paintTestingBadge(painter, rect(), text(), property("statusCode").toString(), window()->palette(), fontMetrics());
    }
};

class TestingWarning final : public QFrame {
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto edge = testingStatusColor("BLOCKED", window()->palette());
        auto fill = edge;
        fill.setAlpha(27);
        edge.setAlpha(156);
        painter.setPen(edge);
        painter.setBrush(fill);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
    }
};

class TestingCheckRow final : public QStyledItemDelegate {
public:
    enum Role { Description = Qt::UserRole + 1, Availability, AvailabilityCode, Result, ResultCode };
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return {QStyledItemDelegate::sizeHint(option, index).width(), option.fontMetrics.lineSpacing() * 2 + 20};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto frame = option;
        initStyleOption(&frame, index);
        frame.text.clear();
        const auto *style = frame.widget ? frame.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &frame, painter, frame.widget);
        painter->save();
        painter->setClipRect(option.rect);
        painter->setRenderHint(QPainter::Antialiasing);
        const auto area = option.rect.adjusted(10, 5, -10, -5);
        const auto &metrics = option.fontMetrics;
        const int line = metrics.lineSpacing();
        const auto availability = index.data(Availability).toString();
        const auto result = index.data(Result).toString();
        const int badgeWidth = availability.isEmpty() && result.isEmpty() ? 0
            : qMin(qMax(metrics.horizontalAdvance(availability), metrics.horizontalAdvance(result)) + 14, area.width() / 2);
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const auto ink = option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
        const auto &theme = option.widget ? option.widget->window()->palette() : option.palette;
        painter->setFont(option.font);
        const bool twoBadges = !availability.isEmpty() && !result.isEmpty();
        const QRect badge(area.right() - badgeWidth + 1,
                          area.center().y() - (twoBadges ? line + 2 : line / 2), badgeWidth, line + 1);
        if (badgeWidth > 10) {
            if (!availability.isEmpty())
                paintTestingBadge(*painter, badge, availability, index.data(AvailabilityCode).toString(), theme, metrics);
            if (!result.isEmpty())
                paintTestingBadge(*painter, twoBadges ? badge.translated(0, line + 4) : badge,
                                  result, index.data(ResultCode).toString(), theme, metrics);
        }
        QRect text = area.adjusted(0, 0, -(badgeWidth ? badgeWidth + 9 : 0), 0);
        text.setTop(area.center().y() - line);
        text.setHeight(line);
        QFont titleFont = option.font;
        titleFont.setBold(true);
        painter->setFont(titleFont);
        painter->setPen(ink);
        painter->drawText(text, Qt::AlignVCenter, QFontMetrics(titleFont).elidedText(index.data().toString(), Qt::ElideRight, text.width()));
        painter->setFont(option.font);
        painter->drawText(text.translated(0, line), Qt::AlignVCenter,
                          metrics.elidedText(index.data(Description).toString(), Qt::ElideRight, text.width()));
        painter->restore();
    }
};

class TestingOutcomeBar final : public QWidget {
public:
    TestingOutcomeBar() { setMinimumHeight(10); }

    void setCounts(std::array<double, 3> counts, double total, const QString &description)
    {
        counts_ = counts;
        total_ = total;
        setAccessibleName(description);
        setToolTip(description);
        setVisible(total_ > 0);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (total_ <= 0) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath track;
        track.addRoundedRect(rect(), height() / 2.0, height() / 2.0);
        const auto &theme = window()->palette();
        painter.fillPath(track, theme.color(QPalette::Mid));
        painter.setClipPath(track);
        const std::array<QString, 3> codes{"PASS", "FAIL", "BLOCKED"};
        qreal offset = 0;
        for (size_t index = 0; index < counts_.size(); ++index) {
            const qreal length = width() * counts_[index] / total_;
            painter.fillRect(QRectF(offset, 0, length, height()), testingStatusColor(codes[index], theme));
            offset += length;
        }
    }

private:
    std::array<double, 3> counts_{};
    double total_ = 0;
};

QWidget *testingEmptyState(QStackedWidget *stack, QLabel *&title, QLabel *&description, const char *name)
{
    auto *panel = new QFrame;
    panel->setObjectName(name);
    auto *layout = new QVBoxLayout(panel);
    title = caption({}, "panelTitle");
    description = caption({});
    for (auto *label : {title, description}) label->setAlignment(Qt::AlignCenter);
    layout->addStretch();
    layout->addWidget(title);
    layout->addWidget(description);
    layout->addStretch();
    stack->addWidget(panel);
    return panel;
}

QWidget *verificationHeading(QLabel *title, QStyle::StandardPixmap symbol)
{
    auto *heading = new QWidget;
    auto *row = new QHBoxLayout(heading);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(7);
    auto *icon = new QLabel;
    icon->setPixmap(dashboardFeatureIcon(symbol, heading).pixmap(QSize(16, 16), heading->devicePixelRatioF()));
    row->addWidget(icon, 0, Qt::AlignVCenter);
    row->addWidget(title, 1);
    return heading;
}

class VerificationPage final : public VerificationWorkspace {
public:
    VerificationPage(DashboardConnection source, Copy copy, bool benchmark, QSettings &preferences, QWidget *parent)
        : VerificationWorkspace(parent), source_(std::move(source)), copy_(copy), benchmark_(benchmark), preferences_(preferences)
    {
        copy_.translations = &translations_;
        setObjectName(benchmark ? "benchmarkWorkspace" : "testingWorkspace");
        auto *root = new QVBoxLayout(this);
        auto *configurationPanel = new QFrame;
        configurationPanel->setObjectName("panel");
        auto *configuration = new QVBoxLayout(configurationPanel);
        auto *contextActions = new DashboardControlRow;
        context_ = caption({});
        context_->setObjectName("verificationContext");
        auto *identity = new QWidget;
        auto *metadata = new QVBoxLayout(identity);
        metadata->setContentsMargins(0, 0, 0, 0);
        metadata->setSpacing(3);
        repositoryName_ = caption({}, "panelTitle");
        metadata->addWidget(verificationHeading(repositoryName_, QStyle::SP_DirIcon));
        metadata->addWidget(context_);
        contextActions->addWidget(identity, 1);
        if (!benchmark_) {
            readinessBadge_ = new TestingBadge("testingReadiness");
            contextActions->addWidget(readinessBadge_);
        }
        auto *configure = new QToolButton(configurationPanel);
        configure->setObjectName("verificationConfiguration");
        configure->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        configure->setText(copy_("Configuration", "Cấu hình"));
        contextActions->addWidget(configure);
        configuration->addLayout(contextActions);

        configurationDialog_ = new QDialog(this);
        configurationDialog_->setObjectName(benchmark_ ? "benchmarkConfigurationDialog" : "testingConfigurationDialog");
        auto *dialogLayout = new QVBoxLayout(configurationDialog_);
        auto *detailsPanel = new QWidget;
        QVBoxLayout *setupContent = nullptr;
        if (benchmark_) {
            auto *setup = planningScroll(configurationDialog_, "benchmarkSetupScroll");
            setupContent = static_cast<QVBoxLayout *>(setup->widget()->layout());
            setupContent->setContentsMargins(0, 0, 0, 0);
            setupContent->addWidget(detailsPanel);
            dialogLayout->addWidget(setup, 1);
        } else {
            dialogLayout->addWidget(detailsPanel);
        }
        auto *close = button(dialogLayout, copy_("Close", "Đóng"),
                             benchmark_ ? "benchmarkConfigurationClose" : "testingConfigurationClose");
        dialogLayout->setAlignment(close, Qt::AlignRight);
        connect(close, &QPushButton::clicked, configurationDialog_, &QDialog::accept);
        connect(configure, &QToolButton::clicked, this, [this] {
            configurationDialog_->setWindowTitle(benchmark_ ? copy_("Measurement Setup", "Thiết lập đo")
                : copy_("Testing configuration", "Cấu hình kiểm thử"));
            if (benchmark_) {
                const auto available = screen()->availableGeometry().size();
                configurationDialog_->resize(qMin(660, available.width() - 32), qMin(550, available.height() - 64));
            }
            configurationDialog_->open();
            scheduleConfigurationChoices();
        });
        auto *form = new QFormLayout(detailsPanel);
        form->setContentsMargins(0, 0, 0, 0);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        if (benchmark_) {
            detailsPanel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        }
        repositoryChoices_ = editableChoices("verificationRepository", source_.repository);
        repository_ = repositoryChoices_->lineEdit();
        revisionChoices_ = new DashboardRevisionPicker("verificationRevision", copy_.vietnamese);
        revisionChoices_->setRepository(source_.repository);
        revision_ = revisionChoices_->editor();
        revision_->setText(source_.revision);
        const auto savedCompiler = preferences_.value("verificationRustc").toString();
        const auto registryBinding = preferences_.value(dashboardToolSettingsKey(preferences_, source_.repository, "rustc")).toString();
        engineChoices_ = editableChoices("verificationEngine", registryBinding.isEmpty() ? savedCompiler : registryBinding);
        engine_ = engineChoices_->lineEdit();
        engine_->setPlaceholderText(copy_("Absolute path to rustc", "Đường dẫn tuyệt đối đến rustc"));
        addPicker(form, copy_("Checkout", "Kho mã"), repositoryChoices_, "verificationBrowseRepository", true);
        form->addRow(copy_("Exact commit", "Commit đã ghim"), revisionChoices_);
        addPicker(form, copy_("Reviewed Rust compiler", "Trình biên dịch Rust đã đối chiếu"), engineChoices_, "verificationBrowseEngine", false);
        profileChoices_ = editableChoices("verificationProductProfile", preferences_.value("verificationProductProfile").toString());
        productProfile_ = profileChoices_->lineEdit();
        productProfile_->setPlaceholderText(copy_("Optional reviewed product JSON", "Hồ sơ JSON sản phẩm đã duyệt, tùy chọn"));
        if (benchmark_) {
            for (QWidget *choice : QList<QWidget *>{repositoryChoices_, revisionChoices_, engineChoices_, profileChoices_})
                choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        addPicker(form, copy_("Product profile", "Hồ sơ sản phẩm"), profileChoices_, "verificationBrowseProfile", false);
        auto *scanRow = new QHBoxLayout;
        configurationChoicesStatus_ = caption({});
        if (benchmark_) configurationChoicesStatus_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        configurationChoicesStatus_->setObjectName("verificationChoicesStatus");
        scanRow->addWidget(configurationChoicesStatus_, 1);
        auto *refreshChoices = button(scanRow, copy_("Refresh lists", "Làm mới danh sách"), "verificationRefreshChoices");
        form->addRow(scanRow);
        connect(refreshChoices, &QPushButton::clicked, this, [this] {
            revisionChoices_->refresh(true);
            refreshConfigurationChoices();
        });
        auto *generate = new QPushButton(copy_("Generate software profile", "Tạo hồ sơ kiểm thử phần mềm"));
        generate->setObjectName("verificationGenerateProfile");
        form->addRow(generate);
        connect(generate, &QPushButton::clicked, this, [this] {
            if (busy_ || running_) return;
            busy_ = true;
            controls();
            status_->setText(copy_("Preparing committed software checks…", "Đang chuẩn bị phép kiểm từ commit…"));
            submit("GenerateProfile", {}, [this](const auto &response, const auto &error) {
                busy_ = false;
                const auto path = response.value("result").toObject().value("path").toString();
                if (!error.isEmpty() || response.value("status") != "PASS" || path.isEmpty()) {
                    status_->setText(responseMessage(response, error));
                    controls();
                    return;
                }
                productProfile_->setText(QDir::toNativeSeparators(path));
                rememberChoice("profiles", productProfile_->text());
                preferences_.setValue("verificationProductProfile", productProfile_->text());
                preferences_.sync();
                refreshConfigurationChoices();
                discover();
            });
        });
        if (!benchmark_) configurationDialog_->resize(660, configurationDialog_->sizeHint().height());
        capabilities_ = new DashboardComboBox(this);
        capabilities_->setObjectName("verificationCapability");
        capabilities_->setPlaceholderText(copy_("Discover available commands first", "Dò các lệnh khả dụng trước"));
        if (benchmark_) {
            auto *workload = new QFormLayout;
            workload->setContentsMargins(0, 0, 0, 0);
            workload->setRowWrapPolicy(QFormLayout::WrapLongRows);
            capabilities_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            workload->addRow(copy_("Workload", "Tác vụ đo"), capabilities_);
            setupContent->addLayout(workload);
        } else {
            capabilities_->hide();
        }

        auto *commands = new DashboardControlRow;
        discover_ = button(commands, benchmark ? copy_("Find benchmarks", "Tìm benchmark")
                                              : copy_("Find checks", "Tìm phép kiểm"), "verificationDiscover");
        preview_ = button(commands, copy_("Preview", "Xem trước"), "verificationPreview");
        run_ = button(commands, copy_("Run approved command", "Chạy lệnh đã duyệt"), "verificationRun", true);
        cancel_ = button(commands, copy_("Cancel run", "Hủy lượt chạy"), "verificationCancel");
        liveLogs_ = new QPushButton(copy_("Run logs", "Nhật ký chạy"));
        liveLogs_->setObjectName("verificationLiveLogs");
        liveLogs_->setEnabled(false);
        connect(liveLogs_, &QPushButton::clicked, this, [this] { openRunLogs(runLogPath_); });
        if (!benchmark_) {
            commands->addWidget(liveLogs_);
            commands->addStretch();
        }
        status_ = benchmark_ ? caption({}) : new DashboardStatus("verificationStatus");
        status_->setObjectName("verificationStatus");
        recovery_ = new QPushButton;
        recovery_->setObjectName("verificationRecovery");
        recovery_->hide();
        connect(recovery_, &QPushButton::clicked, this, [this] {
            if (recoveryRequested) recoveryRequested(recoveryRoute_);
        });
        summary_ = caption({});
        summary_->setObjectName("verificationSummary");
        summary_->hide();

        auto *tabs = new DashboardTabWidget;
        tabs_ = tabs;
        auto *results = new QWidget;
        auto *resultsLayout = new QVBoxLayout(results);
        samples_ = new QVBoxLayout;
        output_ = textArea(true, "verificationOutput");
        output_->setPlaceholderText(copy_("Discover capabilities, then select a command to preview its exact inputs.",
                                         "Dò khả năng thực thi, rồi chọn lệnh để xem trước đầu vào."));
        if (benchmark_) {
            setupContent->addLayout(commands);
            setupContent->addWidget(status_);
            setupContent->addWidget(recovery_, 0, Qt::AlignLeft);
            benchmarkPreview_ = textArea(true, "benchmarkConfigurationPreview");
            benchmarkPreview_->setAccessibleName(copy_("Exact command preview", "Xem trước lệnh chính xác"));
            benchmarkPreview_->setMinimumHeight(145);
            benchmarkPreview_->hide();
            setupContent->addWidget(benchmarkPreview_);
            setupContent->addStretch(1);
            auto *scroll = planningScroll(results, "benchmarkMeasurementsScroll");
            scroll->viewport()->setObjectName("benchmarkMeasurementsViewport");
            auto *content = scroll->widget();
            auto *body = static_cast<QVBoxLayout *>(content->layout());
            body->setContentsMargins(0, 0, 0, 0);
            benchmarkMessage_ = caption({}, "notice");
            body->addWidget(benchmarkMessage_);
            summary_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            body->addWidget(summary_);
            body->addWidget(liveLogs_, 0, Qt::AlignLeft);
            samples_->setSpacing(8);
            body->addLayout(samples_);
            benchmarkDetails_ = new QToolButton(content);
            benchmarkDetails_->setObjectName("benchmarkTechnicalDetails");
            benchmarkDetails_->setText(copy_("Technical details (JSON)", "Chi tiết kỹ thuật (JSON)"));
            benchmarkDetails_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            benchmarkDetails_->setCheckable(true);
            setDashboardDisclosureIcon(benchmarkDetails_, false);
            benchmarkDetails_->hide();
            body->addWidget(benchmarkDetails_, 0, Qt::AlignLeft);
            output_->setMinimumHeight(120);
            body->addWidget(output_);
            body->addStretch(1);
            connect(benchmarkDetails_, &QToolButton::toggled, this, [this](bool open) {
                output_->setVisible(open);
                setDashboardDisclosureIcon(benchmarkDetails_, open);
            });
            resultsLayout->addWidget(scroll, 1);
            tabs->addNavigationTab(results, copy_("Measurements", "Kết quả đo"), DashboardGlyph::Benchmark);
        } else {
            buildTestingChecks(resultsLayout, commands);
            tabs->setObjectName("testingWorkspaceTabs");
            tabs->addNavigationTab(results, copy_("Checks", "Phép kiểm"), DashboardGlyph::Testing);
        }
        auto *history = new QWidget;
        auto *historyLayout = new QVBoxLayout(history);
        historySearch_ = new QLineEdit;
        historySearch_->setObjectName("verificationHistorySearch");
        historySearch_->setAccessibleName(copy_("Filter recent run history", "Lọc lịch sử lượt chạy gần đây"));
        historySearch_->setPlaceholderText(copy_("Filter by workload, status, revision or run ID",
                                                 "Lọc theo tác vụ, trạng thái, commit hoặc mã lượt chạy"));
        historySearch_->setClearButtonEnabled(true);
        if (benchmark_) historyLayout->addWidget(historySearch_);
        auto *historyActions = new DashboardControlRow;
        historyRun_ = new DashboardComboBox(this);
        historyRun_->setObjectName("verificationHistoryRun");
        historyRun_->setAccessibleName(copy_("Selected run", "Lượt chạy đã chọn"));
        if (benchmark_) historyActions->addWidget(historyRun_, 1);
        else historyRun_->hide();
        historyLoad_ = button(historyActions, benchmark_ ? copy_("Refresh history", "Làm mới lịch sử")
                                                        : copy_("Refresh reports", "Làm mới báo cáo"), "verificationHistory");
        historyOpen_ = button(historyActions, copy_("Inspect", "Xem kết quả"), "verificationInspect");
        historyWrite_ = button(historyActions, copy_("Export JSON", "Xuất JSON"), "verificationExport");
        if (benchmark_) historyLayout->addLayout(historyActions);
        historyStatus_ = new DashboardStatus("verificationHistoryStatus");
        if (benchmark_) historyLayout->addWidget(historyStatus_);
        if (benchmark_) {
            auto *comparison = new DashboardControlRow;
            compareBase_ = new DashboardComboBox;
            compareBase_->setObjectName("verificationComparisonBaseline");
            compareBase_->setAccessibleName(copy_("Baseline run", "Lượt chạy cơ sở"));
            comparison->addWidget(caption(copy_("Baseline run", "Lượt chạy cơ sở")));
            comparison->addWidget(compareBase_, 1);
            compare_ = button(comparison, copy_("Compare", "So sánh"), "verificationCompare");
            trend_ = button(comparison, copy_("History trend", "Xu hướng lịch sử"), "verificationBenchmarkTrend");
            connect(trend_, &QPushButton::clicked, this, [this] { showHistoryTrend(); });
            historyLayout->addLayout(comparison);
            connect(compare_, &QPushButton::clicked, this, [this] {
                historyAction("Compare", {{"baselineRunId", compareBase_->currentData().toString()}});
            });
            connect(compareBase_, &QComboBox::currentIndexChanged, this, [this] { controls(); });
        }
        historySamples_ = new QVBoxLayout;
        historyOutput_ = textArea(true, "verificationHistoryOutput");
        if (benchmark_) {
            auto *scroll = planningScroll(history, "benchmarkCompareScroll");
            auto *body = static_cast<QVBoxLayout *>(scroll->widget()->layout());
            body->setContentsMargins(0, 0, 0, 0);
            body->addLayout(historySamples_);
            historyOutput_->setMinimumHeight(160);
            body->addWidget(historyOutput_, 1);
            historyLayout->addWidget(scroll, 1);
            historyStatus_->attachPlaceholder(historyOutput_->viewport());
        } else {
            buildTestingReports(historyLayout, historyActions);
        }
        tabs->addNavigationTab(history, benchmark ? copy_("Compare saved runs", "So sánh các lượt đo")
                                                  : copy_("Test reports", "Báo cáo kiểm thử"), DashboardGlyph::Evidence);
        if (!benchmark_) buildTestingSession(tabs);
        if (benchmark_) {
            tabs->setObjectName("benchmarkWorkspaceTabs");
            resultsLayout->setContentsMargins(10, 10, 10, 10);
            historyLayout->setContentsMargins(10, 10, 10, 10);
        }
        root->addWidget(configurationPanel);
        root->addWidget(tabs, 1);
        connect(discover_, &QPushButton::clicked, this, [this] { discover(); });
        connect(preview_, &QPushButton::clicked, this, [this] { preview(); });
        connect(run_, &QPushButton::clicked, this, [this] { run(); });
        connect(cancel_, &QPushButton::clicked, this, [this] { cancel(); });
        connect(historyLoad_, &QPushButton::clicked, this, [this] { historyAction("History"); });
        connect(historyOpen_, &QPushButton::clicked, this, [this] { historyAction("Status"); });
        connect(historyWrite_, &QPushButton::clicked, this, [this] { historyAction("Export"); });
        connect(historySearch_, &QLineEdit::textChanged, this, [this] { updateHistoryRuns(); });
        connect(historyRun_, &QComboBox::currentIndexChanged, this, [this] {
            selectedHistoryRun_ = historyRun_->currentData().toString();
            if (reportsTable_) selectReportRow();
            resetHistoryDetails();
            if (reportsTable_ && !historyBusy_) updateTestingHistoryStatus();
            controls();
        });
        connect(capabilities_, &QComboBox::currentIndexChanged, this, [this] {
            focusedCheck_.clear();
            if (explorer_) {
                selectedCheck_ = capabilities_->currentData().toString();
                updateExplorer();
            }
            invalidate();
        });
        for (auto *field : {repository_, revision_, engine_, productProfile_})
            connect(field, &QLineEdit::textChanged, this, [this] {
                const QSignalBlocker block(capabilities_);
                capabilities_->clear();
                focusedCheck_.clear();
                ++discoveryGeneration_;
                if (explorer_) {
                    selectedCheck_.clear();
                    testingCapabilities_ = {};
                    discoveryError_.clear();
                    discoveryObserved_ = false;
                    testResults_.clear();
                    testDetailTabs_->setCurrentIndex(0);
                    updateExplorer();
                }
                invalidate();
            });
        monitor_.setInterval(1400);
        connect(&monitor_, &QTimer::timeout, this, [this] { observe(); });
        configurationChoicesTimer_.setSingleShot(true);
        configurationChoicesTimer_.setInterval(350);
        connect(&configurationChoicesTimer_, &QTimer::timeout, this, [this] { refreshConfigurationChoices(); });
        connect(repository_, &QLineEdit::textChanged, this, [this] {
            if (revisionChoices_->setRepository(repository_->text())) {
                revision_->clear();
                productProfile_->clear();
            }
            ++configurationChoicesGeneration_;
            scannedProfiles_ = {};
            setChoices(profileChoices_, {});
            scheduleConfigurationChoices();
            ++historyGeneration_;
            historyObserved_ = false;
            historyError_.clear();
            replaceHistory({});
            if (reportsTable_) updateTestingHistoryStatus();
        });
        connect(revision_, &QLineEdit::textChanged, this, [this] { updateProfileChoices(true); });
        connect(revisionChoices_, &DashboardRevisionPicker::commitSelected, this, [this] {
            registryContext_ = false;
            updateProfileChoices(true);
        });
        connect(repositoryChoices_, &QComboBox::activated, this, [this] { chooseCheckout(); });
        connect(repository_, &QLineEdit::textEdited, this, [this] { registryContext_ = false; });
        connect(revision_, &QLineEdit::textEdited, this, [this] { registryContext_ = false; });
        connect(profileChoices_, &QComboBox::activated, this, [this] { rememberChoice("profiles", productProfile_->text()); });
        connect(productProfile_, &QLineEdit::editingFinished, this, [this] {
            const auto path = productProfile_->text().trimmed();
            if (!localAbsolute(path) || profileChoices_->findText(path) >= 0) return;
            rememberChoice("profiles", path);
            scheduleConfigurationChoices();
        });
        connect(engine_, &QLineEdit::editingFinished, this, [this] {
            const auto path = engine_->text().trimmed();
            if (localAbsolute(path)) rememberChoice("compilers", path);
        });
        configurationChoicesRepository_ = checkoutKey(source_.repository);
        loadCheckoutChoices();
        if (benchmark_) scheduleConfigurationChoices();
        invalidate();
        if (engine_->text().isEmpty()) discoverCompiler();
    }

    bool isRunning() const override { return running_; }

    void retranslate(bool vietnamese) override {
        if (copy_.vietnamese == vietnamese) return;
        copy_.vietnamese = vietnamese;
        revisionChoices_->retranslate(vietnamese);
        translateControls(this, translations_, vietnamese);
        if (auto *host = tabs_->findChild<QWidget *>("testingProductProfiles"))
            tabs_->setTabText(tabs_->indexOf(host), copy_("Product Profiles", "Hồ sơ sản phẩm"));
        if (explorer_) {
            updateTestingContext();
            updateTestingFilters();
            updateExplorer();
            showTestingOverview();
            showTestingResult(false);
            refreshLogModes();
            output_->setPlaceholderText(copy_("Command preview, diagnostics and recorded logs appear here.",
                                             "Bản xem trước lệnh, chẩn đoán và log đã ghi sẽ hiển thị ở đây."));
            for (auto *tree : findChildren<QTreeWidget *>("verificationResultTree")) {
                tree->setHeaderLabels({copy_("Observation", "Quan sát"), copy_("Details", "Chi tiết")});
                for (int row = 0; row < tree->topLevelItemCount(); ++row) {
                    auto *item = tree->topLevelItem(row);
                    const auto label = item->text(0);
                    for (const auto &[english, localized] : Fields{{"Failed case", "Ca kiểm thử lỗi"},
                            {"Diagnostic", "Chẩn đoán"}, {"Evidence report", "Báo cáo bằng chứng"}})
                        if (label == english || label == localized) item->setText(0, vietnamese ? localized : english);
                }
            }
            updateReportHeaders();
            updateTestingReportRows();
            configurationDialog_->setWindowTitle(copy_("Testing configuration", "Cấu hình kiểm thử"));
        } else {
            configurationDialog_->setWindowTitle(copy_("Measurement Setup", "Thiết lập đo"));
            benchmarkPreview_->setAccessibleName(copy_("Exact command preview", "Xem trước lệnh chính xác"));
        }
    }

    QString discoveryKey() const override {
        const auto repo = target();
        return discoveryKey({repo.repository, repo.revision, productProfile_->text().trimmed()});
    }

    QString discoveryKey(const WorkspaceRepository &binding) const override {
        if (binding.path.isEmpty() || binding.revision.isEmpty() || !binding.verificationProblem.isEmpty()) return {};
        return QStringList{QDir::fromNativeSeparators(binding.path), binding.revision,
            engine_->text().trimmed(), binding.profile}.join(QChar(0));
    }

    bool resolvingDiscoveryCompiler() const override { return resolvingDiscoveryCompiler_; }

    DashboardProcess *inspectCapabilities(const WorkspaceRepository &binding, WorkspaceReply reply) override {
        auto scope = target();
        scope.repository = binding.path;
        scope.revision = binding.revision;
        return invoke(this, source_, copy_, Workflow::verification, "Discover", {}, engine_->text().trimmed(),
                      std::move(reply), scope, binding.profile, DashboardLoad::Background);
    }

    bool preloadCapabilities(WorkspaceReply reply) override {
        if (busy_ || running_ || backgroundDiscovering_ || discoveryKey().isEmpty()) return false;
        backgroundDiscovering_ = true;
        const auto generation = discoveryGeneration_;
        backgroundDiscoveryGeneration_ = generation;
        backgroundDiscovery_ = submit("Discover", {}, [this, generation, reply = std::move(reply)](const auto &response, const auto &error) {
            backgroundDiscovery_.clear();
            backgroundDiscovering_ = false;
            const bool requested = std::exchange(foregroundDiscovery_, false);
            if (requested) {
                busy_ = false;
                if (generation == discoveryGeneration_) showCapabilities(response, error, true);
                else controls();
            }
            if (generation != discoveryGeneration_) reply({}, {});
            else reply(response, error);
        }, DashboardLoad::Background);
        return true;
    }

    bool cancelPreloadCapabilities() override {
        if (!backgroundDiscovery_ || foregroundDiscovery_) return false;
        backgroundDiscovery_->cancel();
        backgroundDiscovery_->deleteLater();
        backgroundDiscovery_.clear();
        backgroundDiscovering_ = false;
        return true;
    }

    void applyCachedCapabilities(const QString &key, const QJsonObject &response, const QString &error) override {
        if (busy_ || running_ || (benchmark_ && !focusedCheck_.isEmpty()) || !fingerprint_.isEmpty() || key != discoveryKey()) return;
        if (capabilities_->count() && (!error.isEmpty() || response.value("status") != "PASS")) return;
        const bool showDetails = output_->document()->isEmpty() || output_->toPlainText() == lastCapabilityOutput_
            || (benchmarkDetails_ && benchmarkDetails_->isHidden() && samples_->count() == 0);
        showCapabilities(response, error, showDetails);
    }

    unsigned historyGeneration() const override { return historyGeneration_; }

    void applyCachedHistory(const QString &repository, unsigned generation, const QJsonArray &runs) override {
        if (historyBusy_ || historyGeneration_ != generation
            || QDir::cleanPath(QDir::fromNativeSeparators(target().repository)) != repository) return;
        historyObserved_ = true;
        historyError_.clear();
        replaceHistory(runs);
        if (reportsTable_) updateTestingHistoryStatus();
    }

    void selectRepository(const QString &path, const QString &revision, const QString &profile) override {
        if (path.isEmpty()) return;
        if (!pendingWorkload_.isEmpty() && discoveryKey({path, revision, profile}) != discoveryKey(pendingWorkloadBinding_))
            pendingWorkload_.clear();
        if (target().repository == path && target().revision == revision && productProfile_->text() == profile) {
            deferredRepository_ = {};
            return;
        }
        if (busy_ || historyBusy_ || running_) {
            deferredRepository_ = {path, revision, profile};
            return;
        }
        deferredRepository_ = {};
        registryContext_ = true;
        repository_->setText(path);
        revision_->setText(revision);
        productProfile_->setText(profile);
        scheduleConfigurationChoices();
    }

    void focusWorkload(const WorkspaceRepository &binding, const QString &id) override {
        selectRepository(binding.path, binding.revision, binding.profile);
        pendingWorkload_ = id;
        pendingWorkloadBinding_ = binding;
        startWorkloadDiscovery();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        VerificationWorkspace::resizeEvent(event);
        if (testingSplit_) {
            const auto orientation = width() >= qMax(740, fontMetrics().averageCharWidth() * 98)
                ? Qt::Horizontal : Qt::Vertical;
            if (testingSplit_->orientation() != orientation) {
                testingSplit_->setOrientation(orientation);
                testingSplit_->setSizes(orientation == Qt::Horizontal ? QList<int>{320, 620} : QList<int>{200, 410});
            }
        }
    }

private:
    using State = DashboardStatus::State;

    QString testStatus(const QString &value) const
    {
        if (value == "BLOCKED") return copy_("Blocked", "Bị chặn");
        if (value == "NOT_RUN") return copy_("Not run", "Chưa chạy");
        if (value == "RUNNING") return copy_("Running", "Đang chạy");
        if (value == "STARTING") return copy_("Starting", "Đang khởi động");
        if (value == "CANCELLING") return copy_("Cancelling", "Đang hủy");
        if (value == "FINISHING") return copy_("Reading results", "Đang đọc kết quả");
        if (value == "ERROR") return copy_("Error", "Lỗi");
        if (value == "CANCELLED") return copy_("Cancelled", "Đã hủy");
        return value;
    }

    QString availabilityLabel(const QString &code) const
    {
        if (code == "AVAILABLE") return copy_("Available", "Khả dụng");
        if (code == "BLOCKED") return testStatus(code);
        if (code == "NOT_RUN") return copy_("Unavailable", "Không khả dụng");
        return copy_("Unknown", "Chưa rõ");
    }

    QString resultLabel(const QString &code) const
    {
        return code.isEmpty() ? copy_("No result", "Chưa có kết quả") : testStatus(code);
    }

    bool isTest(const QJsonObject &check) const
    {
        const auto operations = check.value("capabilities").toArray();
        return check.value("kind") == "test" || operations.contains("test") || operations.contains("e2e");
    }

    QString testKind(const QJsonObject &check) const
    {
        const auto operations = check.value("capabilities").toArray();
        if (operations.contains("e2e")) return copy_("End-to-end test", "Kiểm thử đầu cuối");
        if (operations.contains("static-analysis")) return copy_("Static analysis", "Phân tích tĩnh");
        if (check.value("id") == "rust-test") return copy_("Regression test", "Kiểm thử hồi quy");
        return isTest(check) ? copy_("Test", "Kiểm thử") : copy_("Analysis", "Phân tích");
    }

    QString integrationKey(const QJsonObject &check) const
    {
        const auto value = check.value("integration").toString();
        return value == "fixture" ? QStringLiteral("fixture-only") : value;
    }

    QString integrationLabel(const QString &value) const
    {
        if (value == "native") return copy_("Local execution", "Thực thi cục bộ");
        if (value == "fixture" || value == "fixture-only") return copy_("Fixture only", "Chỉ dùng cho fixture");
        if (value == "separate") return copy_("Separate workflow", "Luồng riêng");
        return value;
    }

    void buildTestingChecks(QVBoxLayout *layout, DashboardControlRow *commands)
    {
        testingSplit_ = new DashboardSplitter(Qt::Horizontal);
        testingSplit_->setObjectName("testingWorkspaceSplit");
        testingSplit_->setChildrenCollapsible(false);
        auto *explorerPanel = new QFrame;
        explorerPanel->setObjectName("panel");
        auto *left = new QVBoxLayout(explorerPanel);
        auto *heading = new DashboardControlRow;
        heading->addWidget(verificationHeading(caption(copy_("Test Explorer", "Danh sách phép kiểm"), "panelTitle"), QStyle::SP_FileDialogListView), 1);
        commands->removeWidget(discover_);
        heading->addWidget(discover_);
        left->addLayout(heading);
        testSearch_ = new QLineEdit;
        testSearch_->setObjectName("testingCheckSearch");
        testSearch_->setPlaceholderText(copy_("Search checks…", "Tìm phép kiểm…"));
        testSearch_->setAccessibleName(testSearch_->placeholderText());
        testSearch_->setClearButtonEnabled(true);
        left->addWidget(testSearch_);
        auto *filters = new DashboardControlRow;
        testAvailability_ = new DashboardComboBox;
        testAvailability_->setObjectName("testingAvailabilityFilter");
        testAvailability_->setAccessibleName(copy_("Execution availability", "Khả năng thực thi"));
        testCategory_ = new DashboardComboBox;
        testCategory_->setObjectName("testingCategoryFilter");
        testCategory_->setAccessibleName(copy_("Check category", "Loại phép kiểm"));
        testIntegration_ = new DashboardComboBox;
        testIntegration_->setObjectName("testingIntegrationFilter");
        testIntegration_->setAccessibleName(copy_("Integration type", "Kiểu tích hợp"));
        filters->addWidget(testCategory_, 1);
        filters->addWidget(testAvailability_, 1);
        filters->addWidget(testIntegration_, 1);
        left->addLayout(filters);
        explorerStack_ = new QStackedWidget;
        explorer_ = new QListWidget;
        explorer_->setObjectName("testingCheckList");
        explorer_->setAccessibleName(copy_("Test Explorer", "Danh sách phép kiểm"));
        explorer_->setAlternatingRowColors(true);
        explorer_->setSelectionMode(QAbstractItemView::SingleSelection);
        explorer_->setResizeMode(QListView::Adjust);
        explorer_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        explorer_->setItemDelegate(new TestingCheckRow(explorer_));
        explorerStack_->addWidget(explorer_);
        explorerEmpty_ = testingEmptyState(explorerStack_, explorerEmptyTitle_, explorerEmptyText_, "testingExplorerEmpty");
        left->addWidget(explorerStack_, 1);
        explorerStatus_ = new DashboardStatus("testingExplorerStatus");
        explorerStatus_->attachPlaceholder(explorer_->viewport());
        left->addWidget(explorerStatus_);
        testingSplit_->addWidget(explorerPanel);

        auto *rightPanel = new QFrame;
        rightPanel->setObjectName("panel");
        auto *right = new QVBoxLayout(rightPanel);
        testTitle_ = caption({}, "panelTitle");
        testTitle_->setObjectName("panelTitle");
        right->addWidget(verificationHeading(testTitle_, QStyle::SP_FileIcon));
        auto *badges = new DashboardControlRow;
        testAvailabilityBadge_ = new TestingBadge("testingExecutionBadge");
        testResultBadge_ = new TestingBadge("testingResultBadge");
        badges->addWidget(testAvailabilityBadge_);
        badges->addWidget(testResultBadge_);
        badges->addStretch();
        right->addLayout(badges);
        testDetailTabs_ = new QTabWidget;
        testDetailTabs_->setObjectName("testingDetailTabs");
        auto *overview = planningScroll(testDetailTabs_, "testingOverview");
        auto *overviewLayout = static_cast<QVBoxLayout *>(overview->widget()->layout());
        testPrerequisites_ = caption({});
        testPrerequisites_->setObjectName("testingRequirements");
        testWarning_ = new TestingWarning;
        testWarning_->setObjectName("testingBlocker");
        auto *warning = new QVBoxLayout(testWarning_);
        warning->addWidget(verificationHeading(caption(copy_("Execution blocked", "Không thể thực thi"), "panelTitle"), QStyle::SP_MessageBoxWarning));
        testBlocker_ = caption({});
        testBlocker_->setObjectName("testingBlockerReason");
        warning->addWidget(testBlocker_);
        testBlockerHelp_ = caption({});
        warning->addWidget(testBlockerHelp_);
        overviewLayout->addWidget(testWarning_);
        overviewLayout->addWidget(testPrerequisites_);
        testReason_ = caption({});
        testReason_->setObjectName("testingReason");
        overviewLayout->addWidget(testReason_);
        testNextStep_ = caption({});
        testNextStep_->setObjectName("testingNextStep");
        overviewLayout->addWidget(testNextStep_);
        overviewLayout->addStretch();
        testDetailTabs_->addTab(overview, dashboardFeatureIcon(QStyle::SP_MessageBoxInformation, this),
                          copy_("Overview", "Tổng quan"));
        auto *result = planningScroll(testDetailTabs_, "testingResults");
        auto *resultLayout = static_cast<QVBoxLayout *>(result->widget()->layout());
        resultState_ = caption({}, "panelTitle");
        resultLayout->addWidget(verificationHeading(resultState_, QStyle::SP_DialogApplyButton));
        auto *metrics = new DashboardControlRow;
        const QStringList labels{copy_("Total", "Tổng cộng"), copy_("Passed", "Đạt"),
                                 copy_("Failed", "Lỗi"), copy_("Skipped", "Bỏ qua")};
        for (int index = 0; index < labels.size(); ++index) {
            auto *panel = new QFrame;
            panel->setObjectName("panel");
            auto *metric = new QVBoxLayout(panel);
            metric->addWidget(caption(labels.at(index)));
            resultCounts_[index] = caption({}, "metric");
            resultCounts_[index]->setAccessibleName(labels.at(index));
            metric->addWidget(resultCounts_[index]);
            metrics->addWidget(panel, 1);
        }
        resultLayout->addLayout(metrics);
        resultBar_ = new TestingOutcomeBar;
        resultBar_->setObjectName("testingOutcomeBar");
        resultLayout->addWidget(resultBar_);
        resultLegend_ = caption({});
        resultLayout->addWidget(resultLegend_);
        resultTelemetry_ = new QVBoxLayout;
        resultLayout->addLayout(resultTelemetry_);
        resultLayout->addWidget(summary_);
        resultReport_ = button(resultLayout, copy_("Go to saved report", "Đến báo cáo đã lưu"), "testingFindReport");
        resultReport_->setProperty("textAction", true);
        resultLayout->setAlignment(resultReport_, Qt::AlignLeft);
        resultLayout->addStretch();
        testDetailTabs_->addTab(result, dashboardFeatureIcon(QStyle::SP_DialogApplyButton, this),
                          copy_("Results", "Kết quả"));
        auto *diagnostics = new QWidget;
        auto *diagnosticsLayout = new QVBoxLayout(diagnostics);
        diagnosticsLayout->addLayout(samples_);
        buildTestingLogs(diagnosticsLayout);
        output_->setPlaceholderText(copy_("Command preview, diagnostics and recorded logs appear here.",
                                         "Bản xem trước lệnh, chẩn đoán và log đã ghi sẽ hiển thị ở đây."));
        testDetailTabs_->addTab(diagnostics, dashboardFeatureIcon(QStyle::SP_FileDialogDetailedView, this),
                          copy_("Diagnostics", "Chẩn đoán"));
        right->addWidget(testDetailTabs_, 1);
        right->addWidget(status_);
        right->addWidget(recovery_, 0, Qt::AlignLeft);
        right->addLayout(commands);
        testingSplit_->addWidget(rightPanel);
        testingSplit_->setStretchFactor(1, 1);
        testingSplit_->setSizes({320, 620});
        layout->addWidget(testingSplit_);

        updateTestingFilters();
        updateExplorer();
        connect(testSearch_, &QLineEdit::textChanged, this, [this] { updateExplorer(); });
        for (auto *filter : {testAvailability_, testCategory_, testIntegration_})
            connect(filter, &QComboBox::currentIndexChanged, this, [this] { updateExplorer(); });
        connect(explorer_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
            if (!item || busy_ || running_) return;
            focusedCheck_.clear();
            selectTestingCheck(item->data(Qt::UserRole).toString());
        });
        connect(resultReport_, &QPushButton::clicked, this, [this] {
            const auto id = testResults_.value(selectedCheck_).runId;
            if (id.isEmpty() || historyBusy_) return;
            const QSignalBlocker searchBlock(historySearch_);
            const QSignalBlocker filterBlock(reportStatusFilter_);
            selectedHistoryRun_ = id;
            historySearch_->clear();
            reportStatusFilter_->setCurrentIndex(0);
            tabs_->setCurrentIndex(1);
            if (!historyBusy_) historyAction("History");
        });
    }

    void updateTestingFilters()
    {
        const auto fill = [](QComboBox *filter, const Fields &options) {
            const QSignalBlocker block(filter);
            const auto previous = filter->currentData();
            filter->clear();
            for (const auto &[key, label] : options) filter->addItem(label, key);
            filter->setCurrentIndex(qMax(0, filter->findData(previous)));
        };
        fill(testCategory_, {{"", copy_("All categories", "Mọi loại")},
                             {"test", copy_("Tests", "Kiểm thử")}, {"analysis", copy_("Analysis", "Phân tích")}});
        fill(testAvailability_, {{"", copy_("All availability", "Mọi khả năng")},
                                 {"AVAILABLE", availabilityLabel("AVAILABLE")}, {"BLOCKED", availabilityLabel("BLOCKED")},
                                 {"NOT_RUN", availabilityLabel("NOT_RUN")}});
        fill(testIntegration_, {{"", copy_("All integrations", "Mọi kiểu tích hợp")},
                               {"native", integrationLabel("native")}, {"fixture-only", integrationLabel("fixture-only")},
                               {"separate", integrationLabel("separate")}});
        if (reportStatusFilter_) {
            fill(reportStatusFilter_, {{"", copy_("All results", "Mọi kết quả")}, {"PASS", "PASS"}, {"FAIL", "FAIL"},
                                       {"BLOCKED", testStatus("BLOCKED")}, {"NOT_RUN", testStatus("NOT_RUN")},
                                       {"CANCELLED", testStatus("CANCELLED")}, {"RUNNING", testStatus("RUNNING")},
                                       {"ERROR", testStatus("ERROR")}});
        }
    }

    QString testAvailability(const QJsonObject &check) const
    {
        if (check.value("availability") == "AVAILABLE" && check.value("integration") == "fixture") return "NOT_RUN";
        return check.value("availability").toString();
    }

    void selectTestingCheck(const QString &id)
    {
        if (id == selectedCheck_) return;
        selectedCheck_ = id;
        const QSignalBlocker block(capabilities_);
        capabilities_->setCurrentIndex(capabilities_->findData(id));
        testDetailTabs_->setCurrentIndex(0);
        invalidate();
    }

    void updateExplorer()
    {
        const QSignalBlocker block(explorer_);
        const auto filter = testSearch_->text().trimmed();
        const auto availability = testAvailability_->currentData().toString();
        const auto category = testCategory_->currentData().toString();
        const auto integrationFilter = testIntegration_->currentData().toString();
        const int scroll = explorer_->verticalScrollBar()->value();
        const bool keepActive = running_ || (busy_ && !discoveryBusy_);
        bool pinned = false;
        QListWidgetItem *selected = nullptr;
        explorer_->clear();
        for (const auto &entry : testingCapabilities_) {
            const auto check = entry.toObject();
            const auto id = check.value("id").toString();
            const auto title = check.value("label").toString(id);
            const auto state = testAvailability(check);
            const auto kind = testKind(check);
            const auto integration = integrationKey(check);
            const auto mode = integrationLabel(integration);
            const bool matches = (availability.isEmpty() || state == availability)
                && (category.isEmpty() || (category == "test") == isTest(check))
                && (integrationFilter.isEmpty() || integrationFilter == integration)
                && (title + ' ' + id + ' ' + kind + ' ' + mode).contains(filter, Qt::CaseInsensitive);
            if (!matches && !(id == selectedCheck_ && (keepActive || id == focusedCheck_))) continue;
            pinned |= !matches;
            const auto outcome = running_ && id == selectedCheck_ ? activeTestState_ : testResults_.value(id).verdict;
            QStringList details{mode, kind};
            details.removeAll(QString{});
            const auto description = details.join("  ·  ");
            auto *item = new QListWidgetItem(title, explorer_);
            item->setData(Qt::UserRole, id);
            const QString marker = integration == "native" ? "● " : integration == "fixture-only" ? "◆ " : QString{};
            item->setData(TestingCheckRow::Description, marker + description);
            item->setData(TestingCheckRow::Availability, state == "NOT_RUN" && !mode.isEmpty() && integration != "native"
                ? QString{} : availabilityLabel(state));
            item->setData(TestingCheckRow::AvailabilityCode, state);
            item->setData(TestingCheckRow::Result, outcome.isEmpty() ? QString{} : resultLabel(outcome));
            item->setData(TestingCheckRow::ResultCode, outcome);
            const auto status = copy_("Execution %1 · Result %2", "Thực thi %1 · Kết quả %2")
                .arg(availabilityLabel(state), resultLabel(outcome));
            item->setData(Qt::AccessibleTextRole, QStringList{title, description, status}.join(" · "));
            item->setToolTip(QStringList{title, description, status, check.value("reason").toString()}.join('\n'));
            if (id == selectedCheck_) selected = item;
        }
        if (!selected && !busy_ && !running_) {
            selected = explorer_->item(0);
            selectTestingCheck(selected ? selected->data(Qt::UserRole).toString() : QString{});
        }
        explorer_->setCurrentItem(selected);
        explorer_->verticalScrollBar()->setValue(scroll);
        explorerStack_->setCurrentWidget(explorer_->count() || discoveryBusy_ ? static_cast<QWidget *>(explorer_) : explorerEmpty_);
        const bool hasFilters = !filter.isEmpty() || !availability.isEmpty() || !category.isEmpty() || !integrationFilter.isEmpty();
        if (explorer_->count() == 0) {
            explorerEmptyTitle_->setText(!discoveryError_.isEmpty() && testingCapabilities_.isEmpty()
                ? copy_("Unable to discover checks", "Không thể dò phép kiểm")
                : hasFilters ? copy_("No matching checks", "Không có phép kiểm phù hợp")
                : discoveryObserved_ ? copy_("No checks available", "Không có phép kiểm khả dụng")
                : copy_("Explore available checks", "Khám phá phép kiểm khả dụng"));
            explorerEmptyText_->setText(!discoveryError_.isEmpty() && testingCapabilities_.isEmpty()
                ? copy_("Review the error below and use Find checks to retry.", "Xem lỗi bên dưới rồi chọn Tìm phép kiểm để thử lại.")
                : hasFilters ? copy_("Change the search or filters to see more checks.", "Đổi từ khóa hoặc bộ lọc để xem thêm phép kiểm.")
                : copy_("Use Find checks to inspect the selected repository and revision.", "Chọn Tìm phép kiểm để kiểm tra kho mã và commit đã chọn."));
        }
        if (discoveryBusy_) {
            explorerStatus_->setStatus(testingCapabilities_.isEmpty() ? State::Loading : State::Refreshing,
                copy_("Discovering checks…", "Đang dò phép kiểm…"), testingCapabilities_.isEmpty());
        } else if (!discoveryError_.isEmpty()) {
            explorerStatus_->setStatus(testingCapabilities_.isEmpty() ? State::Error : State::Stale, discoveryError_);
        } else if (explorer_->count() == 0) {
            explorerStatus_->setStatus(State::Empty, {});
        } else {
            explorerStatus_->setStatus(State::Success, pinned
                ? copy_("Current operation kept visible outside filters.", "Giữ thao tác đang xử lý trong danh sách dù ngoài bộ lọc.")
                : copy_("%1 checks shown", "Hiển thị %1 phép kiểm").arg(explorer_->count()));
        }
    }

    QJsonObject selectedTest() const
    {
        for (const auto &entry : testingCapabilities_) {
            const auto check = entry.toObject();
            if (check.value("id") == selectedCheck_) return check;
        }
        return {};
    }

    void updateTestingContext()
    {
        const auto repo = target();
        const auto commit = repo.revision;
        const auto profile = productProfile_->text().trimmed();
        const auto name = QFileInfo(repo.repository).fileName();
        repositoryName_->setText(name.isEmpty() ? copy_("Select a repository", "Chọn kho mã") : name);
        repositoryName_->setToolTip(repo.repository);
        context_->setText(copy_("Commit %1 · Product profile %2", "Commit %1 · Hồ sơ sản phẩm %2")
            .arg(commit.isEmpty() ? QStringLiteral("—") : commit.left(12), profile.isEmpty()
                ? copy_("not configured", "chưa cấu hình") : QFileInfo(profile).fileName()));
        context_->setToolTip(QStringList{repo.repository, commit, profile}.join(QChar(10)));
        if (discoveryBusy_) readinessBadge_->setBadge(copy_("Discovering checks…", "Đang dò phép kiểm…"), "RUNNING");
        else if (!discoveryError_.isEmpty())
            readinessBadge_->setBadge(copy_("Discovery unavailable", "Không thể dò phép kiểm"), "ERROR");
        else if (capabilities_->count())
            readinessBadge_->setBadge(copy_("%1 available", "%1 khả dụng").arg(capabilities_->count()), "AVAILABLE");
        else if (discoveryObserved_)
            readinessBadge_->setBadge(copy_("No runnable checks", "Không có phép kiểm chạy được"), "BLOCKED");
        else readinessBadge_->setBadge(copy_("Readiness unchecked", "Chưa xác minh khả năng chạy"), {});
    }

    void showTestingOverview()
    {
        const auto check = selectedTest();
        testTitle_->setText(check.value("label").toString(selectedCheck_.isEmpty()
            ? copy_("Test Details", "Chi tiết phép kiểm") : selectedCheck_));
        const auto state = testAvailability(check);
        const auto outcome = running_ ? activeTestState_ : testResults_.value(selectedCheck_).verdict;
        testAvailabilityBadge_->setBadge(check.isEmpty() ? QString{} :
            copy_("Execution · %1", "Thực thi · %1").arg(availabilityLabel(state)), state);
        testResultBadge_->setBadge(check.isEmpty() ? QString{} :
            copy_("Result · %1", "Kết quả · %1").arg(resultLabel(outcome)), outcome);
        QStringList requirements;
        for (const auto &entry : check.value("prerequisites").toArray())
            if (entry.isString()) requirements << "• " + entry.toString();
        testPrerequisites_->setText(requirements.isEmpty() ? QString{} :
            copy_("Requirements", "Điều kiện thực thi") + "\n\n" + requirements.join("\n"));
        testPrerequisites_->setVisible(!requirements.isEmpty());
        const auto reason = check.value("reason").toString();
        const bool blocked = state == "BLOCKED" || outcome == "BLOCKED" || !previewBlocker_.isEmpty();
        const auto blockedReason = !previewBlocker_.isEmpty() ? previewBlocker_
            : outcome == "BLOCKED" ? testResults_.value(selectedCheck_).message : reason;
        testWarning_->setVisible(blocked);
        testBlocker_->setText(blockedReason.isEmpty()
            ? copy_("Verification reported a blocker without details.", "Verification báo bị chặn và chưa có chi tiết.")
            : blockedReason);
        testBlockerHelp_->setText(outcome == "BLOCKED"
            ? copy_("Open Diagnostics to review execution evidence, then address the blocker and preview again.",
                    "Mở Chẩn đoán để xem bằng chứng, sau đó xử lý nguyên nhân và xem trước lại.")
            : copy_("Review this check’s requirements. If needed, open Configuration to check the repository, commit, compiler or Product profile.",
                    "Xem điều kiện của phép kiểm. Nếu cần, mở Cấu hình để kiểm tra kho mã, commit, trình biên dịch hoặc hồ sơ sản phẩm."));
        testReason_->setText(blocked ? QString{} : reason);
        testReason_->setVisible(!testReason_->text().isEmpty());
        QString next;
        if (check.isEmpty()) {
            next = copy_("Select a check in Test Explorer.", "Chọn một mục trong danh sách phép kiểm.");
        } else if (outcome == "FAIL" || outcome == "ERROR" || outcome == "BLOCKED") {
            next = copy_("Review Results and Diagnostics before preparing another run.",
                         "Xem Kết quả và Chẩn đoán trước khi chuẩn bị lượt chạy khác.");
        } else if (state == "AVAILABLE") {
            next = copy_("Preview the exact command before authorizing a run.",
                         "Xem đúng lệnh sẽ chạy trước khi cấp quyền.");
        } else {
            next = copy_("Review the adapter requirements or choose a compatible repository, revision or product profile.",
                         "Xem điều kiện của adapter hoặc chọn kho mã, commit hay hồ sơ sản phẩm tương thích.");
        }
        testNextStep_->setText(next);
        testNextStep_->setVisible(!blocked);
    }

    void setOperationStatus(State state, const QString &message)
    {
        if (benchmark_) status_->setText(message);
        else static_cast<DashboardStatus *>(status_)->setStatus(state, message);
    }

    void buildTestingSession(DashboardTabWidget *tabs)
    {
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        auto *actions = new DashboardControlRow;
        auto *taskChoices = editableChoices("testingSessionTaskId");
        auto *task = taskChoices->lineEdit();
        const auto loadTasks = [this, taskChoices] {
            Fields choices;
            for (const auto &id : recentChoices("sessionTaskIds")) choices.append({id, id});
            setChoices(taskChoices, choices);
        };
        loadTasks();
        connect(task, &QLineEdit::editingFinished, this, [this, task, loadTasks] {
            rememberChoice("sessionTaskIds", task->text().trimmed());
            loadTasks();
        });
        task->setPlaceholderText(copy_("Task ID for this session", "Task ID của phiên này"));
        task->setAccessibleName(task->placeholderText());
        task->setMaxLength(120);
        actions->addWidget(taskChoices, 1);
        auto *open = button(actions, copy_("Open event log", "Mở log sự kiện"), "testingOpenEvents", true);
        auto *copyEvents = button(actions, copy_("Copy recent events", "Sao chép sự kiện gần đây"), "testingCopyEvents");
        copyEvents->setEnabled(false);
        layout->addLayout(actions);
        auto *status = caption(copy_("Open a runner's events.jsonl file.", "Mở file events.jsonl do runner xuất ra."), "notice");
        layout->addWidget(status);
        auto *table = new QTableWidget(0, 4);
        table->setHorizontalHeaderLabels({copy_("Event", "Sự kiện"), copy_("Details", "Chi tiết"),
                                          copy_("Status", "Trạng thái"), copy_("Time (local)", "Giờ máy")});
        table->setAccessibleName(copy_("AI session events", "Sự kiện phiên AI"));
        table->setAlternatingRowColors(true);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        enableDashboardTableRowHover(table);
        table->verticalHeader()->hide();
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        layout->addWidget(table, 3);
        auto *eventResult = textArea(true, "testingEventResult");
        eventResult->setAccessibleName(copy_("MCP result", "Kết quả MCP"));
        eventResult->setPlaceholderText(copy_("Select an MCP call to see its result.",
                                             "Chọn một lượt gọi MCP để xem kết quả."));
        layout->addWidget(eventResult, 2);
        tabs->addNavigationTab(page, copy_("AI session", "Phiên AI"), DashboardGlyph::Pulse);

        connect(table, &QTableWidget::currentCellChanged, eventResult, [this, table, eventResult](int row) {
            const auto *cell = row >= 0 ? table->item(row, 0) : nullptr;
            const auto result = cell ? cell->data(Qt::UserRole).toString() : QString{};
            eventResult->setPlainText(result);
            eventResult->setPlaceholderText(row < 0
                ? copy_("Select an MCP call to see its result.", "Chọn một lượt gọi MCP để xem kết quả.")
                : copy_("This event has no MCP result.", "Sự kiện này không có kết quả MCP."));
        });

        const auto readLog = [this, status, table, copyEvents](const QString &fileName, bool keepSelection) {
            const int selectedRow = keepSelection ? table->currentRow() : 0;
            const int scrollPosition = keepSelection ? table->verticalScrollBar()->value() : 0;
            constexpr qint64 maxBytes = 4 * 1024 * 1024;
            QFile file(fileName);
            QByteArray data;
            if (QFileInfo(fileName).isFile() && file.size() <= maxBytes && file.open(QIODevice::ReadOnly))
                data = file.read(maxBytes + 1);
            if (!file.isOpen() || file.error() != QFileDevice::NoError || data.size() > maxBytes) {
                table->setRowCount(0);
                copyEvents->setEnabled(false);
                status->setText(copy_("Could not open the selected log. Maximum size: 4 MiB.",
                                      "Không mở được log đã chọn. Giới hạn 4 MiB."));
                return;
            }

            QList<QStringList> rows;
            int invalid = 0;
            const auto lines = data.split('\n');
            for (qsizetype i = 0; i < lines.size(); ++i) {
                const auto &line = lines.at(i);
                if (line.trimmed().isEmpty()) continue;
                const auto document = QJsonDocument::fromJson(line);
                if (!document.isObject()) {
                    if (i + 1 < lines.size()) ++invalid;
                    continue;
                }
                const auto event = document.object();
                if (event.value("type") != "item.completed") continue;
                const auto item = event.value("item").toObject();
                const auto kind = item.value("type").toString();
                const auto state = item.value("status").toString().simplified().left(32);
                const auto timestamp = event.value("timestamp").toString(item.value("timestamp").toString());
                const auto instant = QDateTime::fromString(timestamp, Qt::ISODateWithMs);
                const auto clock = instant.isValid()
                    ? instant.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz") : QString{};
                if (kind == "mcp_tool_call") {
                    const auto server = item.value("server").toString().simplified().left(100);
                    const auto tool = item.value("tool").toString().simplified().left(100);
                    const auto payload = item.value("result");
                    QString result;
                    if (payload.isObject()) result = pretty(payload.toObject()).trimmed();
                    else if (payload.isArray())
                        result = QString::fromUtf8(QJsonDocument(payload.toArray()).toJson(QJsonDocument::Indented)).trimmed();
                    else if (!payload.isNull() && !payload.isUndefined()) result = payload.toVariant().toString();
                    rows.append({copy_("MCP tool", "Công cụ MCP"), server.isEmpty() ? tool : server + "/" + tool,
                                 state, clock, result});
                } else if (kind == "command_execution") {
                    const auto code = item.value("exit_code");
                    const auto detail = code.isDouble()
                        ? copy_("Exit code %1", "Mã thoát %1").arg(code.toInt()) : QString{};
                    rows.append({copy_("Command", "Lệnh"), detail, state, clock});
                } else if (kind == "file_change") {
                    const auto count = item.value("changes").toArray().size();
                    rows.append({copy_("File change", "Thay đổi file"),
                                 copy_("%1 file changes", "%1 thay đổi file").arg(count), state, clock});
                }
            }

            const auto shown = qMin<qsizetype>(rows.size(), 1000);
            table->setRowCount(0);
            table->setRowCount(static_cast<int>(shown));
            for (int row = 0; row < table->rowCount(); ++row) {
                const auto &values = rows.at(rows.size() - shown + row);
                for (int column = 0; column < table->columnCount(); ++column)
                    table->setItem(row, column, new QTableWidgetItem(values.at(column)));
                table->item(row, 0)->setData(Qt::UserRole, values.value(4));
            }
            if (shown > 0) {
                table->setCurrentCell(qBound(0, selectedRow, table->rowCount() - 1), 0);
                if (keepSelection) table->verticalScrollBar()->setValue(scrollPosition);
            }
            copyEvents->setEnabled(shown > 0);
            status->setText(copy_("Live · %1 · Showing %2 of %3 events · %4 malformed lines",
                                  "Trực tiếp · %1 · Hiện %2/%3 sự kiện · %4 dòng lỗi")
                                .arg(QFileInfo(fileName).fileName()).arg(shown).arg(rows.size()).arg(invalid));
        };

        struct LogWatch {
            QString path;
            qint64 size = -1;
            QDateTime modified;
        };
        const auto watched = std::make_shared<LogWatch>();
        auto *clock = new QTimer(page);
        clock->setObjectName("testingLiveLogClock");
        clock->setInterval(1000);
        connect(clock, &QTimer::timeout, page, [page, watched, readLog] {
            if (!page->isVisible()) return;
            const QFileInfo file(watched->path);
            const qint64 size = file.isFile() ? file.size() : -1;
            const auto modified = file.lastModified();
            if (size == watched->size && modified == watched->modified) return;
            watched->size = size;
            watched->modified = modified;
            readLog(watched->path, true);
        });
        connect(open, &QPushButton::clicked, page, [this, page, watched, clock, readLog] {
            const auto path = QFileDialog::getOpenFileName(page, copy_("Open event log", "Mở log sự kiện"),
                                                           {}, "JSON Lines (*.jsonl)");
            if (path.isEmpty()) return;
            const QFileInfo file(path);
            *watched = {path, file.isFile() ? file.size() : -1, file.lastModified()};
            readLog(path, false);
            clock->start();
        });

        connect(copyEvents, &QPushButton::clicked, this, [this, task, table] {
            QStringList lines{copy_("Recent AI session events", "Sự kiện gần đây của phiên AI")};
            const auto id = task->text().trimmed();
            if (!id.isEmpty()) lines << ("Task ID: " + id);
            for (int row = qMax(0, table->rowCount() - 12); row < table->rowCount(); ++row) {
                QStringList fields;
                for (int column = 0; column < table->columnCount(); ++column) {
                    const auto value = table->item(row, column)->text();
                    if (!value.isEmpty()) fields << value;
                }
                lines << ("- " + fields.join(" · "));
                const auto result = table->item(row, 0)->data(Qt::UserRole).toString();
                if (!result.isEmpty()) {
                    constexpr int copyLimit = 2048;
                    auto excerpt = result.left(copyLimit);
                    if (result.size() > copyLimit)
                        excerpt += copy_("\n[Result truncated]", "\n[Kết quả đã rút gọn]");
                    lines << ("  " + copy_("MCP result", "Kết quả MCP") + "\n    "
                              + excerpt.replace('\n', "\n    "));
                }
            }
            QApplication::clipboard()->setText(lines.join('\n'));
        });
    }

    void buildTestingReports(QVBoxLayout *layout, DashboardControlRow *actions)
    {
        reportStatusFilter_ = new DashboardComboBox;
        reportStatusFilter_->setObjectName("testingReportStatusFilter");
        reportStatusFilter_->setAccessibleName(copy_("Report result", "Kết quả báo cáo"));
        historySearch_->setAccessibleName(copy_("Search test reports", "Tìm báo cáo kiểm thử"));
        historySearch_->setPlaceholderText(copy_("Search check, commit or run ID…", "Tìm theo phép kiểm, commit hoặc mã lượt chạy…"));
        auto *filters = new DashboardControlRow;
        filters->addWidget(historySearch_, 1);
        filters->addWidget(reportStatusFilter_);
        clearReportFilters_ = button(filters, copy_("Clear filters", "Xóa bộ lọc"), "testingClearReportFilters");
        layout->addLayout(filters);
        auto *columns = new QPushButton(copy_("Column widths", "Độ rộng cột"));
        columns->setObjectName("testingReportColumns");
        actions->insertWidget(1, columns);
        actions->addStretch();
        layout->addLayout(actions);
        layout->addWidget(historyStatus_);
        reportsTable_ = new QTableWidget(0, 6);
        reportsTable_->setObjectName("testingReportsTable");
        reportsTable_->setAccessibleName(copy_("Test reports", "Báo cáo kiểm thử"));
        reportsTable_->verticalHeader()->hide();
        reportsTable_->horizontalHeader()->setSectionsMovable(true);
        reportsTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        reportsTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
        enableDashboardTableRowHover(reportsTable_);
        reportsTable_->setSelectionMode(QAbstractItemView::SingleSelection);
        reportsTable_->setAlternatingRowColors(true);
        reportsTable_->setWordWrap(false);
        reportsTable_->setSortingEnabled(true);
        reportsTable_->sortItems(4, Qt::DescendingOrder);
        updateReportHeaders();
        auto *sizing = new DashboardColumns(reportsTable_, preferences_, "workspace/columns/testingReports", {180, 105, 110, 125, 168, 105});
        connect(columns, &QPushButton::clicked, this, [columns, sizing] {
            QMenu menu(columns);
            sizing->addSizingActions(menu);
            menu.exec(columns->mapToGlobal(QPoint(0, columns->height())));
        });
        reportsStack_ = new QStackedWidget;
        reportSplit_ = new DashboardSplitter(Qt::Vertical);
        reportSplit_->setChildrenCollapsible(false);
        reportSplit_->addWidget(reportsTable_);
        reportsStack_->addWidget(reportSplit_);
        reportsEmpty_ = testingEmptyState(reportsStack_, reportsEmptyTitle_, reportsEmptyText_, "testingReportsEmpty");
        layout->addWidget(reportsStack_, 1);
        historyStatus_->attachPlaceholder(reportsTable_->viewport());
        reportDetails_ = new QFrame;
        reportDetails_->setObjectName("panel");
        auto *details = new QVBoxLayout(reportDetails_);
        auto *detailHeader = new DashboardControlRow;
        detailHeader->addWidget(verificationHeading(caption(copy_("Report details", "Chi tiết báo cáo"), "panelTitle"), QStyle::SP_FileDialogDetailedView), 1);
        auto *close = button(detailHeader, copy_("Close", "Đóng"), "testingCloseReport");
        connect(close, &QPushButton::clicked, reportDetails_, &QWidget::hide);
        details->addLayout(detailHeader);
        details->addLayout(historySamples_);
        details->addWidget(historyOutput_, 1);
        reportSplit_->addWidget(reportDetails_);
        reportDetails_->hide();
        updateTestingFilters();
        updateTestingHistoryStatus();
        connect(clearReportFilters_, &QPushButton::clicked, this, [this] {
            const QSignalBlocker searchBlock(historySearch_);
            const QSignalBlocker filterBlock(reportStatusFilter_);
            historySearch_->clear();
            reportStatusFilter_->setCurrentIndex(0);
            updateHistoryRuns();
        });
        connect(reportStatusFilter_, &QComboBox::currentIndexChanged, this, [this] { updateHistoryRuns(); });
        connect(reportsTable_, &QTableWidget::currentItemChanged, this, [this](QTableWidgetItem *item) {
            if (historyBusy_ && !readingHistoryList_) return;
            historyRun_->setCurrentIndex(item ? historyRun_->findData(item->data(Qt::UserRole)) : -1);
        });
        connect(reportsTable_, &QTableWidget::cellDoubleClicked, this, [this] {
            if (historyOpen_->isEnabled()) historyAction("Status");
        });
        connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) {
            if (index == 1 && !historyObserved_ && !historyBusy_) historyAction("History");
        });
    }

    void updateReportHeaders()
    {
        reportsTable_->setHorizontalHeaderLabels({copy_("Check", "Phép kiểm"), copy_("Result", "Kết quả"),
            copy_("Commit", "Commit"), copy_("Duration (ms)", "Thời lượng (ms)"),
            copy_("Finished (UTC)", "Kết thúc (UTC)"), copy_("Run ID", "Mã lượt chạy")});
    }

    QString reportStatus(const QJsonObject &run) const
    {
        const auto state = run.value("state").toString();
        if (state.compare("Running", Qt::CaseInsensitive) == 0) return "RUNNING";
        if (state.compare("Error", Qt::CaseInsensitive) == 0) return "ERROR";
        return run.value("status").toString();
    }

    void selectReportRow()
    {
        const auto id = historyRun_->currentData().toString();
        const QSignalBlocker block(reportsTable_);
        for (int row = 0; row < reportsTable_->rowCount(); ++row) {
            if (reportsTable_->item(row, 0)->data(Qt::UserRole) != id) continue;
            reportsTable_->setCurrentCell(row, 0);
            return;
        }
        reportsTable_->setCurrentCell(-1, -1);
        reportsTable_->clearSelection();
    }

    void updateTestingReportRows()
    {
        const QSignalBlocker block(reportsTable_);
        reportsTable_->setSortingEnabled(false);
        reportsTable_->setRowCount(0);
        for (const auto &run : history_) {
            const auto id = run.value("runId").toString();
            if (historyRun_->findData(id) < 0) continue;
            const auto revision = run.value("revision").toString();
            auto duration = run.value("durationMs");
            const auto last = testResults_.constFind(run.value("checkId").toString());
            if (!duration.isDouble() && last != testResults_.cend() && last->runId == id)
                duration = last->result.value("durationMs");
            const auto finished = run.value("completedAt").toString();
            const QList<QVariant> values{run.value("checkId").toString(), testStatus(reportStatus(run)), revision.left(12),
                duration.isDouble() ? QVariant(duration.toDouble()) : QVariant("—"),
                finished.isEmpty() ? QStringLiteral("—") : finished, id.left(12)};
            const int row = reportsTable_->rowCount();
            reportsTable_->insertRow(row);
            for (int column = 0; column < values.size(); ++column) {
                auto *item = new QTableWidgetItem;
                item->setData(Qt::DisplayRole, values.at(column));
                item->setData(Qt::UserRole, id);
                item->setToolTip(column == 2 ? revision : column == 5 ? id : values.at(column).toString());
                reportsTable_->setItem(row, column, item);
            }
        }
        reportsTable_->setSortingEnabled(true);
        selectReportRow();
        if (!historyBusy_) updateTestingHistoryStatus();
        else if (readingHistoryList_) updateTestingReportsView();
    }

    void updateTestingReportsView()
    {
        const bool filtered = !historySearch_->text().trimmed().isEmpty() || !reportStatusFilter_->currentData().toString().isEmpty();
        const bool loading = historyBusy_ && readingHistoryList_ && historyError_.isEmpty();
        reportsStack_->setCurrentWidget(reportsTable_->rowCount() || (loading && history_.isEmpty())
            ? static_cast<QWidget *>(reportSplit_) : reportsEmpty_);
        if (!historyError_.isEmpty() && history_.isEmpty()) {
            reportsEmptyTitle_->setText(copy_("Unable to load reports", "Không thể tải báo cáo"));
            reportsEmptyText_->setText(copy_("Review the error above and refresh to retry.", "Xem lỗi ở trên rồi làm mới để thử lại."));
        } else if (filtered) {
            reportsEmptyTitle_->setText(copy_("No matching reports", "Không có báo cáo phù hợp"));
            reportsEmptyText_->setText(copy_("Clear or change the filters to see more reports.",
                                            "Xóa hoặc đổi bộ lọc để xem thêm báo cáo."));
        } else {
            reportsEmptyTitle_->setText(copy_("No saved test reports", "Chưa có báo cáo kiểm thử"));
            reportsEmptyText_->setText(copy_("Saved reports appear after a check records evidence for this repository.",
                                            "Báo cáo xuất hiện sau khi một phép kiểm ghi bằng chứng cho kho mã này."));
        }
    }

    void updateTestingHistoryStatus()
    {
        updateTestingReportsView();
        if (!historyError_.isEmpty()) {
            historyStatus_->setStatus(history_.isEmpty() ? State::Error : State::Stale, historyError_);
        } else if (reportsTable_->rowCount()) {
            const auto count = copy_("%1 runs shown", "Hiển thị %1 lượt chạy").arg(reportsTable_->rowCount());
            historyStatus_->setStatus(State::Success, historyRun_->currentIndex() < 0
                ? count + " · " + copy_("Select a report to inspect or export.", "Chọn báo cáo để xem hoặc xuất.") : count);
        } else {
            historyStatus_->setStatus(State::Empty, {});
        }
    }

    void showTestingReport(const QJsonObject &result)
    {
        const auto id = historyRun_->currentData().toString();
        const auto duration = result.value("durationMs");
        if (!id.isEmpty() && result.value("runId") == id && duration.isDouble()) {
            for (auto &run : history_)
                if (run.value("runId") == id) run.insert("durationMs", duration);
            for (int row = 0; row < reportsTable_->rowCount(); ++row) {
                auto *item = reportsTable_->item(row, 3);
                if (item->data(Qt::UserRole) != id) continue;
                item->setData(Qt::DisplayRole, duration.toDouble());
                item->setToolTip(QLocale().toString(duration.toDouble()) + " ms");
                break;
            }
        }
        const bool opening = reportDetails_->isHidden();
        reportDetails_->show();
        if (opening) {
            const int height = reportSplit_->height();
            reportSplit_->setSizes({height / 2, height - height / 2});
        }
    }

    void buildTestingLogs(QVBoxLayout *layout)
    {
        auto *toolbar = new DashboardControlRow;
        logMode_ = new DashboardComboBox;
        logMode_->setObjectName("testingLogMode");
        logMode_->setAccessibleName(copy_("Diagnostic output", "Đầu ra chẩn đoán"));
        toolbar->addWidget(logMode_);
        logSearch_ = new QLineEdit;
        logSearch_->setObjectName("testingLogSearch");
        logSearch_->setPlaceholderText(copy_("Find in output…", "Tìm trong đầu ra…"));
        logSearch_->setAccessibleName(logSearch_->placeholderText());
        logSearch_->setClearButtonEnabled(true);
        toolbar->addWidget(logSearch_, 1);
        logFind_ = button(toolbar, copy_("Find next", "Tìm tiếp"), "testingFindLog");
        logCopy_ = button(toolbar, copy_("Copy output", "Sao chép đầu ra"), "testingCopyLog");
        layout->addLayout(toolbar);
        logNotice_ = caption({});
        logNotice_->setObjectName("testingLogNotice");
        layout->addWidget(logNotice_);
        logStack_ = new QStackedWidget;
        logStack_->addWidget(output_);
        logExcerpt_ = textArea(true, "testingLogExcerpt");
        logStack_->addWidget(logExcerpt_);
        layout->addWidget(logStack_, 1);
        refreshLogModes();
        connect(logMode_, &QComboBox::currentIndexChanged, this, [this] { showLogMode(); });
        const auto findNext = [this] {
            auto *view = displayedLog();
            const auto query = logSearch_->text();
            if (query.isEmpty() || view->document()->isEmpty()) return;
            const auto previous = view->textCursor();
            bool matched = view->find(query);
            if (!matched) {
                view->moveCursor(QTextCursor::Start);
                matched = view->find(query);
            }
            if (!matched) view->setTextCursor(previous);
            showLogNotice(matched ? QString{} : copy_("No matches in this output.", "Không có kết quả khớp trong đầu ra này."));
        };
        connect(logFind_, &QPushButton::clicked, this, findNext);
        connect(logSearch_, &QLineEdit::returnPressed, this, findNext);
        connect(logSearch_, &QLineEdit::textChanged, this, [this] {
            logFind_->setEnabled(logSearch_->isEnabled() && !logSearch_->text().isEmpty());
            showLogNotice();
        });
        connect(logCopy_, &QPushButton::clicked, this, [this] {
            auto *view = displayedLog();
            if (view->document()->isEmpty()) return;
            if (view->textCursor().hasSelection()) view->copy();
            else QApplication::clipboard()->setText(view->toPlainText());
            showLogNotice(copy_("Output copied.", "Đã sao chép đầu ra."));
        });
    }

    QPlainTextEdit *displayedLog() const
    {
        return logStack_->currentWidget() == output_ ? output_ : logExcerpt_;
    }

    void showLogNotice(const QString &message = {})
    {
        const auto notice = message.isEmpty() && displayedLog() == logExcerpt_
            ? copy_("Recorded excerpts. Raw JSON preserves paths and hashes for the original logs.",
                    "Trích đoạn đã ghi. JSON gốc chứa đường dẫn và mã băm của log gốc.")
            : message;
        logNotice_->setText(notice);
        logNotice_->setVisible(!notice.isEmpty());
    }

    void showLogMode()
    {
        const auto stream = logMode_->currentData().toString();
        logStack_->setCurrentWidget(stream.isEmpty() ? output_ : logExcerpt_);
        if (!stream.isEmpty()) logExcerpt_->setPlainText(logExcerpts_.value(stream));
        const bool hasOutput = !displayedLog()->document()->isEmpty();
        logCopy_->setEnabled(hasOutput);
        logSearch_->setEnabled(hasOutput);
        logFind_->setEnabled(hasOutput && !logSearch_->text().isEmpty());
        showLogNotice();
    }

    void refreshLogModes(bool reset = false)
    {
        const auto current = logMode_->currentData();
        const QSignalBlocker block(logMode_);
        logMode_->clear();
        logMode_->addItem(copy_("Raw JSON", "JSON gốc"), QString{});
        for (const auto &stream : QStringList{"stdout", "stderr"})
            if (logExcerpts_.contains(stream)) logMode_->addItem(stream, stream);
        logMode_->setCurrentIndex(reset ? 0 : qMax(0, logMode_->findData(current)));
        showLogMode();
    }

    void setTestingDiagnostics(const QJsonObject &result, const QString &fallback)
    {
        logExcerpts_.clear();
        const auto steps = result.value("steps").toArray();
        for (const auto *stream : {"stdout", "stderr"}) {
            QStringList sections;
            for (const auto &entry : steps) {
                const auto step = entry.toObject();
                const auto log = step.value(stream).toObject();
                const auto excerpt = log.value("excerpt").toString();
                if (!excerpt.isEmpty()) sections << "── " + step.value("id").toString() + " ──\n" + excerpt;
            }
            if (!sections.isEmpty()) {
                const auto finished = QDateTime::fromString(result.value("completedAt").toString(), Qt::ISODateWithMs);
                if (finished.isValid()) {
                    sections.prepend(copy_("Run finished · %1", "Lượt chạy kết thúc · %1")
                                         .arg(finished.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz")));
                }
                logExcerpts_.insert(stream, sections.join("\n\n"));
            }
        }
        output_->setPlainText(result.isEmpty() ? fallback : pretty(result));
        refreshLogModes(true);
    }

    void showTestingResult(bool refreshDiagnostics = true)
    {
        const auto run = testResults_.value(selectedCheck_);
        if (!running_) setRunLogPath(run.result);
        if (running_) {
            resultState_->setText(copy_("Waiting for verification results…", "Đang chờ kết quả kiểm chứng…"));
        } else if (selectedCheck_.isEmpty()) {
            resultState_->setText(copy_("Select a check to see its results.", "Chọn một phép kiểm để xem kết quả."));
        } else if (run.verdict.isEmpty()) {
            resultState_->setText(copy_("No execution result for this check.", "Chưa có kết quả thực thi cho phép kiểm này."));
        } else {
            resultState_->setText(copy_("Technical outcome · %1", "Kết quả kỹ thuật · %1").arg(run.message));
        }
        const auto counts = run.result.value("counts").toObject();
        const QStringList countKeys{"total", "passed", "failed", "skipped"};
        const bool showCounts = !running_ && std::any_of(countKeys.cbegin(), countKeys.cend(), [&counts](const auto &key) {
            return counts.value(key).isDouble();
        });
        for (int index = 0; index < countKeys.size(); ++index) {
            const auto value = counts.value(countKeys.at(index));
            auto *label = resultCounts_[index];
            label->setText(value.isDouble() ? QLocale().toString(value.toInteger()) : QStringLiteral("—"));
            label->parentWidget()->setVisible(showCounts);
        }
        QStringList lines;
        const double total = counts.value("total").toDouble(-1);
        const double passed = counts.value("passed").toDouble(-1);
        const double failed = counts.value("failed").toDouble(-1);
        const double skipped = counts.value("skipped").toDouble(-1);
        const double measured = counts.value("measured").toDouble();
        const double decided = passed + failed;
        const bool distribution = !running_ && total > 0 && passed >= 0 && failed >= 0 && skipped >= 0
            && decided + skipped <= total;
        const auto legend = copy_("Passed · Failed · Skipped", "Đạt · Lỗi · Bỏ qua");
        const bool other = distribution && decided + skipped < total;
        const auto barLabel = other ? legend + " · " + copy_("Other", "Khác") : legend;
        resultBar_->setCounts({passed, failed, skipped}, distribution ? total : 0, barLabel);
        resultLegend_->setText(barLabel);
        resultLegend_->setVisible(distribution);
        const auto percent = [](double fraction) { return QLocale().toString(100 * fraction, 'f', 1); };
        // Only use a denominator when the adapter accounts for every case in it.
        if (distribution && measured >= 0 && decided + measured + skipped == total)
            lines << copy_("Execution rate %1% · executed / total", "Tỷ lệ thực thi %1% · đã thực thi / tổng số")
                .arg(percent((decided + measured) / total));
        if (passed >= 0 && failed >= 0 && decided > 0 && (total < 0 || decided <= total))
            lines << copy_("Pass rate %1% · passed / (passed + failed)", "Tỷ lệ đạt %1% · đạt / (đạt + lỗi)")
                .arg(percent(passed / decided));
        auto revision = run.result.value("revision").toString();
        if (!revision.isEmpty()) lines << copy_("Commit %1", "Commit %1").arg(revision);
        for (const auto &[key, label] : Fields{{"startedAt", copy_("Started", "Bắt đầu")},
                                              {"completedAt", copy_("Finished", "Kết thúc")}}) {
            const auto timestamp = run.result.value(key).toString();
            if (timestamp.isEmpty()) continue;
            const auto instant = QDateTime::fromString(timestamp, Qt::ISODateWithMs);
            lines << label + "  " + (instant.isValid()
                ? QLocale().toString(instant.toUTC(), QLocale::ShortFormat) + " UTC" : timestamp);
        }
        const auto duration = run.result.value("durationMs");
        if (duration.isDouble())
            lines << copy_("Duration %1 s", "Thời lượng %1 giây").arg(QLocale().toString(duration.toDouble() / 1000, 'f', 2));
        for (const auto &[key, title] : Fields{{"suites", copy_("Suites", "Bộ kiểm thử")},
                                               {"cancelled", copy_("Cancelled", "Đã hủy")},
                                               {"todo", copy_("Todo", "Chưa hoàn thành")},
                                               {"measured", copy_("Measured", "Đã đo")},
                                               {"filtered", copy_("Filtered", "Đã lọc")},
                                               {"expected", copy_("Expected", "Đúng kỳ vọng")}, {"unexpected", copy_("Unexpected", "Ngoài kỳ vọng")},
                                               {"flaky", copy_("Flaky", "Không ổn định")}, {"runnerErrors", copy_("Runner errors", "Lỗi bộ chạy")}}) {
            const auto count = counts.value(key);
            if (count.isDouble()) lines << title + " " + QLocale().toString(count.toInteger());
        }
        lines += resourceLines(run.result.value("resourceSummary").toObject());
        const auto report = run.result.value("reportPath").toString();
        if (!report.isEmpty()) lines << copy_("Report saved", "Đã lưu báo cáo");
        summary_->setText(lines.join('\n'));
        summary_->setToolTip(report);
        summary_->setVisible(!running_ && !lines.isEmpty());
        resultReport_->setVisible(!running_ && !report.isEmpty() && !run.runId.isEmpty());
        while (auto *item = resultTelemetry_->takeAt(0)) { delete item->widget(); delete item; }
        if (!running_ && !run.result.isEmpty()) addTelemetry(resultTelemetry_, run.result, false);
        if (refreshDiagnostics) {
            showResult(samples_, run.result);
            setTestingDiagnostics(run.result, run.message);
        }
    }

    void discoverCompiler()
    {
        resolvingDiscoveryCompiler_ = true;
        const auto compiler = std::make_shared<QString>();
        DashboardCommand command;
        command.loading = DashboardLoad::Background;
        command.timeoutMs = 8000;
        command.preflight = [compiler, configured = preferences_.value(dashboardToolSettingsKey(preferences_, target().repository, "rustc")).toString()] {
            *compiler = dashboardRegistryExecutable("rustc", configured);
            return QString{};
        };
        auto *lookup = new DashboardProcess(std::move(command), this);
        connect(lookup, &DashboardProcess::completed, this, [this, lookup, compiler](const auto &result) {
            lookup->deleteLater();
            const auto pending = std::exchange(discoveryAfterCompiler_, std::nullopt);
            const bool discoverCurrent = pending && *pending == discoveryKey() && !busy_ && !running_;
            resolvingDiscoveryCompiler_ = false;
            if (engine_->text().isEmpty() && !busy_ && !running_
                && result.failure == DashboardCommandResult::Failure::None && !compiler->isEmpty()) engine_->setText(*compiler);
            if (discoveryCompilerResolved) discoveryCompilerResolved();
            if (discoverCurrent) { discover(); return; }
            if (pending) controls();
            startWorkloadDiscovery();
        });
    }

    void showRecovery(const QString &route)
    {
        recoveryRoute_ = route;
        recovery_->setVisible(!route.isEmpty());
        if (route == "Repositories") recovery_->setText(copy_("Review repository and revision", "Xem lại kho mã và revision"));
        else if (route == "Registry") recovery_->setText(copy_("Open Tool Registry", "Mở danh mục công cụ"));
        else recovery_->setText(copy_("Review workload profile", "Xem lại hồ sơ tác vụ"));
    }

    QString recoveryRoute() const
    {
        if (target().repository.isEmpty() || !QRegularExpression("\\A[a-f0-9]{40}\\z").match(target().revision).hasMatch())
            return "Repositories";
        return productProfile_->text().trimmed().isEmpty() && !QFileInfo(engine_->text().trimmed()).isExecutable()
            ? "Registry" : "Profile";
    }

    class ChoiceLabels final : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
    protected:
        void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override {
            QStyledItemDelegate::initStyleOption(option, index);
            const auto label = index.data(Qt::UserRole + 1).toString();
            if (!label.isEmpty()) option->text = label;
        }
    };

    QComboBox *editableChoices(const char *name, const QString &value = {}) {
        auto *box = new QComboBox(this);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(12);
        box->setObjectName(QString::fromLatin1(name) + "Choices");
        box->setEditable(true);
        box->setInsertPolicy(QComboBox::NoInsert);
        box->setCompleter(nullptr);
        box->setMaxVisibleItems(12);
        box->setItemDelegate(new ChoiceLabels(box));
        box->lineEdit()->setObjectName(name);
        box->setEditText(value);
        return box;
    }

    static void setChoices(QComboBox *box, const Fields &choices) {
        const auto input = box->currentText();
        const QSignalBlocker boxBlock(box), lineBlock(box->lineEdit());
        box->clear();
        QSet<QString> seen;
        for (const auto &[value, label] : choices) {
            if (value.isEmpty() || seen.contains(value)) continue;
            seen.insert(value);
            box->addItem(value);
            const int index = box->count() - 1;
            box->setItemData(index, label, Qt::UserRole + 1);
            box->setItemData(index, value, Qt::ToolTipRole);
        }
        box->setCurrentIndex(box->findText(input, Qt::MatchExactly | Qt::MatchCaseSensitive));
        if (box->currentText() != input) box->setEditText(input);
    }

    static QString checkoutKey(const QString &path) {
        return QDir::cleanPath(QDir::fromNativeSeparators(path.trimmed()));
    }

    QStringList recentChoices(const QString &kind) const {
        return preferences_.value("verification/choices/" + kind).toStringList();
    }

    void rememberChoice(const QString &kind, const QString &value) {
        if (value.isEmpty() || value.size() > 1024) return;
        auto recent = recentChoices(kind);
        recent.removeAll(value);
        recent.prepend(value);
        const int limit = kind == "profiles" ? 16 : 12;
        preferences_.setValue("verification/choices/" + kind, recent.mid(0, limit));
    }

    QJsonArray registeredCheckouts() const {
        return QJsonDocument::fromJson(preferences_.value("workspace/repositories").toByteArray()).array();
    }

    void loadCheckoutChoices() {
        Fields choices;
        const auto add = [&](const QString &path) {
            if (localAbsolute(path)) {
                const auto native = QDir::toNativeSeparators(checkoutKey(path));
                choices.append({native, QFileInfo(native).fileName() + "  ·  " + native});
            }
        };
        for (const auto &value : registeredCheckouts()) add(value.toObject().value("path").toString());
        add(source_.repository);
        for (const auto &path : recentChoices("checkouts")) add(path);
        setChoices(repositoryChoices_, choices);
    }

    void scheduleConfigurationChoices() {
        configurationChoicesTimer_.start();
    }

    void chooseCheckout() {
        registryContext_ = false;
        if (checkoutKey(repository_->text()) != configurationChoicesRepository_) {
            revision_->clear();
            productProfile_->clear();
        }
        scheduleConfigurationChoices();
    }

    void updateProfileChoices(bool clearMismatch = false) {
        Fields choices;
        const auto revision = revision_->text().trimmed();
        const auto selected = checkoutKey(productProfile_->text());
        bool mismatch = false, matches = false;
        for (const auto &value : scannedProfiles_) {
            const auto entry = value.toObject();
            const auto path = entry.value("path").toString();
            const auto native = QDir::toNativeSeparators(path);
            const bool scoped = entry.value("revision").toString() == revision;
            if (checkoutKey(path) == selected) {
                if (scoped) matches = true;
                else mismatch = true;
            }
            if (scoped && localAbsolute(path))
                choices.append({native, QFileInfo(path).fileName() + "  ·  " + copy_("%1 checks", "%1 phép kiểm")
                    .arg(entry.value("checkCount").toInt())});
        }
        if (clearMismatch && !registryContext_ && mismatch && !matches && QRegularExpression("\\A[a-f0-9]{40}\\z").match(revision).hasMatch())
            productProfile_->clear();
        setChoices(profileChoices_, choices);
    }

    void refreshConfigurationChoices() {
        configurationChoicesTimer_.stop();
        if (configurationDialog_->isVisible()) revisionChoices_->refresh();
        loadCheckoutChoices();
        const auto generation = ++configurationChoicesGeneration_;
        const auto compilerPaths = recentChoices("compilers") + QStringList{
            preferences_.value(dashboardToolSettingsKey(preferences_, target().repository, "rustc")).toString(), preferences_.value("verificationRustc").toString(), engine_->text().trimmed()};
        const auto compilers = std::make_shared<QStringList>();
        DashboardCommand command;
        command.loading = DashboardLoad::Background;
        command.timeoutMs = 8000;
        command.preflight = [compilers, compilerPaths] {
            *compilers = dashboardRustCompilerChoices(compilerPaths);
            return QString{};
        };
        auto *lookup = new DashboardProcess(std::move(command), this);
        connect(lookup, &DashboardProcess::completed, this, [this, lookup, compilers, generation](const auto &) {
            lookup->deleteLater();
            if (generation != configurationChoicesGeneration_) return;
            Fields choices;
            for (const auto &path : *compilers) choices.append({path, path});
            setChoices(engineChoices_, choices);
        });
        const auto selection = target();
        const auto key = checkoutKey(selection.repository);
        if (!localAbsolute(selection.repository)) {
            configurationChoicesStatus_->clear();
            return;
        }
        configurationChoicesStatus_->setText(copy_("Scanning compatible profiles…", "Đang dò hồ sơ tương thích…"));
        QStringList paths = recentChoices("profiles");
        for (const auto &value : registeredCheckouts()) {
            const auto item = value.toObject();
            if (checkoutKey(item.value("path").toString()) == key) paths.prepend(item.value("profile").toString());
        }
        const auto profileAtStart = productProfile_->text();
        if (localAbsolute(profileAtStart)) paths.prepend(profileAtStart);
        paths.removeAll(QString{});
        paths.removeDuplicates();
        QJsonArray candidates;
        int payload = 0;
        for (const auto &path : paths.mid(0, 24)) {
            if (!localAbsolute(path) || path.size() > 1024) continue;
            payload += QJsonDocument(QJsonArray{path}).toJson(QJsonDocument::Compact).size();
            if (payload > 12000) break;
            candidates.append(path);
        }
        invoke(this, source_, copy_, Workflow::verification, "ProfileChoices", {{"profilePaths", candidates}}, {},
            [this, generation, key, selection](const auto &response, const auto &error) {
                if (generation != configurationChoicesGeneration_ || key != checkoutKey(repository_->text())) return;
                const auto result = response.value("result").toObject();
                if (!error.isEmpty() || response.value("status") != "PASS") {
                    configurationChoicesStatus_->setText(copy_("Could not scan profiles. You can enter a profile path manually.",
                        "Không dò được hồ sơ. Có thể nhập đường dẫn hồ sơ thủ công."));
                    configurationChoicesStatus_->setToolTip(responseMessage(response, error));
                    return;
                }
                configurationChoicesRepository_ = key;
                configurationChoicesStatus_->setToolTip({});
                rememberChoice("checkouts", QDir::toNativeSeparators(key));
                loadCheckoutChoices();
                const auto head = result.value("head").toString();
                const QRegularExpression exact("\\A[a-f0-9]{40}\\z");
                scannedProfiles_ = result.value("profiles").toArray();
                if (!busy_ && !running_ && !registryContext_ && exact.match(head).hasMatch()
                    && selection.revision.isEmpty() && revision_->text().trimmed().isEmpty()) {
                    revision_->setText(head);
                }
                updateProfileChoices(!busy_ && !running_);
                configurationChoicesStatus_->setText(copy_("Profiles follow the exact commit", "Hồ sơ theo commit đã chọn"));
            }, selection, {}, DashboardLoad::Background);
    }

    void addPicker(QFormLayout *form, const QString &title, QComboBox *choices, const char *name, bool folder) {
        auto *row = new QHBoxLayout;
        auto *field = choices->lineEdit();
        row->addWidget(choices, 1);
        auto *pick = button(row, copy_("Browse…", "Duyệt…"), name);
        connect(pick, &QPushButton::clicked, this, [this, field, folder, title] {
            const auto path = folder ? QFileDialog::getExistingDirectory(this, title, field->text())
                                     : QFileDialog::getOpenFileName(this, title, QFileInfo(field->text()).absolutePath());
            if (path.isEmpty()) return;
            field->setText(QDir::toNativeSeparators(path));
            if (field == repository_) chooseCheckout();
            if (field == productProfile_) rememberChoice("profiles", field->text());
            if (field == engine_) rememberChoice("compilers", field->text());
            refreshConfigurationChoices();
        });
        form->addRow(title, row);
    }

    DashboardConnection target() const {
        auto value = source_;
        value.repository = repository_->text().trimmed();
        value.revision = revision_->text().trimmed();
        return value;
    }

    DashboardProcess *submit(const QString &action, const QJsonObject &request, Reply reply,
                             DashboardLoad loading = DashboardLoad::Foreground) {
        // The selected tool target is data, never the origin of the verification script.
        return invoke(this, source_, copy_, Workflow::verification, action, request, engine_->text().trimmed(),
                      std::move(reply), target(), productProfile_->text().trimmed(), loading);
    }

    void controls() {
        if (!busy_ && !historyBusy_ && !running_ && !deferredRepository_.path.isEmpty()) {
            const auto next = std::exchange(deferredRepository_, WorkspaceRepository{});
            selectRepository(next.path, next.revision, next.profile);
        }
        if (!pendingWorkload_.isEmpty() && !busy_ && !historyBusy_ && !running_ && !resolvingDiscoveryCompiler_)
            QTimer::singleShot(0, this, &VerificationPage::startWorkloadDiscovery);
        const bool idle = !busy_ && !running_;
        const bool editable = idle && !historyBusy_;
        for (QWidget *box : QList<QWidget *>{repositoryChoices_, revisionChoices_, engineChoices_, profileChoices_})
            box->setEnabled(editable);
        for (const auto &name : {"verificationBrowseRepository", "verificationBrowseEngine", "verificationBrowseProfile", "verificationGenerateProfile", "verificationRefreshChoices"})
            findChild<QPushButton *>(name)->setEnabled(editable);
        discover_->setEnabled(idle && !discoveryAfterCompiler_ && (!registryContext_ || !revision_->text().trimmed().isEmpty()));
        capabilities_->setEnabled(idle && capabilities_->count() > 0);
        preview_->setEnabled(idle && !capabilities_->currentData().toString().isEmpty());
        run_->setEnabled(idle && !fingerprint_.isEmpty());
        cancel_->setEnabled(running_ && cancellable_ && !cancelPending_);
        historyLoad_->setEnabled(!historyBusy_);
        historySearch_->setEnabled(!historyBusy_ || (reportsTable_ && readingHistoryList_));
        historyRun_->setEnabled(!historyBusy_ && (reportsTable_ ? historyRun_->currentIndex() >= 0 : historyRun_->count() > 0));
        historyOpen_->setEnabled(historyRun_->isEnabled());
        historyWrite_->setEnabled(historyRun_->isEnabled());
        if (explorer_) {
            explorer_->setEnabled(idle);
            const auto selectedRun = historyRun_->currentData().toString();
            if (historyWrite_->isEnabled()) {
                const auto report = std::find_if(history_.cbegin(), history_.cend(), [&selectedRun](const auto &row) {
                    return row.value("runId") == selectedRun;
                });
                if (report != history_.cend() && (reportStatus(*report) == "RUNNING"
                    || report->value("completed") == QJsonValue(false))) historyWrite_->setEnabled(false);
            }
            const auto *primary = cancel_->isEnabled() ? cancel_ : run_->isEnabled() ? run_
                : preview_->isEnabled() ? preview_ : nullptr;
            for (auto *action : {preview_, run_, cancel_}) {
                const bool emphasized = action == primary;
                if (action->property("primary").toBool() == emphasized) continue;
                action->setProperty("primary", emphasized);
                action->style()->unpolish(action);
                action->style()->polish(action);
                action->update();
            }
            reportsTable_->setEnabled(!historyBusy_ || readingHistoryList_);
            reportStatusFilter_->setEnabled(!historyBusy_ || readingHistoryList_);
            clearReportFilters_->setEnabled(reportStatusFilter_->isEnabled()
                && (!historySearch_->text().trimmed().isEmpty() || reportStatusFilter_->currentIndex() > 0));
            resultReport_->setEnabled(!historyBusy_);
        }
        if (compare_) {
            compareBase_->setEnabled(!historyBusy_ && compareBase_->count() > 0);
            compare_->setEnabled(historyRun_->isEnabled() && compareBase_->isEnabled()
                                 && compareBase_->currentData() != historyRun_->currentData());
            trend_->setEnabled(historyRun_->isEnabled() && compatibleHistory().size() > 1);
        }
    }

    QList<QJsonObject> compatibleHistory() const {
        const auto selected = historyRun_->currentData().toString();
        const auto chosen = std::find_if(history_.cbegin(), history_.cend(), [&selected](const auto &run) {
            return run.value("runId") == selected;
        });
        if (chosen == history_.cend() || chosen->value("status") != "PASS") return {};
        const auto reference = chosen->value("benchmark").toObject();
        const auto key = reference.value("compatibilityKey").toString();
        if (key.isEmpty() || reference.value("measurementStatus") != "MEASURED") return {};
        QList<QJsonObject> series;
        for (const auto &run : history_) {
            const auto metric = run.value("benchmark").toObject();
            if (run.value("status") == "PASS" && metric.value("compatibilityKey") == key
                && metric.value("measurementStatus") == "MEASURED" && metric.value("medianMs").toDouble() > 0)
                series.append(run);
        }
        std::sort(series.begin(), series.end(), [](const auto &left, const auto &right) {
            const auto l = left.value("completedAt").toString();
            const auto r = right.value("completedAt").toString();
            return l == r ? left.value("runId").toString() < right.value("runId").toString() : l < r;
        });
        return series;
    }

    void showHistoryTrend() {
        const auto history = compatibleHistory();
        if (history.size() < 2) return;
        auto *dialog = new QDialog(this);
        dialog->setWindowTitle(copy_("Compatible benchmark history", "Lịch sử benchmark tương thích"));
        dialog->setObjectName("benchmarkHistoryTrend");
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowModality(Qt::WindowModal);
        auto *layout = new QVBoxLayout(dialog);
        auto *legend = caption(copy_("X · Saved run number (oldest to newest) | Y · Duration (ms) | Blue solid · p50 | Orange dashed · p95",
                                    "X · Số thứ tự lượt đã lưu (cũ đến mới) | Y · Thời gian (ms) | Xanh nét liền · p50 | Cam nét đứt · p95"));
        layout->addWidget(legend);
        class Trend final : public QWidget {
        public:
            Trend(const QList<QJsonObject> &runs, QWidget *parent) : QWidget(parent), runs_(runs) {
                setMinimumHeight(150);
            }
        protected:
            void paintEvent(QPaintEvent *) override {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const QRectF plot = QRectF(rect()).adjusted(58, 10, -14, -28);
                double ceiling = 0;
                for (const auto &run : runs_) {
                    const auto metric = run.value("benchmark").toObject();
                    ceiling = qMax(ceiling, qMax(metric.value("medianMs").toDouble(), metric.value("p95Ms").toDouble()));
                }
                ceiling = ceiling > 0 ? ceiling : 1;
                for (const double value : {0.0, ceiling / 2, ceiling}) {
                    const double y = plot.bottom() - value * plot.height() / ceiling;
                    painter.setPen(QPen(palette().color(QPalette::Mid), 1, Qt::DotLine));
                    painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
                    painter.setPen(palette().color(QPalette::Text));
                    painter.drawText(QRectF(0, y - 8, plot.left() - 4, 16), Qt::AlignRight | Qt::AlignVCenter, QLocale().toString(value, 'g', 5));
                }
                painter.setPen(palette().color(QPalette::Text));
                painter.drawText(QRectF(plot.left(), plot.bottom()+4, plot.width()/2, 19), Qt::AlignLeft, "#1");
                painter.drawText(QRectF(plot.center().x(), plot.bottom()+4, plot.width()/2, 19), Qt::AlignRight, QString("#%1").arg(runs_.size()));
                for (const auto *key : {"medianMs", "p95Ms"}) {
                    QPen pen(qstrcmp(key, "p95Ms") == 0 ? QColor("#e8a84c") : QColor("#38a8df"), 2);
                    if (qstrcmp(key, "p95Ms") == 0) pen.setStyle(Qt::DashLine);
                    painter.setPen(pen);
                    QPointF previous;
                    bool connected = false;
                    for (qsizetype index = 0; index < runs_.size(); ++index) {
                        const auto value = runs_.at(index).value("benchmark").toObject().value(key);
                        if (!value.isDouble() || value.toDouble() < 0) { connected = false; continue; }
                        const QPointF point(plot.left() + index * plot.width() / (runs_.size() - 1),
                                            plot.bottom() - value.toDouble() * plot.height() / ceiling);
                        if (connected) painter.drawLine(previous, point);
                        painter.drawEllipse(point, 3, 3);
                        previous = point;
                        connected = true;
                    }
                }
            }
        private:
            QList<QJsonObject> runs_;
        };
        auto *trend = new Trend(history, dialog);
        trend->setAccessibleName(legend->text());
        layout->addWidget(trend);
        if (auto *telemetry = historyTelemetry(history)) {
            auto *scroll = new QScrollArea(dialog);
            scroll->setWidgetResizable(true);
            scroll->setWidget(telemetry);
            scroll->setMinimumHeight(205);
            layout->addWidget(scroll, 2);
        }
        auto *table = new QTableWidget(history.size(), 4, dialog);
        enableDashboardOverlayScrollBar(table);
        table->setHorizontalHeaderLabels({copy_("Finished (UTC)", "Kết thúc (UTC)"), copy_("Run", "Lượt chạy"), "p50 (ms)", "p95 (ms)"});
        new DashboardColumns(table, preferences_, "workspace/columns/benchmarkHistory", {170, 120, 95, 95});
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->hide();
        for (int row = 0; row < history.size(); ++row) {
            const auto run = history.at(row);
            const auto id = run.value("runId").toString();
            const auto metric = run.value("benchmark").toObject();
            auto *runItem = new QTableWidgetItem(id.left(12));
            runItem->setToolTip(id + "\n" + run.value("revision").toString());
            table->setItem(row, 0, new QTableWidgetItem(run.value("completedAt").toString()));
            table->setItem(row, 1, runItem);
            table->setItem(row, 2, new QTableWidgetItem(QString::number(metric.value("medianMs").toDouble(), 'g', 8)));
            const auto p95 = metric.value("p95Ms");
            table->setItem(row, 3, new QTableWidgetItem(p95.isDouble() ? QString::number(p95.toDouble(), 'g', 8) : "—"));
        }
        layout->addWidget(table, 1);
        auto *actions = new DashboardControlRow;
        actions->addStretch();
        auto *close = button(actions, copy_("Close", "Đóng"), "benchmarkTrendClose");
        connect(close, &QPushButton::clicked, dialog, &QDialog::accept);
        layout->addLayout(actions);
        dialog->resize(960, 690);
        dialog->show();
    }

    QString reportLogPath(const QJsonObject &result) const {
        const auto report = result.value("reportPath").toString();
        auto path = result.value("logPath").toString();
        if (path.isEmpty() && localAbsolute(report))
            path = QDir(QFileInfo(report).absolutePath()).filePath("run-events.jsonl");
        if (!localAbsolute(path) || QFileInfo(path).fileName() != "run-events.jsonl") return {};
        return path;
    }

    void setRunLogPath(const QJsonObject &result) {
        runLogPath_ = reportLogPath(result);
        liveLogs_->setEnabled(!runLogPath_.isEmpty() && QFileInfo(runLogPath_).absoluteDir().exists());
        liveLogs_->setToolTip(runLogPath_);
    }

    void openRunLogs(const QString &path) {
        const QDir folder = QFileInfo(path).absoluteDir();
        if (!localAbsolute(path) || QFileInfo(path).fileName() != "run-events.jsonl" ||
            !folder.exists() || QFileInfo(folder.absolutePath()).isSymLink()) return;
        auto *dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setObjectName("verificationRunLogsDialog");
        dialog->setWindowTitle(copy_("Verification logs", "Nhật ký kiểm chứng"));
        auto *layout = new QVBoxLayout(dialog);
        auto *location = caption(QDir::toNativeSeparators(folder.absolutePath()));
        location->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(location);
        auto *files = new QComboBox(dialog);
        files->setObjectName("verificationLogFile");
        layout->addWidget(files);
        auto *view = textArea(true, "verificationLiveLogOutput", true);
        layout->addWidget(view, 1);
        auto *close = button(layout, copy_("Close", "Đóng"), "verificationCloseLogs");
        connect(close, &QPushButton::clicked, dialog, &QDialog::accept);
        const auto refresh = [this,folder,files,view] {
            const auto selected = files->currentText();
            auto names = folder.entryList({"run-events.jsonl", "*.stdout.log", "*.stderr.log"}, QDir::Files | QDir::NoSymLinks, QDir::Name);
            if (names.removeOne("run-events.jsonl")) names.prepend("run-events.jsonl");
            QStringList existing;
            for (int i=0;i<files->count();++i) existing.append(files->itemText(i));
            if (existing != names) {
                const QSignalBlocker guard(files);
                files->clear();
                files->addItems(names);
                files->setCurrentIndex(qMax(0,files->findText(selected)));
            }
            if (files->currentText().isEmpty()) {
                view->setPlainText(copy_("Waiting for the runner to create its logs…","Đang chờ runner tạo nhật ký…"));
                return;
            }
            QFile input(folder.filePath(files->currentText()));
            if (QFileInfo(input).isSymLink() || !input.open(QIODevice::ReadOnly)) return;
            constexpr qint64 limit = 128*1024;
            const auto size = input.size();
            if (size > limit && !input.seek(size-limit)) return;
            QString content = QString::fromUtf8(input.read(limit));
            if (size > limit) content.prepend(copy_("[Showing the latest 128 KiB; the file retains earlier output.]\n","[Hiển thị 128 KiB cuối; file giữ nội dung trước đó.]\n"));
            if (view->toPlainText() == content) return;
            auto *scroll = view->verticalScrollBar();
            const bool following = scroll->value() >= scroll->maximum()-2;
            const int position = scroll->value();
            view->setPlainText(content);
            scroll->setValue(following ? scroll->maximum() : position);
        };
        auto *timer = new QTimer(dialog);
        timer->setInterval(600);
        connect(timer, &QTimer::timeout, dialog, refresh);
        connect(files, &QComboBox::currentIndexChanged, dialog, [refresh] { refresh(); });
        refresh();
        timer->start();
        dialog->resize(880,590);
        dialog->show();
    }

    void setBenchmarkOutput(const QJsonObject &result, const QString &message = {}) {
        if (!running_) setRunLogPath(result);
        benchmarkDetails_->setChecked(false);
        benchmarkDetails_->setVisible(!result.isEmpty());
        benchmarkMessage_->setText(message);
        benchmarkMessage_->setVisible(!message.isEmpty());
        output_->setPlainText(result.isEmpty() ? message : pretty(result));
        output_->hide();
    }

    void showBenchmarkPreview(const QJsonObject &result) {
        summary_->hide();
        showMeasurement(samples_, {});
        const auto commands = result.value("commands").toArray();
        if (!commands.isEmpty()) {
            samples_->addWidget(verificationHeading(caption(copy_("Planned measurement", "Kế hoạch đo"), "panelTitle"), QStyle::SP_FileDialogListView));
            const auto measurement = result.value("benchmark").toObject();
            const auto warmup = measurement.value("warmupCount");
            const auto count = measurement.value("sampleCount");
            if (warmup.isDouble() && count.isDouble()) {
                samples_->addWidget(caption(copy_("%1 warm-up runs · %2 samples planned",
                                                 "%1 lượt khởi động · dự kiến đo %2 mẫu")
                                                .arg(warmup.toInt()).arg(count.toInt())));
            }
            const auto method = measurement.value("methodology").toString();
            if (!method.isEmpty()) samples_->addWidget(caption(method));
            auto *table = new QTreeWidget;
            enableDashboardOverlayScrollBar(table);
            table->setObjectName("benchmarkCommandPreview");
            table->setRootIsDecorated(false);
            table->setAlternatingRowColors(true);
            table->setUniformRowHeights(true);
            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
            table->setHeaderLabels({copy_("Step", "Bước"), copy_("Program and arguments", "Chương trình và tham số"),
                                    copy_("Runs", "Số lượt"), copy_("Timeout (s)", "Giới hạn (s)")});
            table->header()->setStretchLastSection(false);
            table->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
            table->header()->setSectionResizeMode(1, QHeaderView::Stretch);
            table->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
            table->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
            for (const auto &entry : commands) {
                const auto cmd = entry.toObject();
                QStringList arguments;
                for (const auto &argument : cmd.value("arguments").toArray()) arguments << argument.toString();
                const auto executable = cmd.value("executable").toString();
                auto *row = new QTreeWidgetItem(table, QStringList{
                    cmd.value("id").toString(),
                    QStringList{QFileInfo(executable).fileName(), arguments.join(' ')}.join(' '),
                    cmd.value("repetitions").toVariant().toString(), cmd.value("timeoutSeconds").toVariant().toString()});
                row->setToolTip(1, QStringList{executable, arguments.join('\n')}.join('\n'));
            }
            table->setFixedHeight(table->header()->sizeHint().height()
                                  + table->sizeHintForRow(0) * qMin(table->topLevelItemCount(), 6) + 6);
            samples_->addWidget(table);
        }
        setBenchmarkOutput(result, status_->text());
    }

    void showResult(QVBoxLayout *layout, const QJsonObject &result) {
        showMeasurement(layout, result.value("benchmark").toObject(), benchmark_ && layout == samples_);
        if (layout == historySamples_) {
            const auto logPath = reportLogPath(result);
            if (!logPath.isEmpty() && QFileInfo(logPath).absoluteDir().exists()) {
                auto *logs = button(layout,copy_("Open saved run logs","Mở nhật ký đã lưu"),"verificationHistoryLogs");
                connect(logs,&QPushButton::clicked,this,[this,logPath] { openRunLogs(logPath); });
            }
        }
        if (benchmark_) {
            if (result.isEmpty()) return;
            const auto steps = result.value("steps").toArray();
            if (result.value("benchmark").toObject().isEmpty() && !steps.isEmpty()) {
                const auto planned = result.value("provenance").toObject().value("benchmark").toObject().value("sampleCount").toInt();
                const auto progress = result.value("benchmarkProgress").toObject();
                const auto completed = progress.value("completedSamples").toInt();
                const auto total = planned > 0 ? QString("%1/%2").arg(completed).arg(planned) : QString::number(completed);
                layout->addWidget(caption(copy_("%1 benchmark samples completed. This workload ended before a complete measurement was recorded.",
                    "%1 mẫu benchmark hoàn tất. Tác vụ đã kết thúc trước khi có phép đo đầy đủ.").arg(total), "notice"));
                const auto last = steps.last().toObject();
                layout->addWidget(caption(copy_("Last command: %1 · exit %2", "Lệnh cuối: %1 · mã thoát %2")
                    .arg(last.value("id").toString(),last.value("exitCode").isDouble() ? QString::number(last.value("exitCode").toInt()) : QStringLiteral("—"))));
                auto *details = disclosure(layout, copy_("Execution diagnostics (%1 steps)", "Chẩn đoán thực thi (%1 bước)").arg(steps.size()), "benchmarkExecutionDiagnostics");
                addTelemetry(details,result,true);
            } else addTelemetry(layout, result, true);
            return;
        }
        if (result.isEmpty()) return;
        auto *details = new QTreeWidget;
        enableDashboardOverlayScrollBar(details);
        details->setObjectName("verificationResultTree");
        details->setHeaderLabels({copy_("Observation", "Quan sát"), copy_("Details", "Chi tiết")});
        details->setWordWrap(true);
        details->setMaximumHeight(154);
        details->setEditTriggers(QAbstractItemView::NoEditTriggers);
        details->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        details->header()->setStretchLastSection(true);
        const auto add = [details](const QString &title, const QString &value) {
            if (value.isEmpty()) return;
            auto *item = new QTreeWidgetItem(details, QStringList{title, value.left(220)});
            item->setToolTip(1, value);
        };
        for (const auto &failure : result.value("failures").toArray())
            add(copy_("Failed case", "Ca kiểm thử lỗi"), failure.isString() ? failure.toString() : pretty(failure.toObject()));
        for (const auto &diagnostic : result.value("diagnostics").toArray()) {
            const auto data = diagnostic.toObject();
            add(copy_("Diagnostic", "Chẩn đoán"), data.value("message").toString(pretty(data)));
        }
        for (const auto &step : result.value("steps").toArray()) {
            const auto data = step.toObject();
            const auto id = data.value("id").toString();
            if (id.isEmpty()) continue;
            QStringList stepDetails{data.value("state").toString()};
            if (data.value("exitCode").isDouble())
                stepDetails << copy_("Exit %1", "Mã thoát %1").arg(data.value("exitCode").toInt());
            if (data.value("durationMs").isDouble())
                stepDetails << copy_("%1 ms", "%1 ms").arg(QLocale().toString(data.value("durationMs").toDouble(), 'f', 1));
            auto *item = new QTreeWidgetItem(details, QStringList{id, stepDetails.join("  ·  ")});
            for (const auto *stream : {"stdout", "stderr"}) {
                const auto log = data.value(stream).toObject();
                const auto path = log.value("path").toString();
                const auto excerpt = log.value("excerpt").toString();
                if (path.isEmpty() && excerpt.isEmpty()) continue;
                auto *entry = new QTreeWidgetItem(item, QStringList{stream, excerpt.isEmpty() ? path : excerpt.left(220)});
                entry->setToolTip(1, path + "\n" + log.value("sha256").toString() + "\n" + excerpt);
            }
        }
        add(copy_("Evidence report", "Báo cáo bằng chứng"), result.value("reportPath").toString());
        if (details->topLevelItemCount() > 0) layout->addWidget(details);
        else delete details;
    }

    void inspectSamples(QWidget *owner, const QJsonArray &samples) {
        auto *dialog = new QDialog(owner);
        dialog->setObjectName("benchmarkSampleInspector");
        dialog->setWindowTitle(copy_("Benchmark sample distribution", "Phân bố mẫu benchmark"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowModality(Qt::WindowModal);
        auto *layout = new QVBoxLayout(dialog);
        const auto span = std::minmax_element(samples.begin(), samples.end(), [](const auto &left, const auto &right) {
            return left.toDouble() < right.toDouble();
        });
        const auto minimum = (*span.first).toDouble();
        const auto maximum = (*span.second).toDouble();
        const auto width = (maximum - minimum) / 8;
        std::array<int, 8> bins{};
        for (const auto &value : samples) {
            const int bin = width > 0 ? qBound(0, int((value.toDouble() - minimum) / width), 7) : 0;
            ++bins[bin];
        }
        const auto peak = *std::max_element(bins.cbegin(), bins.cend());
        auto *distribution = new QGridLayout;
        for (int bin = 0; bin < (width > 0 ? int(bins.size()) : 1); ++bin) {
            const auto upper = bin == 7 ? maximum : minimum + (bin + 1) * width;
            const auto lower = minimum + bin * width;
            const auto interval = lower == upper ? QString::number(lower, 'g', 8)
                : QString("[%1, %2%3").arg(lower, 0, 'g', 8).arg(upper, 0, 'g', 8)
                    .arg(bin == 7 ? "]" : ")");
            distribution->addWidget(caption(interval + " ms"), bin, 0);
            auto *bar = new QProgressBar;
            bar->setRange(0, peak);
            bar->setValue(bins[bin]);
            bar->setTextVisible(false);
            bar->setAccessibleName(interval + " ms");
            distribution->addWidget(bar, bin, 1);
            distribution->addWidget(caption(QString::number(bins[bin])), bin, 2);
        }
        layout->addLayout(distribution);
        auto *table = new QTableWidget(0, 2, dialog);
        enableDashboardOverlayScrollBar(table);
        table->setObjectName("benchmarkSamples");
        table->setHorizontalHeaderLabels({copy_("Sample", "Mẫu"), copy_("Duration (ms)", "Thời gian (ms)")});
        new DashboardColumns(table, preferences_, "workspace/columns/benchmarkSamples", {95, 145});
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        layout->addWidget(table, 1);
        auto *navigation = new DashboardControlRow;
        auto *page = new QSpinBox(dialog);
        page->setObjectName("benchmarkSamplePage");
        auto *pageLabel = caption(copy_("Page", "Trang"));
        pageLabel->setBuddy(page);
        constexpr int pageSize = 50;
        page->setRange(1, int((samples.size() + pageSize - 1) / pageSize));
        page->setSuffix(QString(" / %1").arg(page->maximum()));
        navigation->addWidget(pageLabel);
        navigation->addWidget(page);
        navigation->addStretch();
        auto *close = button(navigation, copy_("Close", "Đóng"), "benchmarkSamplesClose");
        connect(close, &QPushButton::clicked, dialog, &QDialog::accept);
        layout->addLayout(navigation);
        const auto showPage = [samples, table](int selected) {
            const qsizetype first = (selected - 1) * pageSize;
            const int size = int(qMin<qsizetype>(pageSize, samples.size() - first));
            table->clearContents();
            table->setRowCount(size);
            for (int row = 0; row < size; ++row) {
                table->setItem(row, 0, new QTableWidgetItem(QString::number(first + row + 1)));
                table->setItem(row, 1, new QTableWidgetItem(QString::number(samples.at(first + row).toDouble(), 'g', 12)));
            }
        };
        connect(page, &QSpinBox::valueChanged, dialog, showPage);
        showPage(1);
        dialog->resize(540, 600);
        dialog->show();
    }

    static double observed(const QJsonValue &value, double scale = 1.0) {
        const double missing = std::numeric_limits<double>::quiet_NaN();
        if (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble() < 0) return missing;
        return value.toDouble() * scale;
    }

    void addTelemetry(QVBoxLayout *layout, const QJsonObject &report, bool benchmark) {
        auto *grid = new DashboardTelemetryGrid(copy_.vietnamese);
        const auto measurement = report.value("benchmark").toObject();
        const auto counts = report.value("counts").toObject();
        if (!benchmark) {
            const double total = observed(counts.value("total"));
            const double passed = observed(counts.value("passed")), failed = observed(counts.value("failed")), skipped = observed(counts.value("skipped"));
            if (std::isfinite(total) && std::isfinite(passed + failed + skipped) && total >= passed + failed + skipped) {
                grid->addOutcome(copy_("Test outcomes", "Kết quả kiểm thử"), {passed, failed, skipped, total - passed - failed - skipped},
                    {copy_("Passed", "Đạt"), copy_("Failed", "Lỗi"), copy_("Skipped", "Bỏ qua"), copy_("Other", "Khác")});
            }
            const double expected = observed(counts.value("expected")), unexpected = observed(counts.value("unexpected")), flaky = observed(counts.value("flaky"));
            if (std::isfinite(expected + unexpected + flaky + skipped)) {
                grid->addOutcome(copy_("Browser test outcomes", "Kết quả kiểm thử trình duyệt"), {expected, unexpected, flaky, skipped},
                    {copy_("Expected", "Đúng kỳ vọng"), copy_("Unexpected", "Ngoài kỳ vọng"), copy_("Flaky", "Không ổn định"), copy_("Skipped", "Bỏ qua")});
            }
            const auto cases = report.value("caseMetrics").toArray();
            for (const auto &[key, title] : Fields{{"durationMs", copy_("Browser case duration", "Thời gian từng ca trình duyệt")}, {"attempts", copy_("Attempts by test case", "Số lượt thử từng ca")}, {"retries", copy_("Retries by test case", "Số lần thử lại từng ca")}}) {
                DashboardMetricSeries series{title, key == "durationMs" ? QString("ms") : copy_("count", "số lượt"), {}, {}, {}, {}};
                series.observationTitle = copy_("Browser test case number", "Số thứ tự ca kiểm thử trình duyệt");
                for (const auto &value : cases) {
                    const auto test = value.toObject();
                    series.values.append(observed(test.value(key)));
                    series.labels.append(test.value("name").toString() + " · " + test.value("outcome").toString());
                }
                grid->addSeries(series, key == "durationMs" ? "bar" : "heatmap");
            }
            const auto suites = report.value("suiteMetrics").toArray();
            if (!suites.isEmpty()) {
                const auto suite = [&](const QString &title, const QString &key, const QString &unit, const QString &style) {
                    DashboardMetricSeries series{title, unit.isEmpty() ? copy_("cases", "ca") : unit, {}, {}, {}, {}};
                    series.observationTitle = copy_("Test suite number", "Số thứ tự bộ kiểm thử");
                    for (qsizetype i = 0; i < suites.size(); ++i) {
                        series.values.append(observed(suites.at(i).toObject().value(key)));
                        series.labels.append(copy_("Suite %1", "Bộ kiểm thử %1").arg(i + 1));
                    }
                    grid->addSeries(series, style);
                };
                suite(copy_("Suite duration", "Thời gian bộ kiểm thử"), "durationMs", "ms", "bar");
                suite(copy_("Passing cases by suite", "Số ca đạt theo bộ"), "passed", {}, "bar");
                suite(copy_("Failed cases by suite", "Số ca lỗi theo bộ"), "failed", {}, "heatmap");
                suite(copy_("Skipped cases by suite", "Số ca bỏ qua theo bộ"), "skipped", {}, "bar");
            }
        }
        const QJsonArray samples = measurement.value("samplesMs").toArray();
        if (benchmark && !samples.isEmpty()) {
            DashboardMetricSeries time{copy_("Sample duration", "Thời gian mẫu"), "ms", {}, {}, {}, {}};
            DashboardMetricSeries speed{copy_("Workload throughput", "Thông lượng tác vụ"), copy_("runs/s", "lượt/giây"), {}, {}, {}, {}};
            time.valueTitle = time.title;
            time.observationTitle = speed.observationTitle = copy_("Measured sample number", "Số thứ tự mẫu đo");
            time.description = copy_("Elapsed time of each measured run after warm-up.", "Thời gian thực thi từng lượt đo sau khi làm nóng.");
            speed.description = copy_("Equivalent complete workload runs per second, calculated for each sample.", "Số lượt tác vụ tương đương mỗi giây, tính theo từng mẫu.");
            for (qsizetype i = 0; i < samples.size(); ++i) {
                const double value = observed(samples.at(i));
                time.values.append(value);
                speed.values.append(value > 0 ? 1000.0 / value : std::numeric_limits<double>::quiet_NaN());
                const auto label = copy_("Sample %1", "Mẫu %1").arg(i + 1);
                time.labels.append(label); speed.labels.append(label);
            }
            grid->addSeries(time, "step", "benchmarkSamplePlot");
            auto distribution = time; distribution.title = copy_("Latency distribution", "Phân bố độ trễ");
            grid->addSeries(distribution, "histogram");
            distribution.title = copy_("Latency quartiles", "Tứ phân vị độ trễ");
            grid->addSeries(distribution, "box");
            grid->addSeries(speed, "area");
            distribution.title = copy_("Sample variability", "Biến thiên theo mẫu");
            grid->addSeries(distribution, "heatmap");
        }
        for (const auto &entry : measurement.value("ownerSeries").toArray()) {
            const auto data = entry.toObject();
            DashboardMetricSeries series{data.value(copy_.vietnamese ? "titleVi" : "title").toString(), data.value("unit").toString(), {}, {}, {}, {}};
            series.observationTitle = copy_("Owner workload observation number", "Số thứ tự quan sát tác vụ");
            for (const auto &value : data.value("values").toArray()) series.values.append(observed(value));
            for (const auto &label : data.value("labels").toArray()) series.labels.append(label.toString());
            grid->addSeries(series, "bar");
        }
        auto steps = measurement.value("sampleResources").toArray();
        const bool measured = !steps.isEmpty();
        if (!measured) steps = report.value("steps").toArray();
        const QString scope = measured ? copy_(" · samples", " · mẫu đo") : copy_(" · steps", " · bước chạy");
        const auto seriesFor = [&](const QString &title, const QString &key, const QString &unit, const QString &style,
                                   double scale = 1.0, bool correlate = false) {
            DashboardMetricSeries series{title + scope, unit.isEmpty() ? copy_("count", "số lần") : unit,
                {}, {}, {}, copy_("Wall-clock duration (ms)", "Thời gian thực thi (ms)")};
            series.valueTitle = style == "scatter" && key == "cpuMs" ? copy_("CPU time", "Thời gian CPU")
                              : style == "scatter" && key == "peakMemoryBytes" ? copy_("Peak memory", "Bộ nhớ đỉnh") : title;
            series.observationTitle = measured ? copy_("Measured sample number", "Số thứ tự mẫu đo")
                                               : copy_("Execution step number", "Số thứ tự bước thực thi");
            if (key == "cpuMs") series.description = copy_("Total CPU processing time, including user and kernel time.", "Tổng thời gian xử lý CPU, gồm chế độ người dùng và nhân.");
            else if (key == "cpuPercent") series.description = copy_("CPU time divided by elapsed time; 100% equals one fully used logical core.", "Thời gian CPU chia thời gian thực thi; 100% tương đương một lõi logic hoạt động hết công suất.");
            else if (key == "userCpuMs") series.description = copy_("CPU time spent executing application code in user mode.", "Thời gian CPU chạy mã ứng dụng ở chế độ người dùng.");
            else if (key == "kernelCpuMs") series.description = copy_("CPU time spent executing operating-system kernel code.", "Thời gian CPU thực thi mã nhân hệ điều hành.");
            else if (key == "peakMemoryBytes") series.description = copy_("Peak memory observed by the process runner, in MiB.", "Bộ nhớ đỉnh ghi nhận bởi runner, đơn vị MiB.");
            else if (key == "minorPageFaults") series.description = copy_("Memory page faults resolved without loading pages from disk.", "Số lỗi trang bộ nhớ được xử lý không cần đọc trang từ đĩa.");
            else if (key == "majorPageFaults") series.description = copy_("Memory page faults requiring I/O to load a page.", "Số lỗi trang bộ nhớ cần I/O để nạp trang.");
            else if (key == "pageFaults") series.description = copy_("Total memory page faults reported by the operating system.", "Tổng số lỗi trang bộ nhớ do hệ điều hành báo cáo.");
            else if (key == "voluntaryContextSwitches") series.description = copy_("Times a process voluntarily yielded CPU execution.", "Số lần tiến trình tự nguyện nhường CPU.");
            else if (key == "involuntaryContextSwitches") series.description = copy_("Times the scheduler preempted a running process.", "Số lần bộ lập lịch thu hồi CPU từ tiến trình đang chạy.");
            else if (key == "inputBlocks" || key == "outputBlocks") series.description = copy_("File-system operation count reported by the OS.", "Số thao tác hệ thống tệp do hệ điều hành ghi nhận.");
            else if (key == "ioReadOperations" || key == "ioWriteOperations" || key == "ioOtherOperations") series.description = copy_("I/O operation count reported by the operating system.", "Số thao tác I/O do hệ điều hành ghi nhận.");
            else if (key == "ioReadBytes" || key == "ioWriteBytes" || key == "ioOtherBytes") series.description = copy_("I/O transfer volume reported by the operating system, in KiB.", "Lượng dữ liệu I/O do hệ điều hành ghi nhận, tính bằng KiB.");
            else if (key == "processCount") series.description = copy_("Number of processes assigned to the measured job.", "Số tiến trình được gán vào job đang đo.");
            else if (key == "durationMs") series.description = copy_("Elapsed wall-clock time of the observed command.", "Thời gian thực tế của lệnh đã quan sát.");
            else if (key == "stdoutBytes" || key == "stderrBytes") series.description = copy_("Size of captured process output in KiB.", "Dung lượng đầu ra tiến trình ghi nhận được, tính bằng KiB.");
            for (qsizetype i = 0; i < steps.size(); ++i) {
                const auto step = steps.at(i).toObject();
                const auto resource = step.value("resources").toObject();
                const double duration = observed(step.value("durationMs"));
                double value = observed(resource.value(key), scale);
                if (key == "durationMs") value = duration;
                else if (key == "cpuPercent") value = duration > 0 ? observed(resource.value("cpuMs")) / duration * 100 : std::numeric_limits<double>::quiet_NaN();
                else if (key == "stdoutBytes") value = observed(step.value("stdout").toObject().value("bytes"), scale);
                else if (key == "stderrBytes") value = observed(step.value("stderr").toObject().value("bytes"), scale);
                series.values.append(value);
                series.labels.append(measured ? copy_("Sample %1", "Mẫu %1").arg(i + 1) : step.value("id").toString(QString::number(i + 1)));
                if (correlate) series.correlation.append(duration);
            }
            grid->addSeries(series, style);
        };
        if (!measured || samples.isEmpty()) seriesFor(copy_("Wall-clock duration", "Thời gian thực thi"), "durationMs", "ms", "bar");
        seriesFor(copy_("CPU time", "Thời gian CPU"), "cpuMs", "ms", "step", 1, true);
        seriesFor(copy_("User CPU", "CPU chế độ người dùng"), "userCpuMs", "ms", "area", 1, true);
        seriesFor(copy_("Kernel CPU", "CPU chế độ nhân"), "kernelCpuMs", "ms", "line", 1, true);
        seriesFor(copy_("CPU utilization per core", "Mức sử dụng CPU theo một lõi"), "cpuPercent", "%", "line", 1, true);
        const auto summary = measured ? measurement.value("resources").toObject() : report.value("resourceSummary").toObject();
        const auto memoryKind = summary.value("memoryKind").toString();
        const auto memoryTitle = memoryKind == "windows-job-peak-commit" ? copy_("Peak job committed memory", "Bộ nhớ commit đỉnh của job")
            : memoryKind == "linux-max-child-rss" ? copy_("Largest child peak RSS", "RSS đỉnh lớn nhất của tiến trình con") : copy_("Peak memory", "Bộ nhớ đỉnh");
        seriesFor(memoryTitle, "peakMemoryBytes", "MiB", "area", 1.0 / (1024 * 1024), true);
        seriesFor(copy_("CPU vs duration", "CPU theo thời gian thực thi"), "cpuMs", "ms", "scatter", 1, true);
        seriesFor(copy_("Memory vs duration", "Bộ nhớ theo thời gian thực thi"), "peakMemoryBytes", "MiB", "scatter", 1.0 / (1024 * 1024), true);
        for (const auto &[key, title] : Fields{
            {"minorPageFaults", copy_("Minor page faults", "Lỗi trang nhẹ")}, {"majorPageFaults", copy_("Major page faults", "Lỗi trang nặng")},
            {"pageFaults", copy_("Page faults", "Lỗi trang")}, {"voluntaryContextSwitches", copy_("Voluntary context switches", "Chuyển ngữ cảnh tự nguyện")},
            {"involuntaryContextSwitches", copy_("Involuntary context switches", "Chuyển ngữ cảnh không tự nguyện")},
            {"inputBlocks", copy_("File-system input operations", "Thao tác nhập hệ thống tệp")}, {"outputBlocks", copy_("File-system output operations", "Thao tác xuất hệ thống tệp")},
            {"processCount", copy_("Processes", "Tiến trình")}, {"ioReadOperations", copy_("I/O read operations", "Thao tác đọc I/O")},
            {"ioWriteOperations", copy_("I/O write operations", "Thao tác ghi I/O")}, {"ioOtherOperations", copy_("Other I/O operations", "Thao tác I/O khác")}})
            seriesFor(title, key, {}, "bar", 1, true);
        for (const auto &[key, title] : Fields{{"ioReadBytes", copy_("I/O read", "Dữ liệu đọc I/O")}, {"ioWriteBytes", copy_("I/O write", "Dữ liệu ghi I/O")},
            {"ioOtherBytes", copy_("Other I/O", "Dữ liệu I/O khác")}, {"stdoutBytes", copy_("Standard output", "Đầu ra chuẩn")}, {"stderrBytes", copy_("Standard error", "Lỗi chuẩn")}})
            seriesFor(title, key, "KiB", "area", 1.0 / 1024, true);
        const auto artifacts = report.value("artifactSummary").toObject();
        if (artifacts.value("fileCount").isDouble() && artifacts.value("bytes").isDouble()) {
            const auto groups = artifacts.value("groups").toObject();
            DashboardMetricSeries sizes{copy_("Published output size", "Dung lượng đầu ra đã lưu"), "MiB", {}, {}, {}, {}};
            DashboardMetricSeries files{copy_("Published output files", "Số tệp đầu ra đã lưu"), copy_("files", "tệp"), {}, {}, {}, {}};
            sizes.observationTitle = files.observationTitle = copy_("Artifact group number", "Số thứ tự nhóm artifact");
            for (auto it = groups.begin(); it != groups.end(); ++it) {
                sizes.values.append(observed(it.value().toObject().value("bytes"), 1.0 / (1024 * 1024)));
                files.values.append(observed(it.value().toObject().value("fileCount")));
                sizes.labels.append(it.key()); files.labels.append(it.key());
            }
            grid->addSeries(sizes, "bar"); grid->addSeries(files, "bar");
        }
        if (grid->isEmpty()) delete grid;
        else layout->addWidget(grid);
    }

    QWidget *historyTelemetry(const QList<QJsonObject> &history) {
        auto *grid = new DashboardTelemetryGrid(copy_.vietnamese);
        QList<QList<double>> ranges; QStringList labels;
        for (const auto &run : history) {
            const auto b = run.value("benchmark").toObject();
            ranges.append({observed(b.value("minMs")), observed(b.value("medianMs")), observed(b.value("p95Ms")), observed(b.value("maxMs"))});
            labels.append(run.value("completedAt").toString() + " · " + run.value("revision").toString().left(12));
        }
        grid->addRanges(copy_("Latency range by run · min / p50 / p95 / max (ms)", "Biên độ theo lượt · min / p50 / p95 / max (ms)"), ranges, labels);
        const auto series = [&](const QString &title, const QString &key, const QString &unit, const QString &style, bool resource = false, double scale = 1.0) {
            DashboardMetricSeries values{title, unit, {}, labels, {}, {}};
            values.observationTitle = copy_("Saved run number (oldest to newest)", "Số thứ tự lượt đã lưu (cũ đến mới)");
            for (const auto &run : history) {
                auto object = run.value("benchmark").toObject();
                if (resource) object = object.value("resources").toObject();
                values.values.append(observed(object.value(key), scale));
            }
            grid->addSeries(values, style);
        };
        for (const auto &[key, title] : Fields{{"meanMs", copy_("Average duration", "Thời gian trung bình")}, {"medianMs", "p50"}, {"p95Ms", "p95"}, {"p99Ms", "p99"},
            {"maxMs", copy_("Maximum", "Lớn nhất")}, {"standardDeviationMs", copy_("Standard deviation", "Độ lệch chuẩn")}}) series(title, key, "ms", "step");
        series(copy_("Throughput", "Thông lượng"), "throughput", history.first().value("benchmark").toObject().value("throughputUnit").toString(), "area");
        series(copy_("Variation coefficient", "Hệ số biến thiên"), "coefficientVariationPercent", "%", "line");
        series(copy_("Average CPU time", "Thời gian CPU trung bình"), "meanCpuMs", "ms", "step", true);
        series(copy_("Maximum CPU time", "Thời gian CPU tối đa"), "maxCpuMs", "ms", "line", true);
        series(copy_("CPU utilization per core", "Mức sử dụng CPU theo một lõi"), "cpuOneCorePercent", "%", "area", true);
        series(copy_("Peak memory", "Bộ nhớ đỉnh"), "peakMemoryBytes", "MiB", "area", true, 1.0 / (1024 * 1024));
        if (grid->isEmpty()) { delete grid; return nullptr; }
        return grid;
    }

    QStringList resourceLines(const QJsonObject &resources)
    {
        QStringList lines;
        const auto cpu = resources.value("totalCpuMs");
        const auto utilization = resources.value("cpuOneCorePercent");
        const auto memory = resources.value("peakMemoryBytes");
        if (cpu.isDouble())
            lines << copy_("Total CPU time %1 ms", "Tổng thời gian CPU %1 ms").arg(cpu.toDouble());
        const auto averageCpu = resources.value("meanCpuMs"), maxCpu = resources.value("maxCpuMs");
        if (averageCpu.isDouble()) lines << copy_("Average CPU time %1 ms", "Thời gian CPU trung bình %1 ms").arg(averageCpu.toDouble());
        if (maxCpu.isDouble()) lines << copy_("Maximum CPU time %1 ms", "Thời gian CPU tối đa %1 ms").arg(maxCpu.toDouble());
        if (utilization.isDouble())
            lines << copy_("CPU usage %1% of one core", "Sử dụng CPU %1% của một lõi").arg(utilization.toDouble());
        if (memory.isDouble()) {
            const auto kind = resources.value("memoryKind").toString();
            const auto scope = kind == "linux-max-child-rss"
                ? copy_("largest child RSS", "RSS lớn nhất của tiến trình con")
                : kind == "windows-job-peak-commit"
                ? copy_("peak job committed memory", "bộ nhớ commit đỉnh của job") : kind;
            lines << copy_("Peak memory %1 MiB (%2)", "Bộ nhớ đỉnh %1 MiB (%2)")
                .arg(memory.toDouble() / (1024.0 * 1024.0), 0, 'f', 2).arg(scope);
        }
        return lines;
    }

    void showMeasurement(QVBoxLayout *layout, const QJsonObject &measurement, bool inlinePlot = false) {
        while (auto *item = layout->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        if (measurement.isEmpty()) return;

        const Fields statistics{{"minMs", copy_("Minimum", "Nhỏ nhất")},
                                {"meanMs", copy_("Mean", "Trung bình")},
                                {"medianMs", "p50"},
                                {"p90Ms", "p90"},
                                {"p95Ms", "p95"},
                                {"p99Ms", "p99"},
                                {"maxMs", copy_("Maximum", "Lớn nhất")},
                                {"rangeMs", copy_("Range", "Khoảng biến thiên")},
                                {"standardDeviationMs", copy_("Standard deviation", "Độ lệch chuẩn")},
                                {"totalMs", copy_("Total measured time", "Tổng thời gian đo")}};
        QStringList values;
        auto *metrics = inlinePlot ? new QWidget : nullptr;
        auto *metricRow = metrics ? new DashboardControlRow(metrics) : nullptr;
        if (metricRow) metricRow->setContentsMargins(0, 0, 0, 0);
        for (const auto &[key, title] : statistics) {
            const auto value = measurement.value(key);
            if (!value.isDouble()) continue;
            const auto duration = QString::number(value.toDouble(), 'g', 8) + " ms";
            if (metricRow) {
                auto *tile = new QFrame;
                tile->setObjectName("benchmarkMetric");
                auto *tileLayout = new QVBoxLayout(tile);
                tileLayout->setContentsMargins(10, 7, 10, 7);
                tileLayout->setSpacing(2);
                tileLayout->addWidget(caption(title));
                tileLayout->addWidget(caption(duration, "panelTitle"));
                metricRow->addWidget(tile, 1);
            } else {
                values << title + " " + duration;
            }
        }
        if (metricRow && metricRow->count()) layout->addWidget(metrics);
        else delete metrics;
        const auto variation = measurement.value("coefficientVariationPercent");
        if (variation.isDouble())
            values << copy_("Coefficient of variation %1%", "Hệ số biến thiên %1%").arg(variation.toDouble());
        const auto variance = measurement.value("varianceMs2");
        if (variance.isDouble())
            values << copy_("Variance %1 ms²", "Phương sai %1 ms²").arg(variance.toDouble());
        const auto throughput = measurement.value("throughput").toDouble(-1);
        const auto throughputUnit = measurement.value("throughputUnit").toString();
        if (throughput >= 0 && !throughputUnit.isEmpty())
            values << copy_("Throughput %1 %2", "Thông lượng %1 %2").arg(throughput).arg(throughputUnit);
        values += resourceLines(measurement.value("resources").toObject());
        if (!values.isEmpty()) layout->addWidget(caption(values.join("  ·  ")));
        QStringList settings;
        const auto addCount = [&](const char *key, const QString &title) {
            const auto value = measurement.value(key);
            if (value.isDouble()) settings << title.arg(value.toInt());
        };
        addCount("warmupCount", copy_("%1 warm-up runs", "%1 lượt khởi động"));
        addCount("sampleCount", copy_("%1 measured samples", "%1 mẫu đã đo"));
        if (!settings.isEmpty()) layout->addWidget(caption(settings.join("  ·  ")));

        const auto samples = measurement.value("samplesMs").toArray();
        const bool validSamples = !samples.isEmpty() && std::all_of(samples.begin(), samples.end(), [](const auto &value) {
            return value.isDouble() && std::isfinite(value.toDouble()) && value.toDouble() >= 0;
        });
        if (validSamples) {
            auto *details = new QPushButton(copy_("Inspect %1 recorded samples", "Xem %1 mẫu đã ghi").arg(samples.size()));
            details->setObjectName("benchmarkInspectSamples");
            connect(details, &QPushButton::clicked, this, [this, details, samples] { inspectSamples(details, samples); });
            layout->addWidget(details, 0, Qt::AlignLeft);
        } else if (!values.isEmpty()) {
            layout->addWidget(caption(copy_("Individual sample values are unavailable in this report.",
                                           "Báo cáo không có giá trị của từng mẫu.")));
        }
    }

    void invalidate() {
        if (explorer_) {
            fingerprint_.clear();
            previewBlocker_.clear();
            showRecovery({});
            updateTestingContext();
            showTestingOverview();
            showTestingResult();
            setOperationStatus(State::Idle, {});
            controls();
            return;
        }
        const auto repo = QFileInfo(repository_->text()).fileName();
        repositoryName_->setText(repo.isEmpty() ? copy_("Select a repository", "Chọn kho mã") : repo);
        repositoryName_->setToolTip(repository_->text());
        benchmarkPreview_->hide();
        const auto profile = QFileInfo(productProfile_->text()).fileName();
        const auto revision = revision_->text().trimmed();
        QStringList context;
        if (!revision.isEmpty()) context << revision.left(12);
        if (!profile.isEmpty()) context << profile;
        else if (!engine_->text().isEmpty()) context << copy_("Rust compiler available", "Có trình biên dịch Rust");
        else context << copy_("Compiler or reviewed profile required", "Cần trình biên dịch hoặc hồ sơ đã rà soát");
        context_->setText(context.join("  ·  "));
        context_->setToolTip(QStringList{repository_->text(), revision, engine_->text(), productProfile_->text()}.join(QChar(10)));
        showRecovery({});
        showMeasurement(samples_, {});
        setBenchmarkOutput({}, copy_("Open Configuration to choose and preview a workload.",
                                     "Mở Cấu hình để chọn và xem trước tác vụ đo."));
        fingerprint_.clear();
        summary_->hide();
        status_->setText(copy_("Discover or preview the selected software operation.",
                               "Dò công cụ hoặc xem trước thao tác phần mềm đã chọn."));
        controls();
    }

    void startWorkloadDiscovery() {
        if (pendingWorkload_.isEmpty() || busy_ || historyBusy_ || running_ || resolvingDiscoveryCompiler_) return;
        if (!isVisible() || discoveryKey(pendingWorkloadBinding_) != discoveryKey()) {
            pendingWorkload_.clear();
            return;
        }
        discoveringWorkload_ = std::exchange(pendingWorkload_, {});
        discoveringWorkloadKey_ = discoveryKey();
        discover();
    }

    void discover() {
        if (resolvingDiscoveryCompiler_ && engine_->text().trimmed().isEmpty()) {
            // A compiler arriving after discovery would invalidate the discovered capabilities.
            discoveryAfterCompiler_ = discoveryKey();
            controls();
            setOperationStatus(State::Loading, copy_("Checking the local compiler…", "Đang kiểm tra trình biên dịch cục bộ…"));
            return;
        }
        if (explorer_) {
            discoveryBusy_ = true;
            discoveryError_.clear();
            previewBlocker_.clear();
            updateTestingContext();
            updateExplorer();
        }
        if (backgroundDiscovery_ && discoveryGeneration_ == backgroundDiscoveryGeneration_) {
            foregroundDiscovery_ = true;
            busy_ = true;
            fingerprint_.clear();
            controls();
            setOperationStatus(State::Loading, copy_("Discovering capabilities…", "Đang dò khả năng kiểm tra…"));
            backgroundDiscovery_->setLoading(DashboardLoad::Foreground);
            return;
        }
        ++discoveryGeneration_;
        busy_ = true;
        fingerprint_.clear();
        controls();
        setOperationStatus(State::Loading, copy_("Discovering capabilities…", "Đang dò khả năng kiểm tra…"));
        submit("Discover", {}, [this](const auto &response, const auto &error) {
            busy_ = false;
            showCapabilities(response, error, true);
        });
    }

    void showCapabilities(const QJsonObject &response, const QString &error, bool showDetails) {
        const QSignalBlocker block(capabilities_);
        const auto previouslySelected = capabilities_->currentData();
        const auto requested = std::exchange(discoveringWorkload_, {});
        capabilities_->clear();
        const auto result = response.value("result").toObject();
        const bool success = error.isEmpty() && response.value("status") == "PASS";
        const bool focusRequested = !requested.isEmpty() && discoveringWorkloadKey_ == discoveryKey()
            && (QDir::cleanPath(QDir::fromNativeSeparators(result.value("repository").toString(target().repository)))
                == QDir::cleanPath(QDir::fromNativeSeparators(target().repository)))
            && (result.value("revision").toString(target().revision) == target().revision);
        QJsonObject focused;
        QStringList choices;
        QString firstBlocker;
        QJsonArray checks;
        for (const auto &item : result.value("capabilities").toArray()) {
            const auto capability = item.toObject();
            const auto id = capability.value("id").toString();
            const auto title = capability.value("label").toString(id);
            const auto kind = capability.value("kind").toString();
            const bool supportedKind = benchmark_ ? kind == "software-benchmark" : kind == "test" || kind == "analysis";
            if (supportedKind && capability.value("availability") == "AVAILABLE" && capability.value("integration") != "fixture")
                capabilities_->addItem(title, id);
            if (!supportedKind) continue;
            if (success && focusRequested && id == requested) focused = capability;
            if (explorer_) checks.append(capability);
            choices.append(title + "  ·  " + capability.value("availability").toVariant().toString());
            const auto reason = capability.value("reason").toString();
            if (!reason.isEmpty()) {
                choices.append(reason);
                if (firstBlocker.isEmpty() && capability.value("availability") == "BLOCKED")
                    firstBlocker = reason;
            }
        }
        const auto missingWorkload = copy_("The requested workload is no longer available in this discovery.",
                                           "Kết quả dò hiện tại không có tác vụ đã chọn.");
        if (explorer_) {
            const bool explicitDiscovery = std::exchange(discoveryBusy_, false);
            const auto previous = selectedCheck_;
            discoveryError_ = success ? QString{} : responseMessage(response, error);
            if (success) {
                discoveryObserved_ = true;
                testingCapabilities_ = checks;
                if (!focused.isEmpty()) {
                    focusedCheck_ = selectedCheck_ = requested;
                    testDetailTabs_->setCurrentIndex(0);
                }
                const auto selected = std::find_if(checks.constBegin(), checks.constEnd(), [this](const auto &entry) {
                    return entry.toObject().value("id") == selectedCheck_;
                });
                if (selected == checks.constEnd()) {
                    selectedCheck_ = capabilities_->count() ? capabilities_->itemData(0).toString()
                        : checks.isEmpty() ? QString{} : checks.first().toObject().value("id").toString();
                }
            }
            capabilities_->setCurrentIndex(capabilities_->findData(selectedCheck_));
            updateTestingContext();
            updateExplorer();
            if (!focused.isEmpty() && explorer_->currentItem()) explorer_->scrollToItem(explorer_->currentItem());
            showTestingOverview();
            if (previous != selectedCheck_) showTestingResult();
            if (explicitDiscovery || showDetails) {
                showRecovery(capabilities_->count() ? QString{} : recoveryRoute());
                if (success && !requested.isEmpty() && focused.isEmpty()) setOperationStatus(State::Error, missingWorkload);
                else setOperationStatus(success ? State::Idle : State::Error, discoveryError_);
            }
            controls();
            return;
        }
        if (!requested.isEmpty()) capabilities_->setCurrentIndex(focused.isEmpty() ? -1 : capabilities_->findData(requested));
        else if (capabilities_->count()) capabilities_->setCurrentIndex(qMax(0, capabilities_->findData(previouslySelected)));
        if (showDetails) {
            status_->setText(error.isEmpty() && response.value("status") == "PASS"
                ? copy_("%1 runnable workloads found", "Tìm thấy %1 tác vụ có thể chạy").arg(capabilities_->count())
                : responseMessage(response, error));
            if (!capabilities_->count() && !firstBlocker.isEmpty()) status_->setText(firstBlocker);
            lastCapabilityOutput_ = choices.join('\n');
            showMeasurement(samples_, {});
            summary_->hide();
            setBenchmarkOutput({}, lastCapabilityOutput_);
            showRecovery(capabilities_->count() ? QString{} : recoveryRoute());
            if (!focused.isEmpty()) {
                focusedCheck_ = requested;
                const auto title = focused.value("label").toString(requested);
                const auto availability = focused.value("availability").toString();
                const auto reason = focused.value("reason").toString();
                const auto caption = title + " · " + availabilityLabel(availability);
                status_->setText(caption);
                setBenchmarkOutput(focused, reason.isEmpty() ? caption : caption + '\n' + reason);
            } else if (!requested.isEmpty()) {
                const auto message = success ? missingWorkload : responseMessage(response, error);
                status_->setText(message);
                setBenchmarkOutput({}, message);
            }
        }
        controls();
    }

    void preview() {
        busy_ = true;
        fingerprint_.clear();
        if (explorer_) {
            previewBlocker_.clear();
            showTestingOverview();
        }
        controls();
        setOperationStatus(State::Loading, copy_("Preparing command preview…", "Đang chuẩn bị bản xem trước lệnh…"));
        submit("Preview", {{"checkId", capabilities_->currentData().toString()}}, [this](const auto &response, const auto &error) {
            busy_ = false;
            const auto result = response.value("result").toObject();
            const bool ready = error.isEmpty() && response.value("status") == "PASS";
            showRecovery(ready ? QString{} : recoveryRoute());
            if (ready)
                fingerprint_ = result.value("fingerprint").toString();
            setOperationStatus(!fingerprint_.isEmpty() ? State::Success : State::Error,
                !fingerprint_.isEmpty() ? copy_("Command preview ready", "Đã có bản xem trước lệnh")
                                        : responseMessage(response, error));
            if (testDetailTabs_) {
                setTestingDiagnostics(result, status_->text());
                if (response.value("status") == "BLOCKED") previewBlocker_ = responseMessage(response, error);
                showTestingOverview();
                testDetailTabs_->setCurrentIndex(previewBlocker_.isEmpty() ? 2 : 0);
                updateExplorer();
            } else {
                benchmarkPreview_->setPlainText(ready ? pretty(result) : QString{});
                benchmarkPreview_->setVisible(ready);
                showBenchmarkPreview(result);
                tabs_->setCurrentIndex(0);
            }
            controls();
        });
    }

    void run() {
        QWidget *owner = benchmark_ ? static_cast<QWidget *>(configurationDialog_) : this;
        if (fingerprint_.isEmpty() || QMessageBox::question(owner, copy_("Authorize this run?", "Cho phép lượt chạy này?"),
                copy_("Run the exact previewed commands in a contained local process?",
                      "Chạy đúng các lệnh đã xem trước trong tiến trình cục bộ được giám sát?"),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
            return;
        }
        preferences_.setValue("verificationRustc", engine_->text().trimmed());
        preferences_.setValue("verificationProductProfile", productProfile_->text().trimmed());
        preferences_.sync();
        runId_ = QUuid::createUuid().toString(QUuid::Id128);
        setRunLogPath({});
        running_ = true;
        cancellable_ = false;
        controls();
        if (benchmark_) {
            benchmarkPreview_->hide();
            configurationDialog_->accept();
            status_->setText(copy_("Running…", "Đang chạy…"));
            setBenchmarkOutput({}, status_->text());
        }
        else setOperationStatus(State::Loading, copy_("Starting verification…", "Đang khởi động kiểm chứng…"));
        tabs_->setCurrentIndex(0);
        showMeasurement(samples_, {});
        if (explorer_) {
            activeTestState_ = "STARTING";
            testDetailTabs_->setCurrentIndex(1);
            showTestingOverview();
            showTestingResult(false);
            updateExplorer();
        }
        elapsed_.start();
        monitor_.start();
        submit("Run", {{"checkId", capabilities_->currentData().toString()}, {"fingerprint", fingerprint_},
                       {"authorized", true}, {"runId", runId_}},
               [this](const auto &response, const auto &error) {
            monitor_.stop();
            running_ = false;
            cancelPending_ = false;
            fingerprint_.clear();
            const auto verdict = response.value("status").toString();
            setOperationStatus(verdict == "PASS" ? State::Success : verdict == "CANCELLED" ? State::Cancelled : State::Error,
                               responseMessage(response, error));
            showRecovery(response.value("status") == "BLOCKED" ? recoveryRoute() : QString{});
            const auto result = response.value("result").toObject();
            const auto benchmark = result.value("benchmark").toObject();
            if (explorer_) {
                const auto checkTitle = capabilities_->currentText();
                testResults_.insert(selectedCheck_, {verdict.isEmpty() ? QStringLiteral("ERROR") : verdict,
                                                     status_->text(), runId_, result});
                showTestingOverview();
                showTestingResult();
                updateExplorer();
                historyObserved_ = false;
                if (runFinished) runFinished(response.value("status").toString("FAIL"), checkTitle, runId_);
                controls();
                return;
            }
            showResult(samples_, result);
            const auto counts = result.value("counts").toObject();
            QStringList measures;
            if (counts.value("total").isDouble()) {
                measures << copy_("%1 passed · %2 failed · %3 total", "%1 đạt · %2 lỗi · %3 tổng cộng")
                    .arg(counts.value("passed").toInt()).arg(counts.value("failed").toInt()).arg(counts.value("total").toInt());
            }
            if (benchmark.value("medianMs").isDouble()) {
                measures << copy_("Median %1 ms · %2 measured samples", "Trung vị %1 ms · %2 mẫu đã đo")
                    .arg(benchmark.value("medianMs").toDouble(), 0, 'f', 3).arg(benchmark.value("sampleCount").toInt());
            }
            const auto report = result.value("reportPath").toString();
            if (!report.isEmpty())
                measures << copy_("Saved report", "Báo cáo đã lưu") + "  ·  " + report;
            summary_->setText(measures.join(QChar(10)));
            summary_->setVisible(!measures.isEmpty());
            setBenchmarkOutput(result, status_->text());
            if (runFinished) runFinished(response.value("status").toString("FAIL"), capabilities_->currentText(), runId_);
            controls();
        });
    }

    void observe() {
        if (!running_ || statusPending_ || cancelPending_)
            return;
        statusPending_ = true;
        const auto id = runId_;
        submit("Status", {{"runId", id}}, [this, id](const auto &response, const auto &) {
            statusPending_ = false;
            if (!running_ || cancelPending_ || runId_ != id)
                return;
            const auto result = response.value("result").toObject();
            if (!result.value("logPath").toString().isEmpty()) setRunLogPath(result);
            const auto state = result.value("state").toString();
            if (!state.isEmpty()) {
                cancellable_ = state.compare("running", Qt::CaseInsensitive) == 0;
                if (explorer_) {
                    const QString observed = cancellable_ ? "RUNNING" : "FINISHING";
                    if (activeTestState_ != observed) {
                        activeTestState_ = observed;
                        showTestingOverview();
                        updateExplorer();
                    }
                }
                QString message = copy_("Run %1 · %2 · %3 s", "Lượt chạy %1 · %2 · %3 giây")
                    .arg(id.left(8), state).arg(elapsed_.elapsed() / 1000);
                if (result.value("totalSteps").isDouble())
                    message += copy_(" · %1/%2 steps", " · %1/%2 bước").arg(result.value("completedSteps").toInt()).arg(result.value("totalSteps").toInt());
                const auto progress = result.value("benchmarkProgress").toObject();
                if (progress.value("plannedSamples").isDouble())
                    message += copy_(" · %1/%2 measured samples", " · %1/%2 mẫu đo").arg(progress.value("completedSamples").toInt()).arg(progress.value("plannedSamples").toInt());
                if (!result.value("step").toString().isEmpty()) message += " · " + result.value("step").toString();
                setOperationStatus(State::Loading, message);
                controls();
            }
        }, DashboardLoad::Background);
    }

    void cancel() {
        cancelPending_ = true;
        if (explorer_) {
            activeTestState_ = "CANCELLING";
            showTestingOverview();
            updateExplorer();
        }
        controls();
        setOperationStatus(State::Loading, copy_("Requesting cancellation…", "Đang yêu cầu hủy…"));
        submit("Cancel", {{"runId", runId_}}, [this](const auto &response, const auto &error) {
            if (!running_)
                return;
            const auto state = response.value("result").toObject().value("state").toString();
            if (state.compare("Cancelling", Qt::CaseInsensitive) != 0) {
                cancelPending_ = false;
                if (explorer_) {
                    activeTestState_ = cancellable_ ? "RUNNING" : "FINISHING";
                    showTestingOverview();
                    updateExplorer();
                }
                setOperationStatus(State::Error, responseMessage(response, error));
                controls();
            } else {
                setOperationStatus(State::Loading, copy_("Cancellation requested. Waiting for process cleanup.",
                                                         "Đã yêu cầu hủy. Đang chờ dọn tiến trình."));
            }
        });
    }

    void resetHistoryDetails() {
        showMeasurement(historySamples_, {});
        if (reportDetails_) reportDetails_->hide();
        if (historyRun_->count())
            historyOutput_->setPlainText(copy_("Select a run to inspect.", "Chọn một lượt chạy để xem kết quả."));
        else
            historyOutput_->setPlainText(history_.isEmpty()
                ? copy_("No saved runs for this operation.", "Chưa có lượt chạy nào được lưu cho thao tác này.")
                : copy_("No recent runs match the filter.", "Không có lượt chạy gần đây khớp với bộ lọc."));
    }

    void addHistoryRun(QComboBox *list, const QJsonObject &run) {
        const auto id = run.value("runId").toString();
        const auto title = QString("%1  ·  %2  ·  %3").arg(
            run.value("status").toString(), run.value("checkId").toString(), id.left(8));
        list->addItem(title, id);
        list->setItemData(list->count() - 1, id + '\n' + run.value("revision").toString(), Qt::ToolTipRole);
    }

    void updateHistoryRuns() {
        const QSignalBlocker block(historyRun_);
        const auto previous = historyRun_->currentData().toString();
        const auto filter = historySearch_->text().trimmed();
        const auto verdict = reportStatusFilter_ ? reportStatusFilter_->currentData().toString() : QString{};
        historyRun_->clear();
        for (const auto &run : history_) {
            const auto status = reportsTable_ ? reportStatus(run) : run.value("status").toString();
            QStringList searchable{status, run.value("checkId").toString(), run.value("revision").toString(), run.value("runId").toString()};
            if (reportsTable_) searchable.append(testStatus(status));
            if (searchable.join(' ').contains(filter, Qt::CaseInsensitive) && (verdict.isEmpty() || status == verdict))
                addHistoryRun(historyRun_, run);
        }
        const auto index = historyRun_->findData(selectedHistoryRun_);
        historyRun_->setCurrentIndex(reportsTable_ ? index : qMax(0, index));
        if (reportsTable_ && index < 0) selectedHistoryRun_.clear();
        if (historyRun_->currentData().toString() != previous || previous.isEmpty())
            resetHistoryDetails();
        if (reportsTable_) updateTestingReportRows();
        controls();
    }

    void replaceHistory(const QJsonArray &entries) {
        if (historyPayload_ == entries) return;
        historyPayload_ = entries;
        history_.clear();
        for (const auto &item : entries) {
            const auto run = item.toObject();
            const bool measurement = run.value("kind") == "software-benchmark" || run.value("checkId") == "rust-benchmark"
                || !run.value("benchmark").toObject().isEmpty();
            if (!run.value("runId").toString().isEmpty() && measurement == benchmark_)
                history_.append(run);
        }
        if (compareBase_) {
            const QSignalBlocker block(compareBase_);
            const auto baseline = compareBase_->currentData();
            compareBase_->clear();
            for (const auto &run : history_)
                addHistoryRun(compareBase_, run);
            const auto index = compareBase_->findData(baseline);
            compareBase_->setCurrentIndex(index >= 0 ? index : 0);
        }
        updateHistoryRuns();
    }

    void historyAction(const QString &action, QJsonObject request = {}) {
        if (historyBusy_ || (reportsTable_ && action != "History" && historyRun_->currentData().toString().isEmpty())) return;
        if (action == "History") ++historyGeneration_;
        historyBusy_ = true;
        readingHistoryList_ = action == "History";
        if (reportsTable_ && readingHistoryList_) {
            historyError_.clear();
            updateTestingReportsView();
        }
        historyStatus_->setStatus(reportsTable_ && action == "History" && !history_.isEmpty() ? State::Refreshing : State::Loading,
            action == "History" ? copy_("Reading run history…", "Đang đọc lịch sử lượt chạy…")
                                 : copy_("Reading report evidence…", "Đang đọc bằng chứng báo cáo…"),
            action == "History" && history_.isEmpty() && (reportsTable_ || historyOutput_->toPlainText().isEmpty()));
        controls();
        if (action != "History")
            request.insert("runId", historyRun_->currentData().toString());
        submit(action, request, [this, action](const auto &response, const auto &error) {
            const auto result = response.value("result").toObject();
            const bool passed = response.value("status") == "PASS";
            historyStatus_->setStatus(!passed ? DashboardStatus::State::Error
                : action == "History" && result.value("runs").toArray().isEmpty() ? DashboardStatus::State::Empty
                : DashboardStatus::State::Success, responseMessage(response, error));
            if (action == "History" && response.value("status") == "PASS") {
                historyObserved_ = true;
                const auto runs = result.value("runs").toArray();
                if (reportsTable_ && historyPayload_ == runs) updateHistoryRuns();
                else replaceHistory(runs);
            } else if (reportsTable_ && action == "History") {
                historyError_ = responseMessage(response, error);
            } else if (action == "Export" && response.value("status") == "PASS") {
                const auto report = result.value("report").toObject();
                const auto id = historyRun_->currentData().toString();
                const auto source = std::find_if(history_.cbegin(), history_.cend(), [&id](const auto &run) {
                    return run.value("runId") == id;
                });
                if (id.isEmpty() || report.value("runId") != id) {
                    historyStatus_->setStatus(DashboardStatus::State::Error,
                        copy_("The selected report could not be read.", "Không thể đọc báo cáo đã chọn."));
                    historyBusy_ = false;
                    controls();
                    return;
                }
                const auto path = chooseReportExportPath(this, copy_("Export report", "Xuất báo cáo"),
                    copy_("JSON reports (*.json)", "Báo cáo JSON (*.json)"), "json");
                if (path.isEmpty()) {
                    historyStatus_->setStatus(DashboardStatus::State::Idle, copy_("Export cancelled.", "Đã hủy xuất báo cáo."));
                } else if (QFileInfo(path).suffix().compare("json", Qt::CaseInsensitive) != 0 ||
                           (source != history_.cend() && reportExportOverwritesSource(path, source->value("reportPath").toString()))) {
                    historyStatus_->setStatus(DashboardStatus::State::Error,
                        copy_("Choose a different JSON file from the source report.", "Hãy chọn tệp JSON khác với báo cáo gốc."));
                } else {
                    QSaveFile file(path);
                    const auto contents = QJsonDocument(report).toJson();
                    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit())
                        historyStatus_->setStatus(DashboardStatus::State::Error,
                            copy_("The report could not be exported.", "Không thể xuất báo cáo."));
                    else
                        historyStatus_->setStatus(DashboardStatus::State::Success, copy_("Report exported.", "Đã xuất báo cáo."));
                }
            } else {
                showResult(historySamples_, result);
                historyOutput_->setPlainText(result.isEmpty() ? historyStatus_->text() : pretty(result));
                if (reportDetails_ && action == "Status") {
                    if (passed) historyStatus_->setStatus(State::Success, copy_("Report evidence loaded.", "Đã tải bằng chứng báo cáo."));
                    showTestingReport(result);
                }
            }
            historyBusy_ = false;
            if (reportsTable_ && action == "History") updateTestingHistoryStatus();
            controls();
        });
    }

    DashboardConnection source_;
    Copy copy_;
    QHash<QString, QString> translations_;
    bool benchmark_;
    QSettings &preferences_;
    QTimer monitor_;
    QElapsedTimer elapsed_;
    QString fingerprint_;
    QString runId_;
    QString runLogPath_;
    QPushButton *liveLogs_ = nullptr;
    QString selectedHistoryRun_;
    QList<QJsonObject> history_;
    QJsonArray historyPayload_;
    QString lastCapabilityOutput_;
    struct TestingRun {
        QString verdict, message, runId;
        QJsonObject result;
    };
    QHash<QString, TestingRun> testResults_;
    QJsonArray testingCapabilities_;
    QString selectedCheck_, discoveryError_, activeTestState_, previewBlocker_, historyError_;
    WorkspaceRepository pendingWorkloadBinding_;
    QString pendingWorkload_, discoveringWorkload_, discoveringWorkloadKey_, focusedCheck_;
    bool discoveryBusy_ = false;
    bool discoveryObserved_ = false;
    bool historyObserved_ = false;
    bool readingHistoryList_ = false;
    WorkspaceRepository deferredRepository_;
    bool registryContext_ = false;
    bool backgroundDiscovering_ = false;
    bool resolvingDiscoveryCompiler_ = false;
    std::optional<QString> discoveryAfterCompiler_;
    bool foregroundDiscovery_ = false;
    unsigned backgroundDiscoveryGeneration_ = 0;
    QPointer<DashboardProcess> backgroundDiscovery_;
    unsigned discoveryGeneration_ = 0;
    unsigned historyGeneration_ = 0;
    bool busy_ = false;
    bool historyBusy_ = false;
    bool running_ = false;
    bool cancelPending_ = false;
    bool cancellable_ = false;
    bool statusPending_ = false;
    QComboBox *repositoryChoices_ = nullptr, *engineChoices_ = nullptr, *profileChoices_ = nullptr;
    DashboardRevisionPicker *revisionChoices_ = nullptr;
    QLabel *configurationChoicesStatus_ = nullptr;
    QTimer configurationChoicesTimer_;
    unsigned configurationChoicesGeneration_ = 0;
    QString configurationChoicesRepository_;
    QJsonArray scannedProfiles_;
    QLineEdit *repository_ = nullptr;
    QLineEdit *revision_ = nullptr;
    QLineEdit *engine_ = nullptr;
    QLineEdit *productProfile_ = nullptr;
    QLineEdit *historySearch_ = nullptr;
    QComboBox *capabilities_ = nullptr;
    QComboBox *historyRun_ = nullptr;
    QComboBox *compareBase_ = nullptr;
    QLabel *status_ = nullptr;
    QPlainTextEdit *output_ = nullptr;
    QLabel *benchmarkMessage_ = nullptr;
    QToolButton *benchmarkDetails_ = nullptr;
    QPlainTextEdit *benchmarkPreview_ = nullptr;
    QPlainTextEdit *historyOutput_ = nullptr;
    DashboardStatus *historyStatus_ = nullptr;
    QLabel *context_ = nullptr;
    QLabel *repositoryName_ = nullptr;
    TestingBadge *readinessBadge_ = nullptr;
    QSplitter *testingSplit_ = nullptr;
    QSplitter *reportSplit_ = nullptr;
    QDialog *configurationDialog_ = nullptr;
    QTabWidget *testDetailTabs_ = nullptr;
    QListWidget *explorer_ = nullptr;
    QLineEdit *testSearch_ = nullptr;
    QComboBox *testAvailability_ = nullptr, *testCategory_ = nullptr, *testIntegration_ = nullptr, *reportStatusFilter_ = nullptr;
    QLabel *testTitle_ = nullptr, *testPrerequisites_ = nullptr, *testReason_ = nullptr;
    TestingBadge *testAvailabilityBadge_ = nullptr, *testResultBadge_ = nullptr;
    TestingWarning *testWarning_ = nullptr;
    QLabel *testBlocker_ = nullptr, *testBlockerHelp_ = nullptr;
    QLabel *testNextStep_ = nullptr, *resultState_ = nullptr;
    std::array<QLabel *, 4> resultCounts_{};
    TestingOutcomeBar *resultBar_ = nullptr;
    QLabel *resultLegend_ = nullptr;
    QVBoxLayout *resultTelemetry_ = nullptr;
    QComboBox *logMode_ = nullptr;
    QLineEdit *logSearch_ = nullptr;
    QStackedWidget *logStack_ = nullptr;
    QPlainTextEdit *logExcerpt_ = nullptr;
    QLabel *logNotice_ = nullptr;
    QPushButton *logFind_ = nullptr, *logCopy_ = nullptr;
    QHash<QString, QString> logExcerpts_;
    DashboardStatus *explorerStatus_ = nullptr;
    QPushButton *resultReport_ = nullptr;
    QTableWidget *reportsTable_ = nullptr;
    QFrame *reportDetails_ = nullptr;
    QStackedWidget *explorerStack_ = nullptr, *reportsStack_ = nullptr;
    QWidget *explorerEmpty_ = nullptr, *reportsEmpty_ = nullptr;
    QLabel *explorerEmptyTitle_ = nullptr, *explorerEmptyText_ = nullptr;
    QLabel *reportsEmptyTitle_ = nullptr, *reportsEmptyText_ = nullptr;
    QPushButton *clearReportFilters_ = nullptr;
    QPushButton *recovery_ = nullptr;
    QString recoveryRoute_;
    QTabWidget *tabs_ = nullptr;
    QLabel *summary_ = nullptr;
    QVBoxLayout *samples_ = nullptr;
    QVBoxLayout *historySamples_ = nullptr;
    QPushButton *discover_ = nullptr;
    QPushButton *preview_ = nullptr;
    QPushButton *run_ = nullptr;
    QPushButton *cancel_ = nullptr;
    QPushButton *historyLoad_ = nullptr;
    QPushButton *historyOpen_ = nullptr;
    QPushButton *historyWrite_ = nullptr;
    QPushButton *compare_ = nullptr;
    QPushButton *trend_ = nullptr;
};

} // namespace

QString chooseReportExportPath(QWidget *owner, const QString &title, const QString &filter, const QString &suffix)
{
    QFileDialog dialog(owner, title, {}, filter);
    dialog.setObjectName("reportExportPath");
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(suffix);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return {};
    return dialog.selectedFiles().first();
}

bool reportExportOverwritesSource(const QString &destination, const QString &reportPath)
{
    const auto resolved = QFileInfo(destination).canonicalFilePath();
    if (reportPath.isEmpty()) {
        const QFileInfo file(resolved.isEmpty() ? destination : resolved);
        static const QRegularExpression runId(QStringLiteral("\\A[a-fA-F0-9]{32}\\z"));
        return file.fileName().compare("report.json", Qt::CaseInsensitive) == 0 && runId.match(file.dir().dirName()).hasMatch();
    }
    return !resolved.isEmpty() && resolved.compare(QFileInfo(reportPath).canonicalFilePath(), Qt::CaseInsensitive) == 0;
}

DashboardProcess *requestVerification(QWidget *owner, const DashboardConnection &source, const DashboardConnection &target,
                                      bool vietnamese, const QString &action, const QJsonObject &request, WorkspaceReply reply,
                                      DashboardLoad loading)
{
    return invoke(owner, source, Copy{vietnamese}, Workflow::verification, action, request, {}, std::move(reply), target, {}, loading);
}

VerificationWorkspace *makeVerificationWorkspace(const DashboardConnection &connection, bool vietnamese, bool benchmark,
                                                  QSettings &preferences, QWidget *parent)
{
    return new VerificationPage(connection, Copy{vietnamese}, benchmark, preferences, parent);
}
