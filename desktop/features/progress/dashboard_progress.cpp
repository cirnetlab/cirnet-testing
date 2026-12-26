#include "workflow_controls.h"

namespace {
constexpr int timelineDate = Qt::UserRole + 1;
constexpr int timelineTime = Qt::UserRole + 2;
constexpr int timelineSummary = Qt::UserRole + 3;
constexpr int timelineMetadata = Qt::UserRole + 4;
constexpr int timelineStatus = Qt::UserRole + 5;

class ProgressRows final : public QStyledItemDelegate {
public:
    explicit ProgressRows(QListWidget *view) : QStyledItemDelegate(view), view_(view) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const int line = option.fontMetrics.lineSpacing();
        if (index.data(timelineDate).isValid()) return {1, line + 15};
        const auto title = titleLines(index, option.font, view_->viewport()->width() - 28);
        const int context = index.data(timelineMetadata).toString().isEmpty() ? 0 : line + 3;
        return {1, line * (1 + int(title.size())) + context + 22};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto palette = option.widget ? option.widget->window()->palette() : option.palette;
        const auto ink = palette.color(QPalette::Text);
        const auto accent = palette.color(QPalette::Highlight);
        const auto muted = palette.color(QPalette::WindowText);
        const auto border = palette.color(QPalette::Mid);
        const auto area = option.rect.adjusted(5, 0, -5, 0);
        painter->save();
        painter->setClipRect(option.rect);
        painter->setRenderHint(QPainter::Antialiasing);
        if (index.data(timelineDate).isValid()) {
            auto font = option.font;
            font.setWeight(QFont::DemiBold);
            painter->setFont(font);
            painter->setPen(muted);
            painter->drawText(area.adjusted(5, 0, -5, 0), Qt::AlignVCenter | Qt::AlignLeft,
                              option.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString(),
                                                            Qt::ElideRight, area.width() - 10));
            painter->restore();
            return;
        }

        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool focused = option.state.testFlag(QStyle::State_HasFocus);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        const auto row = index.data(Qt::UserRole).toJsonObject();
        const auto state = row.value("entry").toObject().value("status").toString();
        const auto dark = palette.color(QPalette::Base).lightness() < 128;
        const auto statusColor = state == "verified" ? accent
            : state == "blocked" ? QColor(dark ? "#ffb4a9" : "#a63829") : muted;
        const auto card = area.adjusted(0, 2, 0, -2);
        if (selected || hovered || focused) {
            auto fill = accent;
            fill.setAlpha(selected ? 34 : 16);
            painter->setPen(focused ? QPen(accent) : QPen(Qt::NoPen));
            painter->setBrush(fill);
            painter->drawRoundedRect(card, 6, 6);
        } else {
            painter->setPen(border);
            painter->drawLine(card.bottomLeft() + QPoint(7, 0), card.bottomRight() - QPoint(7, 0));
        }

        const auto &metrics = option.fontMetrics;
        const int line = metrics.lineSpacing();
        const QRect text(card.left() + 9, card.top() + 7, qMax(0, card.width() - 18), line);
        const auto glyph = row.contains("sourceLine") ? DashboardGlyph::Evidence : DashboardGlyph::History;
        dashboardOutlineIcon(glyph, selected ? accent : muted).paint(painter,
            QRect(text.left(), text.center().y() - 7, 14, 14));
        const auto time = index.data(timelineTime).toString();
        const auto status = index.data(timelineStatus).toString();
        const int timeStart = text.left() + 20;
        const int statusRoom = text.right() - timeStart - metrics.horizontalAdvance(time) - 8;
        painter->setFont(option.font);
        painter->setPen(muted);
        const auto caption = metrics.elidedText(status, Qt::ElideRight, qMax(0, statusRoom - 12));
        const int statusWidth = caption.isEmpty() ? 0 : metrics.horizontalAdvance(caption) + 12;
        painter->drawText(QRect(timeStart, text.top(), qMax(0, text.right() - timeStart - statusWidth), line),
                          Qt::AlignLeft | Qt::AlignVCenter, time);
        if (statusWidth > 0) {
            const QRect badge(text.right() - statusWidth, text.top(), statusWidth, line);
            auto fill = statusColor;
            fill.setAlpha(28);
            painter->setPen(Qt::NoPen);
            painter->setBrush(fill);
            painter->drawRoundedRect(badge, 6, 6);
            painter->setPen(statusColor);
            painter->drawText(badge, Qt::AlignCenter, caption);
        }

        auto font = option.font;
        font.setWeight(QFont::DemiBold);
        painter->setFont(font);
        painter->setPen(ink);
        auto title = text.translated(0, line + 4);
        for (const auto &part : titleLines(index, option.font, text.width())) {
            painter->drawText(title, Qt::AlignLeft | Qt::AlignVCenter, part);
            title.translate(0, line);
        }
        painter->setFont(option.font);
        painter->setPen(muted);
        painter->drawText(title.translated(0, 3), Qt::AlignLeft | Qt::AlignVCenter,
                          metrics.elidedText(index.data(timelineMetadata).toString(), Qt::ElideRight, text.width()));
        painter->restore();
    }

private:
    static QStringList titleLines(const QModelIndex &index, QFont font, int width)
    {
        const auto text = index.data(timelineSummary).toString();
        width = qMax(1, width);
        font.setWeight(QFont::DemiBold);
        const QFontMetrics metrics(font);
        if (metrics.horizontalAdvance(text) <= width) return {text};

        QTextLayout layout(text, font);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        auto first = layout.createLine();
        first.setLineWidth(width);
        layout.endLayout();
        const int consumed = first.textLength();
        return {text.left(consumed).trimmed(), metrics.elidedText(text.mid(consumed).trimmed(), Qt::ElideRight, width)};
    }

    QListWidget *view_;
};


class ProgressTimeZoneBox final : public DashboardComboBox {
protected:
    QString caption() const override
    {
        const auto id = currentData().toByteArray();
        const auto zone = id == "system" ? QTimeZone::systemTimeZone() : QTimeZone(id);
        if (!zone.isValid()) return DashboardComboBox::caption();
        const int seconds = zone.offsetFromUtc(QDateTime::currentDateTimeUtc());
        const int minutes = qAbs(seconds) / 60;
        return QStringLiteral("UTC%1%2:%3")
            .arg(seconds < 0 ? '-' : '+').arg(minutes / 60, 2, 10, QChar('0')).arg(minutes % 60, 2, 10, QChar('0'));
    }
};

class ProgressView final : public QWidget {
public:
    ProgressView(const DashboardConnection &connection, bool vietnamese, QSettings &preferences, QWidget *parent)
        : QWidget(parent), source_(connection), copy_{vietnamese, &translations_}, preferences_(preferences)
    {
        setObjectName("progressView");
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        buildTimeline();
        buildDetail();
        updateActivityIcons();
        QTimer::singleShot(0, this, [this] {
            refresh(isVisible() ? DashboardLoad::Foreground : DashboardLoad::Background, false);
        });
    }

    void retranslate(bool vietnamese)
    {
        if (copy_.vietnamese == vietnamese) return;
        copy_.vietnamese = vietnamese;
        translateControls(this, translations_, vietnamese);
        for (auto *filter : {repository_, plan_, period_, verdict_, zone_}) {
            const QSignalBlocker paused(filter);
            for (int i = 0; i < filter->count(); ++i) {
                const auto text = filter->itemText(i);
                filter->setItemText(i, vietnamese ? translations_.value(text, text) : translations_.key(text, text));
            }
        }
        updateModeCaptions();
        updateActivityIcons();
        fitToolbar();
        renderTimeline();
        if (!detail_.isEmpty()) rebuildDetail();
    }

    void focusPlan(const QString &plan, const QString &progress)
    {
        setSourceMode(false);
        pendingProgress_ = progress.isEmpty() ? QString{} : plan + '/' + progress;
        {
            const QSignalBlocker pauseRepository(repository_), pauseDate(period_), pauseStatus(verdict_),
                pauseSearch(search_), pausePlan(plan_);
            repository_->setCurrentIndex(0);
            modesState_[0].period = 0;
            period_->setCurrentIndex(0);
            verdict_->setCurrentIndex(0);
            search_->clear();
            if (plan_->findData(plan) < 0) plan_->addItem(plan, plan);
            plan_->setCurrentIndex(plan_->findData(plan));
        }
        renderTimeline();
        if (!loaded_ || !pendingProgress_.isEmpty())
            refresh(DashboardLoad::Foreground, !pendingProgress_.isEmpty());
    }

    void synchronize(const QString &basis)
    {
        if (basis.isEmpty() || basis == snapshotBasis_) return;
        if (reading_) {
            pendingBasis_ = basis;
            return;
        }
        refresh(DashboardLoad::Background, true);
    }

    std::function<void()> snapshotChanged;
    std::function<void(const QString &)> openPlan;

    void refreshWorkspace(DashboardLoad loading, bool force)
    {
        if (isVisible() && sourceMode() && force) loadSource(false);
        refresh(loading, force);
    }

    void refresh(DashboardLoad loading, bool force)
    {
        if (reading_) {
            if (loading == DashboardLoad::Foreground && force && readProcess_) {
                readProcess_->setLoading(DashboardLoad::Foreground);
                foregroundRead_ = true;
                if (!sourceMode()) refresh_->setEnabled(false);
                updateStatus();
            }
            return;
        }
        if (!force && observed_.isValid() && observed_.elapsed() < 60000) return;
        reading_ = true;
        foregroundRead_ = loading == DashboardLoad::Foreground;
        if (!sourceMode()) refresh_->setEnabled(!foregroundRead_);
        updateStatus();
        readProcess_ = invoke(this, source_, Copy{copy_.vietnamese}, Workflow::planning, "List", {}, {}, [this](const auto &reply, const auto &error) {
            reading_ = false;
            readProcess_.clear();
            observed_.start();
            refresh_->setEnabled(true);
            if (reply.value("status") != "PASS") {
                error_ = responseMessage(reply, error);
                updateStatus();
                return;
            }

            const auto snapshot = reply.value("result").toObject();
            const auto previousBasis = std::exchange(snapshotBasis_, snapshot.value("basis").toString());
            const auto expected = std::exchange(pendingBasis_, QString{});
            if (!expected.isEmpty() && expected != snapshotBasis_) {
                refresh(DashboardLoad::Background, true);
                return;
            }
            if (snapshotChanged && !previousBasis.isEmpty() && previousBasis != snapshotBasis_) snapshotChanged();
            const auto updates = snapshot.value("progress").toArray();
            const auto metrics = snapshot.value("planningState").toObject().value("planMetrics").toArray();
            error_.clear();
            if (loaded_ && payload_ == updates && metrics_ == metrics) {
                pendingProgress_.clear();
                updateStatus();
                return;
            }
            loaded_ = true;
            payload_ = updates;
            metrics_ = metrics;
            currentStates_.clear();
            for (const auto &value : metrics) {
                const auto plan = value.toObject();
                currentStates_.insert(plan.value("id").toString(), plan.value("state").toString());
            }
            rows_.clear();
            QMap<QString, QString> plans;
            developmentRepositories_.clear();
            const auto selectedPlan = plan_->currentData().toString();
            if (!selectedPlan.isEmpty()) plans.insert(selectedPlan, selectedPlan);
            for (const auto &value : updates) {
                const auto row = value.toObject();
                const auto name = row.value("repository").toString();
                const auto plan = row.value("planId").toString();
                if (!name.isEmpty()) developmentRepositories_.insert(planningRepositoryKey(name), repositoryName(name));
                else developmentRepositories_.insert("organization", repositoryName({}));
                plans.insert(plan, row.value("planTitle").toString(plan));
                rows_.append(row);
            }
            // The ledger returns canonical UTC with seven fractional digits.
            std::stable_sort(rows_.begin(), rows_.end(), [](const auto &a, const auto &b) {
                return a.value("recordedAt").toString() > b.value("recordedAt").toString();
            });
            loadOptions(plan_, copy_("All plans", "Mọi kế hoạch"), plans);
            if (!sourceMode()) {
                loadOptions(repository_, copy_("All repositories", "Mọi kho mã"), developmentRepositories_);
                renderTimeline();
            }
            pendingProgress_.clear();
            updateStatus();
        }, {}, {}, loading);
    }

private:
    static constexpr int customPeriod = -1;

    struct ModeState {
        QString repository, search, selection;
        int period = 0;
        QDate from, to;
        int timelineScroll = 0, detailScroll = 0;
        QSet<QString> expanded;
    };

    void updateModeCaptions()
    {
        modes_->setTabText(0, copy_("Development updates", "Cập nhật phát triển"));
        modes_->setTabText(1, copy_("Source updates", "Cập nhật mã nguồn"));
    }

    void buildTimeline()
    {
        auto *layout = static_cast<QVBoxLayout *>(this->layout());
        layout->setSpacing(8);
        modes_ = new DashboardTabBar;
        modes_->setObjectName("progressModeTabs");
        modes_->setTabGlyph(modes_->addTab(QString{}), DashboardGlyph::History);
        modes_->setTabGlyph(modes_->addTab(QString{}), DashboardGlyph::Evidence);
        updateModeCaptions();
        layout->addWidget(modes_);
        layout->addSpacing(3);

        auto *toolbar = new QHBoxLayout;
        auto *controls = new DashboardControlRow;
        toolbar->addLayout(controls, 1);
        search_ = new QLineEdit;
        search_->setObjectName("progressSearch");
        search_->setPlaceholderText(copy_("Search updates", "Tìm cập nhật"));
        search_->setAccessibleName(search_->placeholderText());
        search_->setClearButtonEnabled(true);
        searchIcon_ = search_->addAction(QIcon{}, QLineEdit::LeadingPosition);
        repository_ = makeFilter("progressRepository", copy_("Repository", "Kho mã"));
        loadOptions(repository_, copy_("All repositories", "Mọi kho mã"), {});
        plan_ = makeFilter("progressPlan", copy_("Development plan", "Kế hoạch phát triển"));
        loadOptions(plan_, copy_("All plans", "Mọi kế hoạch"), {});
        period_ = makeFilter("progressPeriod", copy_("Date", "Ngày"));
        period_->addItem(copy_("Any date", "Mọi ngày"));
        period_->addItem(copy_("Today", "Hôm nay"), 1);
        period_->addItem(copy_("Last 7 days", "7 ngày qua"), 7);
        period_->addItem(copy_("Last 30 days", "30 ngày qua"), 30);
        period_->addItem(copy_("Custom date range", "Khoảng ngày tùy chọn"), customPeriod);
        verdict_ = makeFilter("progressStatusFilter", copy_("Reported status", "Trạng thái đã báo cáo"));
        verdict_->addItem(copy_("All statuses", "Mọi trạng thái"));
        for (const auto *state : {"in-progress", "blocked", "implemented", "verified"})
            verdict_->addItem(recordedStatus(QString::fromLatin1(state)), QString::fromLatin1(state));
        zone_ = new ProgressTimeZoneBox;
        zone_->setObjectName("progressTimeZone");
        zone_->setAccessibleName(copy_("Display time zone", "Múi giờ hiển thị"));
        connect(zone_, &QComboBox::currentTextChanged, zone_, &QWidget::setToolTip);
        zone_->addItem(QStringLiteral("Asia/Ho_Chi_Minh"), QByteArray(projectZoneId));
        zone_->addItem(QStringLiteral("UTC"), QByteArray("UTC"));
        zone_->addItem(copy_("System time zone", "Múi giờ hệ thống"), QByteArray("system"));
        const auto saved = preferences_.value(planningZoneKey, projectZoneId).toByteArray();
        if (zone_->findData(saved) < 0 && QTimeZone(saved).isValid())
            zone_->addItem(QString::fromUtf8(saved), saved);
        zone_->setCurrentIndex(qMax(0, zone_->findData(saved)));

        for (auto *control : QList<QWidget *>{search_, repository_, period_, zone_, plan_, verdict_})
            controls->addWidget(control);
        controls->addStretch();
        refresh_ = button(toolbar, copy_("Refresh", "Làm mới"), "progressRefresh");
        toolbar->setAlignment(refresh_, Qt::AlignTop);
        layout->addLayout(toolbar);
        toolbarReady_ = true;
        fitToolbar();

        auto *scope = new DashboardControlRow;
        status_ = caption({}, "progressStatus");
        scope->addWidget(status_, 1);
        older_ = button(scope, copy_("Load older updates", "Tải cập nhật cũ hơn"), "progressLoadOlder");
        older_->hide();
        layout->addLayout(scope);

        split_ = new DashboardSplitter(Qt::Horizontal);
        split_->setObjectName("progressSplitter");
        split_->setChildrenCollapsible(false);
        updates_ = new QListWidget;
        updates_->setObjectName("progressUpdates");
        updates_->setAccessibleName(copy_("Activity timeline", "Dòng thời gian hoạt động"));
        updates_->setItemDelegate(new ProgressRows(updates_));
        updates_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        updates_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        updates_->setResizeMode(QListView::Adjust);
        updates_->setLayoutMode(QListView::Batched);
        updates_->setMouseTracking(true);
        split_->addWidget(updates_);
        layout->addWidget(split_, 1);

        searchDelay_.setSingleShot(true);
        searchDelay_.setInterval(140);
        connect(search_, &QLineEdit::textChanged, this, [this] { searchDelay_.start(); });
        connect(&searchDelay_, &QTimer::timeout, this, &ProgressView::renderTimeline);
        connect(modes_, &QTabBar::currentChanged, this, [this](int index) { setSourceMode(index == 1); });
        connect(refresh_, &QPushButton::clicked, this, [this] {
            if (sourceMode()) loadSource(false);
            else refresh(DashboardLoad::Foreground, true);
        });
        connect(older_, &QPushButton::clicked, this, [this] { loadSource(true); });
        connect(repository_, &QComboBox::currentIndexChanged, this, [this] {
            if (sourceMode()) loadSource(false);
            else renderTimeline();
        });
        for (auto *field : {plan_, verdict_})
            connect(field, &QComboBox::currentIndexChanged, this, &ProgressView::renderTimeline);
        connect(period_, &QComboBox::currentIndexChanged, this, [this] {
            const int period = period_->currentData().toInt();
            if (period == customPeriod) openDateRange();
            else {
                modesState_[sourceMode()].period = period;
                renderTimeline();
            }
        });
        connect(period_, &QComboBox::activated, this, [this] {
            if (period_->currentData().toInt() == customPeriod) openDateRange();
        });

        connect(zone_, &QComboBox::currentIndexChanged, this, [this] {
            preferences_.setValue(planningZoneKey, zone_->currentData());
            preferences_.sync();
            renderTimeline();
            if (!detail_.isEmpty()) updateDetailHeading();
        });
        connect(updates_, &QListWidget::itemClicked, this, &ProgressView::openDetail);
        connect(updates_, &QListWidget::itemActivated, this, &ProgressView::openDetail);
    }


    QComboBox *makeFilter(const char *id, const QString &label)
    {
        auto *filter = new DashboardComboBox;
        filter->setObjectName(id);
        filter->setAccessibleName(label);
        filter->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return filter;
    }

    static void loadOptions(QComboBox *field, const QString &all, const QMap<QString, QString> &options)
    {
        const QSignalBlocker paused(field);
        const auto selected = field->currentData();
        field->clear();
        field->addItem(all);
        for (auto it = options.cbegin(); it != options.cend(); ++it)
            field->addItem(it.value(), it.key());
        field->setCurrentIndex(selected.isValid() ? qMax(0, field->findData(selected)) : 0);
    }

    bool sourceMode() const { return shownSource_; }

    void updateActivityIcons()
    {
        const auto colors = window()->palette();
        const auto ink = colors.color(QPalette::ButtonText);
        refresh_->setIcon(dashboardOutlineIcon(DashboardGlyph::Refresh, ink));
        searchIcon_->setIcon(dashboardOutlineIcon(DashboardGlyph::Search, ink));
    }


    void restorePeriod()
    {
        const QSignalBlocker paused(period_);
        period_->setCurrentIndex(qMax(0, period_->findData(modesState_[sourceMode()].period)));
    }

    void openDateRange()
    {
        if (dateDialog_) return;
        const auto &state = modesState_[sourceMode()];
        const auto today = QDateTime::currentDateTimeUtc().toTimeZone(planningTimeZone(preferences_)).date();
        auto *dialog = new QDialog(this);
        dateDialog_ = dialog;
        dialog->setObjectName("progressDateRange");
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        auto *layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(20, 17, 20, 16);
        layout->setSpacing(10);
        const QLocale locale(copy_.vietnamese ? QLocale::Vietnamese : QLocale::English);
        auto *from = new QDateEdit(state.from.isValid() ? state.from : today, dialog);
        auto *to = new QDateEdit(state.to.isValid() ? state.to : today, dialog);
        from->setObjectName("progressDateFrom");
        to->setObjectName("progressDateTo");
        auto *dates = new QHBoxLayout;
        dates->setSpacing(10);
        const auto addDate = [&](QDateEdit *field, const QString &name) {
            field->setLocale(locale);
            field->setDisplayFormat(copy_("MMM d, yyyy", "dd/MM/yyyy"));
            field->setCalendarPopup(true);
            field->setProperty("dashboardRangeDate", true);
            auto *calendar = field->calendarWidget();
            calendar->setObjectName("progressRangeCalendar");
            calendar->setProperty("dashboardRangeCalendar", true);
            calendar->setLocale(locale);
            calendar->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
            calendar->setHorizontalHeaderFormat(QCalendarWidget::ShortDayNames);
            // Give the localized weekday headings enough room at the current interface size.
            const QFontMetrics metrics(dialog->font());
            int cellWidth = 36;
            for (int day = 1; day <= 7; ++day)
                cellWidth = qMax(cellWidth, metrics.horizontalAdvance(locale.standaloneDayName(day, QLocale::ShortFormat)) + 14);
            calendar->setMinimumWidth(qMax(312, 7 * cellWidth + 18));
            auto *column = new QVBoxLayout;
            column->setSpacing(4);
            auto *label = new QLabel(name);
            label->setObjectName("progressDateLabel");
            label->setBuddy(field);
            column->addWidget(label);
            column->addWidget(field);
            dates->addLayout(column, 1);
        };
        addDate(from, copy_("&Start date", "Ngày &bắt đầu"));
        addDate(to, copy_("&End date", "Ngày &kết thúc"));
        layout->addLayout(dates);
        auto *error = caption(copy_("From must be on or before To.", "Ngày bắt đầu phải trước hoặc bằng ngày kết thúc."));
        error->setObjectName("progressDateError");
        layout->addWidget(error);
        detailDivider(layout);
        auto *actions = new QHBoxLayout;
        auto *reset = button(actions, copy_("Clear range", "Xóa khoảng ngày"), "progressClearDates");
        reset->setProperty("textAction", true);
        actions->addStretch();
        auto *cancel = button(actions, copy_("Cancel", "Hủy"), "progressCancelDates");
        auto *apply = button(actions, copy_("Apply", "Áp dụng"), "progressApplyDates", true);
        apply->setDefault(true);
        layout->addLayout(actions);
        dialog->setMinimumWidth(qMax(392, layout->minimumSize().width()));
        const auto validate = [from, to, error, apply] {
            const bool valid = from->date() <= to->date();
            error->setVisible(!valid);
            apply->setEnabled(valid);
        };
        connect(from, &QDateEdit::dateChanged, dialog, validate);
        connect(to, &QDateEdit::dateChanged, dialog, validate);
        connect(apply, &QPushButton::clicked, dialog, &QDialog::accept);
        connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
        connect(reset, &QPushButton::clicked, dialog, [this, dialog] {
            auto &state = modesState_[sourceMode()];
            state.period = 0;
            state.from = state.to = {};
            dialog->reject();
        });
        connect(dialog, &QDialog::finished, this, [this, from, to](int result) {
            auto &state = modesState_[sourceMode()];
            if (result == QDialog::Accepted && from->date() <= to->date()) {
                state.from = from->date();
                state.to = to->date();
                state.period = customPeriod;
            }
            dateDialog_.clear();
            restorePeriod();
            renderTimeline();
        });
        validate();
        dialog->open();
    }


    void fitToolbar()
    {
        const QFontMetrics metrics(font());
        const int height = qMax(search_->sizeHint().height(), refresh_->sizeHint().height());
        const auto widthFor = [&](const QComboBox *box, int minimum, int captionIndex) {
            QStyleOptionComboBox option;
            option.initFrom(box);
            option.rect = QRect(0, 0, 320, height);
            const auto field = box->style()->subControlRect(QStyle::CC_ComboBox, &option,
                                                           QStyle::SC_ComboBoxEditField, box);
            const int chrome = option.rect.width() - field.width() + 8;
            return qMax(minimum, QFontMetrics(box->font()).horizontalAdvance(box->itemText(captionIndex)) + chrome);
        };
        const int repository = widthFor(repository_, 158, 0);
        const int date = widthFor(period_, 120, period_->findData(customPeriod));
        const int plan = widthFor(plan_, 140, 0);
        const int verdict = widthFor(verdict_, 145, verdict_->findData("verified"));
        const int zone = qMax(145, metrics.horizontalAdvance("UTC+00:00") + 84);
        const int room = width() - repository - date - plan - verdict - zone - refresh_->sizeHint().width() - 48;
        const int search = room >= 320 ? 280 : qBound(180, room, 240);
        for (const auto &[control, fieldWidth] : QList<QPair<QWidget *, int>>{
                 {search_, search}, {repository_, repository}, {period_, date}, {zone_, zone},
                 {plan_, plan}, {verdict_, verdict}}) {
            control->setFixedSize(fieldWidth, height);
        }
        refresh_->setFixedHeight(height);
    }

    void changeEvent(QEvent *event) override
    {
        QWidget::changeEvent(event);
        if (!toolbarReady_) return;
        if (event->type() == QEvent::PaletteChange) updateActivityIcons();
        if (dashboardFontEvent(event->type())) fitToolbar();
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (toolbarReady_) fitToolbar();
        const auto orientation = event->size().width() < 710 ? Qt::Vertical : Qt::Horizontal;
        if (split_ && split_->orientation() != orientation) {
            split_->setOrientation(orientation);
            applySplitShare();
        }
    }

    QString splitPreference() const
    {
        return split_->orientation() == Qt::Horizontal
            ? QStringLiteral("progress/horizontalTimelineShare") : QStringLiteral("progress/verticalTimelineShare");
    }

    void applySplitShare()
    {
        const int share = qBound(20, preferences_.value(splitPreference(), 40).toInt(), 80);
        // QSplitter clamps each input to the pane's minimum before distributing available space.
        split_->setSizes({share * 10, (100 - share) * 10});
    }

    void setSourceMode(bool source)
    {
        if (shownSource_ == source) return;
        auto &old = modesState_[shownSource_];
        old.repository = repository_->currentData().toString();
        old.search = search_->text();
        old.selection = rowKey(detail_);
        old.timelineScroll = updates_->verticalScrollBar()->value();
        old.detailScroll = detailScroll_->verticalScrollBar()->value();
        old.expanded = expandedDetail();
        shownSource_ = source;
        const auto &state = modesState_[source];
        searchDelay_.stop();
        {
            const QSignalBlocker pauseTabs(modes_), pauseSearch(search_), pauseRepository(repository_);
            modes_->setCurrentIndex(source ? 1 : 0);
            search_->setText(state.search);
            loadOptions(repository_, copy_("All repositories", "Mọi kho mã"),
                        source ? sourceRepositories_ : developmentRepositories_);
            repository_->setCurrentIndex(qMax(0, repository_->findData(state.repository)));
        }
        restorePeriod();
        plan_->setVisible(!source);
        verdict_->setVisible(!source);
        restoreMode_ = true;
        refresh_->setEnabled(source || !reading_ || !foregroundRead_);
        if (source && !sourceLoaded_) loadSource(false);
        else renderTimeline();
    }

    QString historyRoot() const
    {
        auto root = source_.storageRoot;
        if (root.isEmpty()) root = qEnvironmentVariable("CIRNET_STORAGE");
        if (root.isEmpty()) root = qEnvironmentVariable("CIRNET_LOCAL_STORAGE_ROOT");
        if (root.isEmpty()) root = QDir::home().filePath("CIRNET-Storage");
        const QFileInfo info(root);
        return localAbsolute(root) && info.isDir() ? info.canonicalFilePath() : QString{};
    }

    QJsonObject sourceUpdate(const QByteArray &line, qint64 offset) const
    {
        auto raw = QString::fromUtf8(line);
        if (raw.endsWith('\r')) raw.chop(1);
        const auto parts = raw.split(" | ");
        QJsonObject record{{"sourceLine", raw}, {"sourceOffset", QString::number(offset)}};
        if (!parts.isEmpty()) {
            const auto stamp = parts.first().trimmed();
            const auto timestamp = QDateTime::fromString(stamp, Qt::ISODate);
            if ((stamp.endsWith('Z') || stamp.endsWith("+00:00")) && timestamp.isValid()) {
                record.insert("recordedAt", stamp);
                record.insert("sourceTime", timestamp.toMSecsSinceEpoch());
            }
        }
        for (qsizetype i = 1; i < parts.size(); ++i) {
            const auto &part = parts.at(i);
            const auto equal = part.indexOf('=');
            if (equal < 1) continue;
            const auto key = part.left(equal).trimmed();
            if (key == "repository" || key == "task" || key == "files" || key == "verification" ||
                key == "commit" || key == "revision") {
                if (!record.contains(key)) record.insert(key, part.mid(equal + 1).trimmed());
            }
        }
        return record;
    }

    void loadSource(bool older)
    {
        constexpr qint64 limit = 256 * 1024;
        const auto root = historyRoot();
        const auto previousPath = sourcePath_;
        const bool reusable = sourceLoaded_ && sourceError_.isEmpty() && sourceModified_.isValid();
        if (!older) {
            QMap<QString, QString> repositories;
            const auto desired = repository_->currentData().toString();
            const QDir tasks(root.isEmpty() ? QStringLiteral(":/unavailable") : QDir(root).filePath(".cirnet/tasks"));
            static const QRegularExpression validRepository("^[a-z0-9.][a-z0-9._-]{0,127}$");
            for (const auto &name : tasks.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
                if (name != "cirnet-shared-repository" && validRepository.match(name).hasMatch() &&
                    QFileInfo(tasks.filePath(name + "/source-update-history.log")).isFile())
                    repositories.insert(planningRepositoryKey(name), name);
            }
            if (!desired.isEmpty() && !repositories.contains(desired))
                repositories.insert(desired, repositoryName(desired));
            sourceRepositories_ = repositories;
            sourceLoaded_ = true;
            loadOptions(repository_, copy_("All repositories", "Mọi kho mã"), sourceRepositories_);
            {
                const QSignalBlocker paused(repository_);
                repository_->setCurrentIndex(qMax(0, repository_->findData(desired)));
            }
            const auto key = repository_->currentData().toString();
            const QString owner = key.isEmpty() ? QStringLiteral("cirnet-shared-repository") : key.section('/', -1);
            sourcePath_ = root.isEmpty() ? QString{} : tasks.filePath(owner + "/source-update-history.log");
            if (key.isEmpty() && !root.isEmpty() && !QFileInfo::exists(sourcePath_))
                sourcePath_ = QDir(root).filePath("source-update-history.log");
            if (sourcePath_ != previousPath && !restoreMode_) showUpdate({});
        }

        const auto resetPages = [this] {
            sourceRows_.clear();
            sourceEndAligned_ = true;
            sourceSkipped_ = false;
            sourceSize_ = sourceBefore_ = 0;
            sourceModified_ = {};
        };
        const QFileInfo info(sourcePath_);
        const auto canonical = info.canonicalFilePath();
        const auto expected = QDir::cleanPath(sourcePath_);
        QFile file(sourcePath_);
        sourceError_.clear();
        if (root.isEmpty() || !info.isFile() || canonical.isEmpty() || info.isSymLink() ||
            canonical.compare(expected, Qt::CaseInsensitive) != 0 ||
            !canonical.startsWith(root.endsWith('/') ? root : root + '/', Qt::CaseInsensitive) || !file.open(QIODevice::ReadOnly)) {
            if (!older) resetPages();
            sourceError_ = copy_("Source update history is unavailable for this scope.",
                                "Nhật ký cập nhật mã nguồn không khả dụng trong phạm vi này.");
        } else if (older && (file.size() < sourceSize_ ||
                             (file.size() == sourceSize_ && info.lastModified() != sourceModified_))) {
            sourceError_ = copy_("Source history changed. Refresh before loading older updates.",
                                "Nhật ký đã thay đổi. Hãy làm mới trước khi tải thêm.");
        } else if (!older && reusable && sourcePath_ == previousPath &&
                   file.size() == sourceSize_ && info.lastModified() == sourceModified_) {
            // Preserve the loaded range and selected row when the log has not changed.
        } else {
            if (!older) {
                resetPages();
                sourceSize_ = sourceBefore_ = file.size();
                sourceModified_ = info.lastModified();
            }
            const qint64 start = qMax<qint64>(0, sourceBefore_ - limit);
            const qint64 probe = start ? start - 1 : 0;
            if (file.seek(probe)) {
                auto data = file.read(sourceBefore_ - probe);
                if (data.size() == sourceBefore_ - probe) {
                    // Start at a record boundary. If one entry exceeds the page, skip the fragments.
                    if (!sourceEndAligned_) {
                        const auto last = data.lastIndexOf('\n');
                        data.truncate(qMax<qsizetype>(0, last + 1));
                    }
                    const auto first = start ? data.indexOf('\n') : -1;
                    const bool aligned = !start || first >= 0;
                    if (aligned) {
                        qint64 offset = probe + first + 1;
                        const auto lines = data.mid(first + 1).split('\n');
                        QList<QJsonObject> page;
                        for (const auto &line : lines) {
                            if (!line.trimmed().isEmpty()) page.append(sourceUpdate(line, offset));
                            offset += line.size() + 1;
                        }
                        for (auto row = page.crbegin(); row != page.crend(); ++row) sourceRows_.append(*row);
                        std::stable_sort(sourceRows_.begin(), sourceRows_.end(), [](const auto &a, const auto &b) {
                            constexpr auto missing = std::numeric_limits<qint64>::min();
                            return a.value("sourceTime").toInteger(missing) > b.value("sourceTime").toInteger(missing);
                        });
                        sourceBefore_ = probe + first + 1;
                    } else {
                        sourceBefore_ = start;
                        sourceSkipped_ = true;
                    }
                    sourceEndAligned_ = aligned;
                } else sourceError_ = copy_("Source update history could not be read.", "Không đọc được nhật ký cập nhật mã nguồn.");
            } else sourceError_ = copy_("Source update history could not be read.", "Không đọc được nhật ký cập nhật mã nguồn.");
        }
        renderTimeline();
    }

    QString statusName(const QString &state) const
    {
        if (state == "verified") return copy_("Verified", "Đã kiểm chứng");
        if (state == "implemented") return copy_("Implemented", "Đã triển khai");
        if (state == "blocked") return copy_("Blocked", "Bị chặn");
        if (state == "not-started") return copy_("Not started", "Chưa bắt đầu");
        if (state == "unverified") return copy_("Unverified", "Chưa kiểm chứng");
        if (state == "reverification-needed") return copy_("Reverification needed", "Cần kiểm chứng lại");
        if (state == "in-progress") return copy_("In progress", "Đang thực hiện");
        return state;
    }

    QString recordedStatus(const QString &state) const
    {
        return state == "verified" ? copy_("Reported verified", "Đã báo cáo kiểm chứng") : statusName(state);
    }

    QString repositoryName(const QString &name) const
    {
        if (name.isEmpty()) return copy_("Organization-wide", "Toàn tổ chức");
        const auto canonical = planningRepositoryKey(name);
        return canonical.startsWith("cirnetlab/") ? canonical.section('/', -1) : name;
    }

    static QString rowKey(const QJsonObject &row)
    {
        if (row.isEmpty()) return {};
        if (row.contains("sourceLine")) return "source:" + row.value("sourceOffset").toString();
        return row.value("planId").toString() + '/' + row.value("entry").toObject().value("id").toString();
    }

    static bool matchesText(const QJsonObject &row, const QString &query)
    {
        if (query.isEmpty()) return true;
        const auto entry = row.value("entry").toObject();
        const auto repository = row.value("repository").toString();
        QStringList text{row.value("planId").toString(), row.value("planTitle").toString(), repository,
                         planningRepositoryKey(repository), entry.value("summary").toString(), row.value("sourceLine").toString()};
        for (const auto *key : {"changes", "decisions", "blockers"})
            for (const auto &value : entry.value(key).toArray()) text << value.toString();
        for (const auto &value : row.value("evidence").toArray()) {
            const auto evidence = value.toObject();
            text << evidence.value("criterionId").toString() << evidence.value("observation").toString()
                 << evidence.value("artifact").toString();
        }
        return text.join('\n').contains(query, Qt::CaseInsensitive);
    }

    void updateStatus()
    {
        QString message;
        if (sourceMode()) {
            message = copy_("Source update history · %1 matching / %2 loaded", "Nhật ký mã nguồn · %1 phù hợp / %2 đã tải")
                .arg(matching_).arg(sourceRows_.size());
            if (sourceBefore_ > 0)
                message += copy_(" · Older entries available", " · Có cập nhật cũ hơn");
            if (sourceSkipped_)
                message += copy_(" · Oversized entries skipped", " · Đã bỏ qua dòng quá dài");
            if (!sourceError_.isEmpty()) message += " · " + sourceError_;
            else if (!matching_) message += copy_(" · No matching source updates.", " · Không có cập nhật mã nguồn phù hợp.");
            older_->setVisible(sourceBefore_ > 0);
            older_->setEnabled(sourceError_.isEmpty());
            status_->setToolTip(sourcePath_);
        } else {
            message = copy_("Development ledger · %1 updates · Newest first", "Sổ phát triển · %1 cập nhật · Mới nhất trước").arg(matching_);
            if (loaded_ && !matching_)
                message += copy_(" · No matching development updates.", " · Không có cập nhật phát triển phù hợp.");
            if (reading_ && (foregroundRead_ || !loaded_))
                message = copy_("Refreshing development updates…", "Đang làm mới cập nhật phát triển…");
            else if (!error_.isEmpty())
                message = loaded_ ? copy_("Showing previous updates · %1", "Đang hiển thị cập nhật trước đó · %1").arg(error_) : error_;
            older_->hide();
            status_->setToolTip(source_.repository);
        }
        const auto &date = modesState_[sourceMode()];

        const auto dateLabel = date.period == customPeriod
            ? copy_("%1 – %2", "%1 – %2").arg(date.from.toString(Qt::ISODate), date.to.toString(Qt::ISODate)) : QString{};
        period_->setToolTip(dateLabel);
        if (!dateLabel.isEmpty()) message += " · " + dateLabel;
        status_->setText(message);
    }

    void renderTimeline()
    {
        const bool restoring = std::exchange(restoreMode_, false);
        const auto &mode = modesState_[sourceMode()];
        const auto selected = !pendingProgress_.isEmpty() ? pendingProgress_ : restoring ? mode.selection : rowKey(detail_);
        const int scroll = restoring ? mode.timelineScroll : updates_->verticalScrollBar()->value();
        const auto query = search_->text().trimmed();
        const auto repository = repository_->currentData().toString();
        const auto plan = plan_->currentData().toString();
        const auto verdict = verdict_->currentData().toString();
        const auto zone = planningTimeZone(preferences_);
        const auto today = QDateTime::currentDateTimeUtc().toTimeZone(zone).date();
        const int days = mode.period;
        const auto earliest = days == customPeriod ? mode.from : today.addDays(1 - days);
        const auto latest = days == customPeriod ? mode.to : today;
        const QLocale locale(copy_.vietnamese ? QLocale::Vietnamese : QLocale::English);
        const bool source = sourceMode();
        struct DisplayRow { QString title, summary, metadata, time, status; QJsonObject payload; QString dayKey; bool heading = false; };
        QList<DisplayRow> display;
        QDate previous;
        bool firstDay = true;
        matching_ = 0;
        const auto &rows = source ? sourceRows_ : rows_;
        for (const auto &row : rows) {
            const auto entry = row.value("entry").toObject();
            const auto repositoryId = row.value("repository").toString();
            const auto planId = row.value("planId").toString();
            const auto state = entry.value("status").toString();
            const auto raw = row.value("recordedAt").toString();
            const auto when = planningTimestamp(raw, zone);
            const auto day = when.date();
            const auto key = repositoryId.isEmpty() && !source ? QStringLiteral("organization") : planningRepositoryKey(repositoryId);
            // The path identifies the log's scope. Undeclared repository metadata stays absent.
            if ((!repository.isEmpty() && (!source || !key.isEmpty()) && key != repository)
                || (!source && !plan.isEmpty() && planId != plan)
                || (!source && !verdict.isEmpty() && state != verdict)
                || (days && (!day.isValid() || day < earliest || day > latest))
                || !matchesText(row, query))
                continue;
            if (firstDay || day != previous) {
                display.append({day.isValid() ? locale.toString(day, QLocale::LongFormat)
                    : copy_("Date unavailable", "Không có ngày"), {}, {}, {}, {}, {}, day.toString(Qt::ISODate), true});
                previous = day;
                firstDay = false;
            }
            const auto time = when.isValid() ? when.toString("HH:mm t") : raw;
            const auto summary = updateTitle(row).simplified();
            QStringList metadata;
            if (source) {
                if (!repositoryId.isEmpty()) metadata << repositoryName(repositoryId);
                const auto change = row.value("commit").toString(row.value("revision").toString());
                if (!change.isEmpty()) metadata << change.left(12);
            } else {
                metadata << row.value("planTitle").toString(planId) << repositoryName(repositoryId);
            }
            auto label = source ? QString{} : recordedStatus(state);
            const auto lifecycle = lifecycleLabel(row);
            if (!lifecycle.isEmpty()) label += " · " + lifecycle;
            const auto context = metadata.join(" · ");
            display.append({QStringList{summary, context, time, label}.join('\n'), summary, context, time, label, row});
            ++matching_;
        }

        const QSignalBlocker paused(updates_);
        updates_->setUpdatesEnabled(false);
        // Keep existing items in unchanged ranges on refresh, search and pagination.
        const auto unchanged = [&](int row, int position) {
            const auto &next = display.at(position);
            const auto *item = updates_->item(row);
            if (next.heading) return item->data(timelineDate).isValid() && item->text() == next.title;
            return !item->data(timelineDate).isValid() && item->text() == next.title &&
                item->data(Qt::UserRole).toJsonObject() == next.payload;
        };
        int prefix = 0, suffix = 0;
        const int oldSize = updates_->count(), newSize = int(display.size());
        while (prefix < qMin(oldSize, newSize) && unchanged(prefix, prefix)) ++prefix;
        while (suffix < qMin(oldSize, newSize) - prefix && unchanged(oldSize - 1 - suffix, newSize - 1 - suffix)) ++suffix;
        for (int i = oldSize - 1 - suffix; i >= prefix; --i) delete updates_->takeItem(i);
        for (int i = prefix; i < newSize - suffix; ++i) {
            const auto &next = display.at(i);
            auto *item = new QListWidgetItem(next.title);
            if (next.heading) {
                item->setData(timelineDate, next.dayKey);
                item->setFlags(Qt::NoItemFlags);
            } else {
                item->setToolTip(next.title);
                item->setData(Qt::UserRole, next.payload);
                item->setData(timelineTime, next.time);
                item->setData(timelineSummary, next.summary);
                item->setData(timelineMetadata, next.metadata);
                item->setData(timelineStatus, next.status);
            }
            updates_->insertItem(i, item);
        }
        QListWidgetItem *restore = nullptr, *first = nullptr;
        for (int i = 0; i < newSize; ++i) {
            const auto &next = display.at(i);
            if (next.heading) continue;
            if (!first) first = updates_->item(i);
            if (!selected.isEmpty() && rowKey(next.payload) == selected) restore = updates_->item(i);
        }
        updates_->setFocusPolicy(first ? Qt::StrongFocus : Qt::NoFocus);
        updates_->setCurrentItem(restore ? restore : first);
        updates_->setUpdatesEnabled(true);
        updates_->verticalScrollBar()->setValue(scroll);
        if (restore && !pendingProgress_.isEmpty()) {
            pendingProgress_.clear();
            updates_->scrollToItem(restore);
        }
        if (const auto *item = updates_->currentItem()) {
            const auto next = item->data(Qt::UserRole).toJsonObject();
            if (detail_ != next) {
                const int detailPosition = restoring && restore ? mode.detailScroll
                    : rowKey(detail_) == rowKey(next) ? detailScroll_->verticalScrollBar()->value() : 0;
                showUpdate(next, detailPosition, restoring && restore ? &mode.expanded : nullptr);
            } else updateDetailHeading();
        } else if (!detail_.isEmpty() || title_->text().isEmpty()) {
            showUpdate({});
        } else {
            updateDetailHeading();
        }
        if (restoring) {
            const auto row = QPersistentModelIndex(updates_->currentIndex());
            QTimer::singleShot(0, this, [this, row, scroll, source] {
                if (sourceMode() == source && row == updates_->currentIndex())
                    updates_->verticalScrollBar()->setValue(scroll);
            });
        }
        updateStatus();
    }

    void buildDetail()
    {
        auto *details = new QFrame;
        details->setObjectName("progressDetails");
        auto *layout = new QVBoxLayout(details);
        layout->setContentsMargins(1, 1, 1, 1);
        detailScroll_ = planningScroll(details, "progressDetailScroll");
        layout->addWidget(detailScroll_, 1);
        split_->addWidget(details);
        applySplitShare();
        connect(split_, &QSplitter::splitterMoved, this, [this] {
            const auto sizes = split_->sizes();
            const int total = sizes.at(0) + sizes.at(1);
            if (total > 0) preferences_.setValue(splitPreference(), qRound(100.0 * sizes.at(0) / total));
        });
        connect(updates_, &QListWidget::currentItemChanged, this, [this](auto *item, auto *) { openDetail(item); });
        showUpdate({});
    }

    void openDetail(QListWidgetItem *item)
    {
        if (item && item->data(Qt::UserRole).isValid()) {
            const auto next = item->data(Qt::UserRole).toJsonObject();
            if (detail_ != next) showUpdate(next);
        }
    }

    static QString disclosureKey(const QToolButton *toggle)
    {
        if (toggle->objectName() == "progressTechnical") return toggle->objectName();
        if (toggle->objectName() == "progressEvidenceToggle") return toggle->property("planDisclosureKey").toString();
        return {};
    }

    QSet<QString> expandedDetail() const
    {
        QSet<QString> expanded;
        for (const auto *toggle : detailScroll_->widget()->findChildren<QToolButton *>()) {
            const auto key = disclosureKey(toggle);
            if (toggle->isChecked() && !key.isEmpty()) expanded.insert(key);
        }
        return expanded;
    }

    void rebuildDetail()
    {
        showUpdate(detail_, detailScroll_->verticalScrollBar()->value());
    }

    void showUpdate(const QJsonObject &update, int scroll = 0, const QSet<QString> *restore = nullptr)
    {
        const auto expanded = restore ? *restore : rowKey(detail_) == rowKey(update) ? expandedDetail() : QSet<QString>{};
        detail_ = update;
        renderDetail();
        if (!expanded.isEmpty()) {
            for (auto *toggle : detailScroll_->widget()->findChildren<QToolButton *>())
                if (expanded.contains(disclosureKey(toggle))) toggle->setChecked(true);
        }
        if (scroll > 0) {
            detailScroll_->verticalScrollBar()->setValue(scroll);
            const QPointer<QWidget> surface(detailScroll_->widget());
            QTimer::singleShot(0, this, [this, surface, scroll] {
                if (surface && surface == detailScroll_->widget())
                    detailScroll_->verticalScrollBar()->setValue(scroll);
            });
        }
    }

    QString updateTitle(const QJsonObject &row) const
    {
        if (!row.contains("sourceLine")) return row.value("entry").toObject().value("summary").toString();
        const auto task = row.value("task").toString();
        if (!task.isEmpty()) return task;
        const auto commit = row.value("commit").toString(row.value("revision").toString());
        return commit.isEmpty() ? copy_("Source update", "Cập nhật mã nguồn") : commit.left(12);
    }

    QString lifecycleLabel(const QJsonObject &row) const
    {
        const auto lifecycle = row.value("planLifecycle").toString();
        if (lifecycle == "archived") return copy_("Archived plan", "Kế hoạch đã lưu trữ");
        if (lifecycle == "deleted") return copy_("Plan in Trash", "Kế hoạch trong Thùng rác");
        return {};
    }

    void updateDetailHeading()
    {
        if (detail_.isEmpty()) {
            title_->setText(copy_("No matching updates", "Không có cập nhật phù hợp"));
            return;
        }
        title_->setText(updateTitle(detail_));
        const auto status = recordedStatus(detail_.value("entry").toObject().value("status").toString());
        reported_->setText(status);
        reported_->setVisible(!status.isEmpty());
        const auto timestamp = detail_.value("recordedAt").toString();
        meta_->setText(planningDateLabel(timestamp, planningTimeZone(preferences_)));
        meta_->setVisible(!timestamp.isEmpty());
        auto context = lifecycleLabel(detail_);
        if (detail_.value("planLifecycle") == "active") {
            const auto state = currentStates_.value(detail_.value("planId").toString());
            if (!state.isEmpty()) context = copy_("Current plan · %1", "Kế hoạch hiện tại · %1").arg(statusName(state));
        }
        current_->setText(context);
        current_->setVisible(!context.isEmpty());
    }


    void addField(QVBoxLayout *layout, const QString &label, const QString &value, bool canCopy = false)
    {
        if (value.isEmpty()) return;
        auto *row = new QHBoxLayout;
        auto *text = new QVBoxLayout;
        text->setSpacing(2);
        text->addWidget(caption(label, "progressFieldLabel"));
        auto *field = caption(value);
        field->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        field->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        field->setToolTip(value);
        text->addWidget(field);
        row->addLayout(text, 1);
        if (canCopy) {
            auto *copy = button(row, copy_("Copy", "Sao chép"), "progressCopy");
            copy->setAccessibleName(copy_("Copy %1", "Sao chép %1").arg(label));
            connect(copy, &QPushButton::clicked, this, [value] { QApplication::clipboard()->setText(value); });
        }
        layout->addLayout(row);
    }

    static void detailDivider(QVBoxLayout *layout)
    {
        auto *line = new QFrame;
        line->setObjectName("progressDivider");
        line->setFixedHeight(1);
        layout->addWidget(line);
    }

    void renderDetail()
    {
        auto *surface = new QWidget;
        surface->setObjectName("progressDetailSurface");
        auto *layout = new QVBoxLayout(surface);
        layout->setSizeConstraint(QLayout::SetMinimumSize);
        layout->setContentsMargins(13, 11, 13, 11);
        layout->setSpacing(8);
        title_ = caption({}, "panelTitle");
        title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        if (detail_.isEmpty()) {
            layout->addWidget(title_);
            layout->addStretch();
            updateDetailHeading();
            detailScroll_->setWidget(surface);
            return;
        }

        auto *header = new DashboardControlRow;
        reported_ = caption({}, "progressReportedStatus");
        reported_->setWordWrap(false);
        meta_ = caption({}, "progressDetailDate");
        meta_->setWordWrap(false);
        meta_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        current_ = caption({}, "progressCurrentStatus");
        header->addWidget(reported_);
        header->addStretch();
        header->addWidget(meta_);
        layout->addLayout(header);
        layout->addWidget(title_);
        layout->addWidget(current_);
        updateDetailHeading();
        detailDivider(layout);

        if (detail_.contains("sourceLine")) {
            auto *record = layout;
            const auto repository = detail_.value("repository").toString();
            if (!repository.isEmpty()) addField(record, copy_("Repository", "Kho mã"), repositoryName(repository));
            addField(record, copy_("Task", "Công việc"), detail_.value("task").toString(), true);
            addField(record, copy_("Changed files", "Tệp đã thay đổi"), detail_.value("files").toString());
            addField(record, copy_("Recorded verification", "Kiểm chứng đã ghi nhận"), detail_.value("verification").toString());
            const auto original = detail_.value("sourceLine").toString();
            if (detail_.size() == 2) addField(record, copy_("Original log entry", "Dòng nhật ký gốc"), original, true);
            else {
                detailDivider(layout);
                auto *metadata = disclosure(layout, copy_("Technical metadata", "Thông tin kỹ thuật"), "progressTechnical");
                addField(metadata, copy_("Commit", "Commit"), detail_.value("commit").toString(), true);
                addField(metadata, copy_("Revision", "Phiên bản"), detail_.value("revision").toString(), true);
                addField(metadata, copy_("Recorded at (UTC)", "Thời điểm ghi nhận (UTC)"), detail_.value("recordedAt").toString(), true);
                addField(metadata, copy_("Original log entry", "Dòng nhật ký gốc"), original, true);
            }
            layout->addStretch();
            detailScroll_->setWidget(surface);
            return;
        }
        const auto entry = detail_.value("entry").toObject();
        {
            auto *summary = new QGridLayout;
            summary->setHorizontalSpacing(16);
            summary->setVerticalSpacing(9);
            summary->setColumnStretch(0, 1);
            summary->setColumnStretch(1, 1);
            const int revision = detail_.value("revisionNumber").toInt();
            const Fields fields{
                {copy_("Development plan", "Kế hoạch phát triển"), detail_.value("planTitle").toString(detail_.value("planId").toString())},
                {copy_("Plan revision", "Phiên bản kế hoạch"), revision > 0 ? QString::number(revision) : QString{}},
                {copy_("Repository", "Kho mã"), repositoryName(detail_.value("repository").toString())},
                {copy_("Reported commit", "Commit đã ghi nhận"), entry.value("repositoryRevision").toString().left(12)}};
            for (int i = 0; i < fields.size(); ++i) {
                auto *field = new QVBoxLayout;
                addField(field, fields[i].first, fields[i].second);
                summary->addLayout(field, i / 2, i % 2);
            }
            layout->addLayout(summary);
            const auto plan = detail_.value("planId").toString();
            if (openPlan && !plan.isEmpty() && detail_.value("planLifecycle") == "active") {
                auto *link = button(layout, copy_("Open current plan", "Mở kế hoạch hiện tại"), "progressOpenPlan");
                link->setProperty("textAction", true);
                link->setIcon(dashboardMenuIcon(DashboardGlyph::Open, *link));
                layout->setAlignment(link, Qt::AlignLeft);
                connect(link, &QPushButton::clicked, this, [this, plan] { openPlan(plan); });
            }
            bool firstSection = true;
            for (const auto &[key, label] : Fields{{"changes", copy_("Changes", "Thay đổi")},
                                                  {"decisions", copy_("Decisions", "Quyết định")},
                                                  {"blockers", copy_("Blockers", "Vướng mắc")}}) {
                const auto lines = entry.value(key).toArray();
                if (lines.isEmpty()) continue;
                if (firstSection) detailDivider(layout);
                firstSection = false;
                layout->addWidget(caption(label, "progressSection"));
                for (const auto &line : lines) layout->addWidget(caption(line.toString()));
            }
        }
        const auto observations = detail_.value("evidence").toArray();
        if (!observations.isEmpty()) {
            detailDivider(layout);
            layout->addWidget(caption(copy_("Recorded evidence (%1)", "Bằng chứng đã ghi nhận (%1)").arg(observations.size()),
                                       "progressSection"));
            layout->addWidget(caption(copy_("Historical verification record. Check current applicability in the evidence details.",
                                             "Bản ghi kiểm chứng lịch sử. Xem hiệu lực hiện tại trong chi tiết bằng chứng.")));
            for (const auto &value : observations) {
                const auto evidence = value.toObject();
                const auto provenance = evidence.value("provenance").toObject();
                const auto id = evidence.value("criterionId").toString();
                const auto result = evidence.value("result").toString();
                auto *fields = disclosure(layout, id + "  ·  " + result, "progressEvidenceToggle", "evidence/" + id);
                fields->parentWidget()->setObjectName("progressEvidenceContent");
                fields->parentWidget()->setAttribute(Qt::WA_StyledBackground);
                fields->setContentsMargins(10, 8, 10, 8);
                addField(fields, copy_("Observation", "Quan sát"), evidence.value("observation").toString());
                const auto applicability = evidence.value("applicable").toBool()
                    ? copy_("Matches current criterion basis", "Khớp cơ sở tiêu chí hiện tại")
                    : evidence.value("basisStatus") == "unverified"
                        ? copy_("Applicability undetermined", "Chưa xác định được hiệu lực")
                        : copy_("Historical observation", "Quan sát lịch sử");
                addField(fields, copy_("Applicability", "Khả năng áp dụng"), applicability);
                addField(fields, copy_("Basis status", "Trạng thái cơ sở"), evidence.value("basisStatus").toString());
                addField(fields, copy_("Reason", "Lý do"), evidenceBasisReason(copy_, evidence));
                addField(fields, copy_("Evidence basis", "Cơ sở bằng chứng"), evidence.value("evidenceBasis").toString(), true);
                addField(fields, copy_("Provenance", "Nguồn ghi nhận"),
                         provenance.value("source") == "self-reported" ? copy_("Reported by contributor", "Do người thực hiện ghi nhận")
                                                                       : provenance.value("source").toString());
                addField(fields, copy_("Approved commit", "Commit đã duyệt"), provenance.value("approvedRevision").toString(), true);
                addField(fields, copy_("Reported commit", "Commit đã ghi nhận"), provenance.value("reportedRevision").toString(), true);
                addField(fields, copy_("Declared artifact", "Tệp bằng chứng đã khai báo"), evidence.value("artifact").toString(), true);
                addField(fields, "SHA-256", evidence.value("sha256").toString(), true);
                addField(fields, copy_("Artifact status", "Trạng thái tệp bằng chứng"), provenance.value("artifactStatus").toString());
                addField(fields, copy_("Artifact availability", "Khả năng truy cập tệp"), provenance.value("artifactAvailability").toString());
            }
        }
        {
            detailDivider(layout);
            auto *record = disclosure(layout, copy_("Technical metadata", "Thông tin kỹ thuật"), "progressTechnical");
            addField(record, copy_("Plan ID", "ID kế hoạch"), detail_.value("planId").toString(), true);
            addField(record, copy_("Update ID", "ID cập nhật"), entry.value("id").toString(), true);
            addField(record, copy_("Reported commit", "Commit đã ghi nhận"), entry.value("repositoryRevision").toString(), true);
            addField(record, copy_("Recorded at (UTC)", "Thời điểm ghi nhận (UTC)"), detail_.value("recordedAt").toString(), true);
            addField(record, copy_("Checkpoint", "Checkpoint"), entry.value("checkpointKey").toString(), true);
        }
        layout->addStretch();
        detailScroll_->setWidget(surface);
    }

    DashboardConnection source_;
    Copy copy_;
    QSettings &preferences_;
    QHash<QString, QString> translations_;
    QList<QJsonObject> rows_;
    QJsonObject detail_;
    QString error_;
    bool loaded_ = false, reading_ = false, foregroundRead_ = false;
    QElapsedTimer observed_;
    QJsonArray payload_, metrics_;
    QHash<QString, QString> currentStates_;
    QString snapshotBasis_, pendingBasis_, pendingProgress_;
    QPointer<DashboardProcess> readProcess_;
    int matching_ = 0;
    QSplitter *split_ = nullptr;
    QLineEdit *search_;
    QPushButton *refresh_, *older_;
    DashboardTabBar *modes_ = nullptr;
    QAction *searchIcon_ = nullptr;
    QPointer<QDialog> dateDialog_;
    QComboBox *repository_, *plan_, *period_, *verdict_, *zone_;
    QLabel *status_, *title_, *meta_, *reported_, *current_;
    QListWidget *updates_;
    QScrollArea *detailScroll_;
    QTimer searchDelay_;
    QMap<QString, QString> developmentRepositories_, sourceRepositories_;
    std::array<ModeState, 2> modesState_;
    bool sourceLoaded_ = false, restoreMode_ = false, toolbarReady_ = false;
    QList<QJsonObject> sourceRows_;
    QString sourcePath_, sourceError_;
    bool shownSource_ = false, sourceEndAligned_ = true, sourceSkipped_ = false;
    qint64 sourceSize_ = 0, sourceBefore_ = 0;
    QDateTime sourceModified_;
};
} // namespace

void retranslateProgressView(QWidget *view, bool vietnamese)
{
    if (auto *progress = dynamic_cast<ProgressView *>(view)) progress->retranslate(vietnamese);
}

void refreshProgressView(QWidget *view, DashboardLoad loading, bool force)
{
    if (auto *progress = dynamic_cast<ProgressView *>(view)) progress->refreshWorkspace(loading, force);
}

void focusProgressPlan(QWidget *view, const QString &plan, const QString &progress)
{
    if (auto *workspace = dynamic_cast<ProgressView *>(view)) workspace->focusPlan(plan, progress);
}

void synchronizeProgressView(QWidget *view, const QString &basis)
{
    if (auto *progress = dynamic_cast<ProgressView *>(view)) progress->synchronize(basis);
}

QWidget *makeProgressView(const DashboardConnection &connection, bool vietnamese, QSettings &preferences,
                          QWidget *parent, std::function<void()> snapshotChanged,
                          std::function<void(const QString &)> openPlan)
{
    auto *progress = new ProgressView(connection, vietnamese, preferences, parent);
    progress->snapshotChanged = std::move(snapshotChanged);
    progress->openPlan = std::move(openPlan);
    return progress;
}
