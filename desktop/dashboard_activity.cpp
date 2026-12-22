#include "dashboard_activity.h"
#include "dashboard_columns.h"
#include "dashboard_status.h"
#include "dashboard_typography.h"

#include "dashboard_workflow.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateEdit>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include "dashboard_icons.h"
#include <QMouseEvent>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTextDocument>
#include <QStandardItemModel>
#include <QTableView>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QXmlStreamWriter>
#include <QtMath>
#include <algorithm>
#include <iterator>
#include <utility>

namespace {
constexpr int PageSize = 40;
constexpr int SortRole = Qt::UserRole + 1;

QString pretty(const QJsonObject &value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson());
}

class ActivityChart final : public QWidget {
public:
    explicit ActivityChart(QWidget *parent) : QWidget(parent)
    {
        setMinimumHeight(104);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
    }

    void setData(const QJsonObject &buckets)
    {
        const auto changed = observed_ != buckets;
        if (!changed && painted_) return;
        observed_ = buckets;
        painted_ = true;
        days_.clear();
        for (auto day = buckets.constBegin(); day != buckets.constEnd(); ++day) {
            const auto counts = day.value().toObject();
            for (auto count = counts.constBegin(); count != counts.constEnd(); ++count)
                if (count.value().toInt() > 0) days_[day.key()][count.key()] = count.value().toInt();
        }
        setVisible(!days_.isEmpty());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto ink = palette().color(QPalette::Text);
        const qreal widthPer = qMax<qreal>(0.01, (width() - 24.0) / qMax<qsizetype>(1, days_.size()));
        const auto metrics = fontMetrics();
        const int axis = height() - metrics.height() - 8;
        const int labelWidth = metrics.horizontalAdvance(QStringLiteral("00-00")) + 8;
        const int labelInterval = qMax(1, qCeil(labelWidth / widthPer));
        int max = 1;
        for (const auto &day : days_) {
            int total = 0;
            for (int count : day) total += count;
            max = qMax(max, total);
        }
        p.setPen(palette().color(QPalette::Mid));
        p.drawLine(12, axis, width() - 12, axis);
        const QMap<QString,QColor> colors{{"PASS", QColor("#16836f")}, {"FAIL", QColor("#c34458")},
            {"BLOCKED", QColor("#c28623")}, {"CANCELLED", QColor("#677d9b")}, {"NOT_RUN", QColor("#617587")}};
        int group = 0;
        for (auto day = days_.cbegin(); day != days_.cend(); ++day, ++group) {
            int bottom = axis - 1;
            const qreal left = 12 + group * widthPer;
            for (auto status = day->cbegin(); status != day->cend(); ++status) {
                const int bar = qMax(2, (axis - 12) * status.value() / max);
                const auto inset = qMin<qreal>(3, widthPer / 5);
                const QRectF rect(left + inset, bottom - bar, widthPer - 2 * inset, bar);
                p.fillRect(rect, colors.value(status.key(), palette().color(QPalette::Highlight)));
                bottom -= bar;
            }
            if (group % labelInterval == 0 && width() >= labelWidth) {
                p.setPen(ink);
                const auto labelLeft = qBound(0., left + (widthPer - labelWidth) / 2, qreal(width() - labelWidth));
                p.drawText(QRectF(labelLeft, axis + 5, labelWidth, metrics.height()), Qt::AlignCenter, day.key().right(5));
            }
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const qreal widthPer = qMax<qreal>(0.01, (width() - 24.0) / qMax<qsizetype>(1, days_.size()));
        if (event->position().x() < 12) return;
        const int group = (event->position().x() - 12) / widthPer;
        if (days_.isEmpty() || group < 0 || group >= days_.size()) return;
        const auto day = std::next(days_.cbegin(), group);
        QStringList tooltip{day.key() + " UTC"};
        for (auto status = day->cbegin(); status != day->cend(); ++status)
            tooltip << status.key() + ": " + QString::number(status.value());
        QToolTip::showText(event->globalPosition().toPoint(), tooltip.join("\n"), this);
    }

private:
    QJsonObject observed_;
    bool painted_ = false;
    QMap<QString,QMap<QString,int>> days_;
};

QString csvCell(QString value)
{
    // Spreadsheet applications can otherwise interpret an untrusted string as a formula.
    const auto trimmed = value.trimmed();
    if ((!trimmed.isEmpty() && QStringLiteral("=+-@").contains(trimmed.front())) ||
        (!value.isEmpty() && QStringLiteral("\t\r\n").contains(value.front())))
        value.prepend('\'');
    return '"' + value.replace('"', "\"\"") + '"';
}

const QStringList SummaryFields{"runId", "checkId", "kind", "status", "state", "startedAt",
    "completedAt", "durationMs", "repository", "revision", "reportPath"};

QString summaryValue(const QJsonObject &run, const QString &key)
{
    const auto value = run.value(key);
    return value.isDouble() ? QString::number(value.toDouble(), 'g', 16) : value.toString();
}

QByteArray summaryCsv(const QJsonArray &runs)
{
    QByteArray bytes = QByteArray::fromHex("efbbbf");
    bytes += "workload,result,state,started,repository,run_id\r\n";
    for (const auto &item : runs) {
        const auto run = item.toObject();
        QStringList cells;
        for (const auto *field : {"checkId", "status", "state", "startedAt", "repository", "runId"})
            cells << csvCell(run.value(field).toString());
        bytes += (cells.join(',') + "\r\n").toUtf8();
    }
    return bytes;
}

bool writeSpreadsheet(QIODevice &output, const QJsonArray &runs)
{
    QXmlStreamWriter xml(&output);
    const auto ns = QStringLiteral("urn:schemas-microsoft-com:office:spreadsheet");
    xml.writeStartDocument();
    xml.writeProcessingInstruction("mso-application", "progid=\"Excel.Sheet\"");
    xml.writeStartElement("Workbook");
    xml.writeDefaultNamespace(ns);
    xml.writeNamespace(ns, "ss");
    xml.writeStartElement("Worksheet");
    xml.writeAttribute(ns, "Name", "Run summaries");
    xml.writeStartElement("Table");
    const auto cell = [&xml, &ns](const QString &value, const QString &type) {
        xml.writeStartElement("Cell");
        xml.writeStartElement("Data");
        xml.writeAttribute(ns, "Type", type);
        xml.writeCharacters(value);
        xml.writeEndElement();
        xml.writeEndElement();
    };
    xml.writeStartElement("Row");
    for (const auto &field : SummaryFields) cell(field, "String");
    xml.writeEndElement();
    for (const auto &item : runs) {
        const auto run = item.toObject();
        xml.writeStartElement("Row");
        for (const auto &field : SummaryFields)
            cell(summaryValue(run, field), run.value(field).isDouble() ? "Number" : "String");
        xml.writeEndElement();
    }
    xml.writeEndDocument();
    return !xml.hasError();
}

bool writePdf(QIODevice &output, const QJsonArray &runs, const QString &title, const QStringList &labels)
{
    QPdfWriter writer(&output);
    writer.setTitle(title);
    writer.setCreator("CIRNET Testing");
    writer.setResolution(72);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(36, 36, 36, 36), QPageLayout::Point);
    const auto page = writer.pageLayout().paintRectPixels(writer.resolution());
    QTextDocument document;
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    document.setDefaultTextOption(option);
    document.setPageSize(page.size());
    document.setDocumentMargin(0);
    QTextCursor cursor(&document);
    QTextBlockFormat titleFormat;
    titleFormat.setHeadingLevel(1);
    cursor.setBlockFormat(titleFormat);
    cursor.insertText(title);
    for (const auto &item : runs) {
        const auto run = item.toObject();
        QTextBlockFormat heading;
        heading.setHeadingLevel(2);
        heading.setTopMargin(12);
        heading.setBottomMargin(5);
        cursor.insertBlock(heading);
        cursor.insertText(run.value("runId").toString());
        for (int column = 1; column < SummaryFields.size(); ++column) {
            const auto value = summaryValue(run, SummaryFields.at(column));
            if (value.isEmpty()) continue;
            cursor.insertBlock(QTextBlockFormat{});
            cursor.insertText(labels.at(column) + QStringLiteral("  ") + value);
        }
    }
    QPainter painter;
    if (!painter.begin(&writer)) return false;
    const int pageCount = document.pageCount();
    for (int number = 0; number < pageCount; ++number) {
        if (number && !writer.newPage()) return false;
        painter.save();
        const QPoint offset(0, number * page.height());
        const QRect clip(offset, page.size());
        painter.translate(-offset);
        painter.setClipRect(clip);
        document.drawContents(&painter, clip);
        painter.restore();
    }
    return painter.end();
}

bool commitBytes(const QString &path, const QByteArray &content)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size() && file.commit();
}
}

DashboardActivity::DashboardActivity(DashboardConnection source, QSettings &preferences, bool vietnamese, Mode mode,
                                     QWidget *parent)
    : QWidget(parent), source_(std::move(source)), target_(source_), preferences_(preferences), vietnamese_(vietnamese),
      monitor_(mode == Mode::Monitor), overview_(mode == Mode::Overview)
{
    if (overview_) {
        state_ = new DashboardStatus("overviewRunStatus");
        state_->setParent(this);
        debounce_ = new QTimer(this);
        hide();
        return;
    }
    setObjectName(monitor_ ? "monitoringActivity" : "reportLibrary");
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setObjectName("activityScroll");
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->viewport()->setObjectName("dashboardViewport");
    scroll->viewport()->setAttribute(Qt::WA_StyledBackground);
    outer->addWidget(scroll);
    auto *body = new QWidget;
    body->setObjectName("dashboardContent");
    auto *layout = new QVBoxLayout(body);
    contentLayout_ = layout;
    scroll->setWidget(body);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(9);
    auto *filters = new DashboardControlRow;
    search_ = new QLineEdit;
    search_->setClearButtonEnabled(true);
    search_->setObjectName("activitySearch");
    search_->setMaxLength(256);
    kind_ = new DashboardComboBox;
    kind_->setObjectName("activityKind");
    verdict_ = new DashboardComboBox;
    verdict_->setObjectName("activityVerdict");
    period_ = new DashboardComboBox;
    period_->setObjectName("activityPeriod");
    repositoryFilter_ = new DashboardComboBox;
    repositoryFilter_->setObjectName("activityRepositoryFilter");
    customDates_ = new QWidget;
    auto *dates = new QHBoxLayout(customDates_);
    dates->setContentsMargins(0, 0, 0, 0);
    from_ = new QDateEdit(QDateTime::currentDateTimeUtc().date());
    to_ = new QDateEdit(QDateTime::currentDateTimeUtc().date());
    for (auto *field : {from_, to_}) {
        field->setCalendarPopup(true);
        field->setDisplayFormat("yyyy-MM-dd");
        dates->addWidget(field);
    }
    customDates_->hide();
    refresh_ = new QPushButton;
    refresh_->setObjectName("activityRefresh");
    if (!monitor_) {
        back_ = new QPushButton;
        back_->setObjectName("activityReturnToDashboard");
        back_->hide();
        filters->addWidget(back_);
        connect(back_, &QPushButton::clicked, this, [this] {
            setReturnToDashboard(false);
            if (returnToDashboard) returnToDashboard();
        });
    }
    filters->addWidget(search_, 1);
    filters->addWidget(refresh_);
    layout->addLayout(filters);
    auto *facets = new DashboardControlRow;
    facets->addWidget(kind_);
    facets->addWidget(verdict_);
    facets->addWidget(period_);
    facets->addWidget(repositoryFilter_);
    layout->addLayout(facets);
    layout->addWidget(customDates_, 0, Qt::AlignLeft);
    state_ = new DashboardStatus("activityState");
    layout->addWidget(state_);
    summary_ = new QLabel;
    summary_->setObjectName("activitySummary");
    summary_->setProperty("role", "panelTitle");
    summary_->setWordWrap(true);
    layout->addWidget(summary_);
    summary_->setVisible(monitor_);
    if (monitor_) {
        plans_ = new QLabel;
        plans_->setObjectName("activityPlans");
        plans_->setWordWrap(true);
        plans_->setTextFormat(Qt::PlainText);
        plans_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(plans_);
        chart_ = new ActivityChart(this);
        chart_->setObjectName("activityChart");
        chart_->hide();
        layout->addWidget(chart_);
        benchmarkTrend_ = new QLabel;
        benchmarkTrend_->setObjectName("benchmarkTrend");
        benchmarkTrend_->setWordWrap(true);
        benchmarkTrend_->setTextFormat(Qt::PlainText);
        benchmarkTrend_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(benchmarkTrend_);
    }
    auto *split = new QSplitter(Qt::Vertical);
    table_ = new QTableView;
    table_->setObjectName("activityRuns");
    state_->attachPlaceholder(table_->viewport());
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(monitor_ ? QAbstractItemView::SingleSelection : QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSortingEnabled(true);
    table_->setAlternatingRowColors(true);
    table_->verticalHeader()->hide();
    auto *header = table_->horizontalHeader();
    header->setSectionsMovable(true);
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header, &QWidget::customContextMenuRequested, this, [this, header](const QPoint &position) {
        showColumnsMenu(header->viewport()->mapToGlobal(position));
    });
    model_ = new QStandardItemModel(0, 7, table_);
    model_->setSortRole(SortRole);
    table_->setModel(model_);
    table_->sortByColumn(3, Qt::DescendingOrder);
    if (!header->restoreState(preferences_.value(preferencesKey("columns")).toByteArray()) ||
        header->hiddenSectionCount() == model_->columnCount()) {
        for (int column = 0; column < model_->columnCount(); ++column) table_->showColumn(column);
    }
    const auto saveHeader = [this, header] {
        preferences_.setValue(preferencesKey("columns"), header->saveState());
    };
    new DashboardColumns(table_, preferences_, preferencesKey("columnWidths"), {160, 76, 95, 138, 82, 130, 160}, false);
    connect(header, &QHeaderView::sectionMoved, this, saveHeader);
    connect(header, &QHeaderView::sortIndicatorChanged, this, saveHeader);
    split->addWidget(table_);
    if (!monitor_) {
        detail_ = new DashboardCodeView;
        detail_->setObjectName("activityDetail");
        detail_->setReadOnly(true);
        detail_->setTabChangesFocus(true);
        split->addWidget(detail_);
    }
    layout->addWidget(split, 1);
    auto *empty = new QFrame;
    empty->setObjectName("panel");
    auto *emptyLayout = new QVBoxLayout(empty);
    emptyLayout->setContentsMargins(16, 14, 16, 14);
    emptyTitle_ = new QLabel;
    emptyTitle_->setObjectName("panelTitle");
    emptyTitle_->setWordWrap(true);
    emptyLayout->addWidget(emptyTitle_);
    emptyHelp_ = new QLabel;
    emptyHelp_->setObjectName("meta");
    emptyHelp_->setWordWrap(true);
    emptyLayout->addWidget(emptyHelp_);
    layout->addWidget(empty, 1, Qt::AlignTop);

    auto *actions = new DashboardControlRow;
    previous_ = new QPushButton;
    next_ = new QPushButton;
    columns_ = new QPushButton;
    columns_->setObjectName("activityColumns");
    views_ = new QPushButton;
    views_->setObjectName("activitySavedFilters");
    copy_ = new QPushButton;
    copy_->setObjectName("activityCopyRunId");
    actions->addWidget(previous_);
    actions->addWidget(next_);
    actions->addStretch();
    actions->addWidget(columns_);
    actions->addWidget(views_);
    actions->addWidget(copy_);
    layout->addLayout(actions);
    const auto openColumns = [this] { showColumnsMenu(columns_->mapToGlobal(QPoint(0, columns_->height()))); };
    connect(columns_, &QPushButton::clicked, this, openColumns);
    auto *columnShortcut = new QShortcut(QKeySequence("Alt+C"), table_);
    columnShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(columnShortcut, &QShortcut::activated, this, openColumns);
    connect(views_, &QPushButton::clicked, this, [this] { applySavedFilters(); });
    connect(copy_, &QPushButton::clicked, this, [this] {
        const auto run = selected().value("runId").toString();
        if (!run.isEmpty()) QApplication::clipboard()->setText(run);
    });
    if (!monitor_) {
        auto *reportActions = new DashboardControlRow;
        baseline_ = new DashboardComboBox;
        baseline_->setObjectName("activityBaseline");
        inspect_ = new QPushButton;
        inspect_->setObjectName("activityInspect");
        compare_ = new QPushButton;
        compare_->setObjectName("activityCompare");
        export_ = new QPushButton;
        export_->setObjectName("activityExport");
        reportActions->addWidget(baseline_, 1);
        reportActions->addWidget(inspect_);
        reportActions->addWidget(compare_);
        reportActions->addWidget(export_);
        layout->addLayout(reportActions);
        connect(inspect_, &QPushButton::clicked, this, [this] { command("Status"); });
        connect(compare_, &QPushButton::clicked, this, [this] { command("Compare"); });
        connect(export_, &QPushButton::clicked, this, [this] { exportSelection(); });
        connect(table_, &QTableView::doubleClicked, this, [this] { command("Status"); });
        connect(baseline_, &QComboBox::currentIndexChanged, this, [this] { updateActions(); });
    } else {
        connect(table_, &QTableView::activated, this, [this](const QModelIndex &index) {
            const auto row = index.siblingAtColumn(0).data(Qt::UserRole).toJsonObject();
            if (!stale_ && runActivated && !row.value("runId").toString().isEmpty()) runActivated(row);
        });
    }
    debounce_ = new QTimer(this);
    debounce_->setInterval(350);
    debounce_->setSingleShot(true);
    connect(search_, &QLineEdit::textChanged, this, [this] { filtersChanged(); debounce_->start(); });
    connect(debounce_, &QTimer::timeout, this, [this] { refresh(); });
    for (auto *option : {kind_, verdict_, period_, repositoryFilter_})
        connect(option, &QComboBox::currentIndexChanged, this, [this] {
            customDates_->setVisible(period_->currentData() == "custom");
            filtersChanged();
            refresh();
        });
    for (auto *field : {from_, to_})
        connect(field, &QDateEdit::dateChanged, this, [this] { filtersChanged(); debounce_->start(); });
    connect(refresh_, &QPushButton::clicked, this, [this] { refresh(); });
    connect(previous_, &QPushButton::clicked, this, [this] {
        stale_ = true;
        offset_ = qMax(0, offset_ - PageSize);
        refresh();
    });
    connect(next_, &QPushButton::clicked, this, [this] {
        if (nextOffset_ < 0) return;
        stale_ = true;
        offset_ = nextOffset_;
        refresh();
    });
    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        if (drawing_) return;
        updateBaseline();
        updateActions();
    });
    retranslate(vietnamese);
    updateActions();
}

QString DashboardActivity::text(const char *en, const char *vi) const
{
    return QString::fromUtf8(vietnamese_ ? vi : en);
}

QString DashboardActivity::preferencesKey(const char *key) const
{
    return QStringLiteral("runWorkspace/%1/%2").arg(monitor_ ? "activity" : "reports", key);
}

void DashboardActivity::retranslate(bool vietnamese)
{
    vietnamese_ = vietnamese;
    if (overview_) return;
    const auto replace = [](QComboBox *field, const QList<QPair<QString, QString>> &options) {
        const QSignalBlocker block(field);
        const auto old = field->currentData();
        field->clear();
        for (const auto &[title, key] : options) field->addItem(title, key);
        field->setCurrentIndex(qMax(0, field->findData(old)));
    };
    search_->setPlaceholderText(text("Search workload or run ID", "Tìm phép kiểm hoặc ID lượt chạy"));
    search_->setAccessibleName(search_->placeholderText());
    replace(kind_, {{text("All workloads", "Mọi phép kiểm"), {}}, {text("Tests", "Kiểm thử"), "test"},
        {text("Analysis", "Phân tích"), "analysis"}, {text("Benchmarks", "Đo kiểm"), "software-benchmark"}});
    replace(verdict_, {{text("All results", "Mọi kết quả"), {}}, {"PASS", "PASS"}, {"FAIL", "FAIL"}, {"BLOCKED", "BLOCKED"},
        {"NOT_RUN", "NOT_RUN"}, {"CANCELLED", "CANCELLED"}});
    replace(period_, {{text("Any date", "Mọi ngày"), {}}, {text("Today (UTC)", "Hôm nay (UTC)"), "1"},
        {text("Last 7 days", "7 ngày qua"), "7"}, {text("Last 30 days", "30 ngày qua"), "30"},
        {text("Custom dates (UTC)", "Khoảng ngày (UTC)"), "custom"}});
    repositoryFilter_->setAccessibleName(text("Repository filter", "Lọc kho mã"));
    from_->setAccessibleName(text("From date (UTC)", "Từ ngày (UTC)"));
    to_->setAccessibleName(text("Through date (UTC)", "Đến ngày (UTC)"));
    setRepositoryChoices(registeredRepositories_);
    refresh_->setText(text("Refresh runs", "Làm mới lượt chạy"));
    previous_->setText(text("Previous", "Trang trước"));
    next_->setText(text("Next", "Trang sau"));
    columns_->setText(text("Columns", "Cột"));
    columns_->setToolTip(text("Show or hide columns (Alt+C)", "Hiện hoặc ẩn cột (Alt+C)"));
    views_->setText(text("Filters", "Bộ lọc"));
    views_->setToolTip(text("Save or apply a set of filters", "Lưu hoặc áp dụng một bộ lọc"));
    copy_->setText(text("Copy Run ID", "Chép ID lượt chạy"));
    kind_->setAccessibleName(text("Workload type", "Loại phép kiểm"));
    verdict_->setAccessibleName(text("Run result", "Kết quả lượt chạy"));
    period_->setAccessibleName(text("Date range", "Khoảng ngày"));
    model_->setHorizontalHeaderLabels({text("Workload", "Phép kiểm"), text("Result", "Kết quả"),
        text("State", "Trạng thái"), text("Started", "Bắt đầu"), text("Elapsed", "Thời lượng"),
        text("Repository", "Kho mã"), text("Run ID", "ID lượt chạy")});
    if (back_) back_->setText(text("Back to run monitoring", "Về Theo dõi lượt chạy"));
    from_->setAccessibleName(text("From date (UTC)", "Từ ngày (UTC)"));
    to_->setAccessibleName(text("Through date (UTC)", "Đến hết ngày (UTC)"));
    if (inspect_) {
        baseline_->setAccessibleName(text("Compatible baseline", "Mốc đo tương thích"));
        baseline_->setPlaceholderText(text("No compatible baseline in view", "Trang này không có mốc tương thích"));
        inspect_->setText(text("Inspect", "Kiểm tra"));
        compare_->setText(text("Compare", "So sánh"));
        export_->setText(text("Export", "Xuất"));
    }
}

void DashboardActivity::showColumnsMenu(const QPoint &position)
{
    QMenu menu(this);
    auto *header = table_->horizontalHeader();
    for (int visual = 0; visual < header->count(); ++visual) {
        const int column = header->logicalIndex(visual);
        auto *item = menu.addAction(model_->headerData(column, Qt::Horizontal).toString());
        item->setCheckable(true);
        item->setChecked(!table_->isColumnHidden(column));
        item->setEnabled(!item->isChecked() || header->hiddenSectionCount() < header->count() - 1);
        connect(item, &QAction::toggled, this, [this, header, column](bool visible) {
            table_->setColumnHidden(column, !visible);
            preferences_.setValue(preferencesKey("columns"), header->saveState());
        });
    }
    menu.addSeparator();
    if (auto *columns = table_->findChild<DashboardColumns *>())
        columns->addSizingActions(menu);
    menu.exec(position);
}

void DashboardActivity::applySavedFilters()
{
    QMenu menu(this);
    auto *save = menu.addAction(dashboardMenuIcon(DashboardGlyph::Save, menu), text("Save current filters", "Lưu bộ lọc hiện tại"));
    auto *apply = menu.addAction(dashboardMenuIcon(DashboardGlyph::Filter, menu), text("Apply saved filters", "Áp dụng bộ lọc đã lưu"));
    auto *clear = menu.addAction(dashboardMenuIcon(DashboardGlyph::Remove, menu), text("Clear filters", "Xóa bộ lọc"));
    const auto key = preferencesKey("savedFilters");
    const auto saved = preferences_.value(key).toMap();
    apply->setEnabled(!saved.isEmpty());
    const auto *action = menu.exec(views_->mapToGlobal(QPoint(0, views_->height())));
    if (action == save) preferences_.setValue(key, currentFilters());
    else if (action == apply || action == clear) applyFilters(action == apply ? saved : QVariantMap{});
}

QVariantMap DashboardActivity::currentFilters() const
{
    if (overview_) return {};
    return {{"search", search_->text()}, {"kind", kind_->currentData()}, {"verdict", verdict_->currentData()},
            {"period", period_->currentData()}, {"repository", repositoryFilter_->currentData()},
            {"from", from_->date()}, {"to", to_->date()}};
}

QVariantMap DashboardActivity::requestFilters() const
{
    const auto current = currentFilters();
    QVariantMap filters;
    for (const auto *key : {"search", "kind", "verdict", "period", "repository"}) {
        const auto value = current.value(key).toString().trimmed();
        if (!value.isEmpty()) filters.insert(key, value);
    }
    if (filters.value("period") == "custom") {
        filters.insert("from", current.value("from"));
        filters.insert("to", current.value("to"));
    }
    return filters;
}

void DashboardActivity::applyFilters(const QVariantMap &filters)
{
    const QSignalBlocker searchBlock(search_), kindBlock(kind_), verdictBlock(verdict_), periodBlock(period_);
    const QSignalBlocker repoBlock(repositoryFilter_), fromBlock(from_), toBlock(to_);
    search_->setText(filters.value("search").toString());
    kind_->setCurrentIndex(qMax(0, kind_->findData(filters.value("kind"))));
    verdict_->setCurrentIndex(qMax(0, verdict_->findData(filters.value("verdict"))));
    period_->setCurrentIndex(qMax(0, period_->findData(filters.value("period"))));
    repositoryFilter_->setCurrentIndex(qMax(0, repositoryFilter_->findData(filters.value("repository"))));
    if (filters.value("from").toDate().isValid()) from_->setDate(filters.value("from").toDate());
    if (filters.value("to").toDate().isValid()) to_->setDate(filters.value("to").toDate());
    customDates_->setVisible(period_->currentData() == "custom");
    filtersChanged();
    refresh();
}

void DashboardActivity::filtersChanged()
{
    exactRun_.clear();
    inspectFocusedRun_ = false;
    offset_ = 0;
    nextOffset_ = -1;
    ++observationGeneration_;
    observedAt_ = 0;
    stale_ = true;
    if (!overview_) table_->selectionModel()->clear();
    updateActions();
}

void DashboardActivity::focusRun(const QString &runId, const QString &repository)
{
    if (runId.isEmpty()) return;
    const QSignalBlocker searchBlock(search_), kindBlock(kind_), verdictBlock(verdict_), periodBlock(period_);
    search_->setText(runId);
    kind_->setCurrentIndex(0);
    verdict_->setCurrentIndex(0);
    period_->setCurrentIndex(0);
    customDates_->hide();
    const QSignalBlocker repoBlock(repositoryFilter_);
    const auto path = QDir::cleanPath(QDir::fromNativeSeparators(repository));
    const auto index = repository.isEmpty() ? -1 : repositoryFilter_->findData(path);
    repositoryFilter_->setCurrentIndex(index >= 0 ? index : repositoryFilter_->findData("*"));
    filtersChanged();
    exactRun_ = runId;
    inspectFocusedRun_ = detail_ != nullptr;
    refresh();
}

void DashboardActivity::focusWorkload(const QString &kind, const QVariantMap &sourceFilters)
{
    auto filters = sourceFilters;
    filters.insert("kind", kind);
    applyFilters(filters);
}

void DashboardActivity::setReturnToDashboard(bool enabled)
{
    if (back_) back_->setVisible(enabled);
}

void DashboardActivity::setRepositoryChoices(const QStringList &paths)
{
    if (overview_) return;
    const auto selected = repositoryFilter_->currentData();
    registeredRepositories_ = paths;
    repositories_.clear();
    for (const auto &path : registeredRepositories_)
        if (!path.isEmpty()) repositories_.append(QDir::cleanPath(QDir::fromNativeSeparators(path)));
    if (!target_.repository.isEmpty())
        repositories_.append(QDir::cleanPath(QDir::fromNativeSeparators(target_.repository)));
    repositories_.removeDuplicates();
    const QSignalBlocker guard(repositoryFilter_);
    repositoryFilter_->clear();
    repositoryFilter_->addItem(text("Selected repository", "Kho mã đang chọn"), QString{});
    repositoryFilter_->addItem(text("All registered repositories", "Mọi kho mã đã đăng ký"), "*");
    for (const auto &path : std::as_const(repositories_)) {
        repositoryFilter_->addItem(QFileInfo(path).fileName(), path);
        repositoryFilter_->setItemData(repositoryFilter_->count() - 1, path, Qt::ToolTipRole);
    }
    repositoryFilter_->setCurrentIndex(qMax(0, repositoryFilter_->findData(selected)));
}

void DashboardActivity::setRepository(const QString &path, const QString &revision)
{
    if (target_.repository == path && target_.revision == revision) return;
    target_.repository = path;
    target_.revision = revision;
    setRepositoryChoices(registeredRepositories_);
    aggregate_ = {};
    observation_ = {};
    observationError_.clear();
    filtersChanged();
    runs_ = {};
    drawRuns(runs_);
    if (detail_) detail_->clear();
    if (path.isEmpty())
        state_->setStatus(DashboardStatus::State::Idle,
            text("Select a local repository to view runs.", "Chọn kho mã cục bộ để xem lượt chạy."));
    if (isVisible()) refresh();
    else cancelActivityRead();
}

void DashboardActivity::setOverviewScope(const QString &path, const QString &revision, const QJsonObject &revisions)
{
    if (target_.repository == path && target_.revision == revision && overviewRevisions_ == revisions) return;
    const auto key = [this] {
        return QJsonDocument(QJsonArray{target_.repository, target_.revision, overviewRevisions_}).toJson(QJsonDocument::Compact);
    };
    const auto now = QDateTime::currentMSecsSinceEpoch();
    for (auto i = overviewCache_.begin(); i != overviewCache_.end();) {
        if (now - i.value().second >= 30000) i = overviewCache_.erase(i);
        else ++i;
    }
    if (!stale_ && !observation_.isEmpty() && now - observedAt_ < 30000) {
        if (overviewCache_.size() >= 8) overviewCache_.erase(overviewCache_.begin());
        overviewCache_.insert(key(), {observation_, observedAt_});
    }
    overviewRevisions_ = revisions;
    setRepository(path, revision);
    cancelActivityRead();
    observation_ = {};
    observationError_.clear();
    filtersChanged();
    const auto cached = overviewCache_.value(key());
    if (!cached.first.isEmpty()) {
        observation_ = cached.first;
        aggregate_ = observation_.value("summary").toObject();
        runs_ = observation_.value("runs").toArray();
        nextOffset_ = observation_.value("nextOffset").toInt(-1);
        observedAt_ = cached.second;
        stale_ = false;
    }
}

QJsonObject DashboardActivity::selected() const
{
    const auto rows = table_->selectionModel()->selectedRows(0);
    return rows.size() == 1 ? rows.first().data(Qt::UserRole).toJsonObject() : QJsonObject{};
}

QJsonArray DashboardActivity::selectedRuns() const
{
    auto rows = table_->selectionModel()->selectedRows(0);
    std::sort(rows.begin(), rows.end(), [](const auto &left, const auto &right) { return left.row() < right.row(); });
    QJsonArray result;
    for (const auto &index : rows) result.append(index.data(Qt::UserRole).toJsonObject());
    return result;
}

void DashboardActivity::updateBaseline()
{
    if (!baseline_) return;
    const QSignalBlocker block(baseline_);
    const auto previous = baseline_->currentData();
    baseline_->clear();
    const auto row = selected();
    const auto benchmark = row.value("benchmark").toObject();
    const auto key = benchmark.value("compatibilityKey").toString();
    if (row.value("status") != "PASS" || row.value("reportPath").toString().isEmpty() || key.isEmpty() ||
        benchmark.value("measurementStatus") != "MEASURED" || benchmark.value("medianMs").toDouble() <= 0)
        return;
    for (const auto &item : runs_) {
        const auto entry = item.toObject();
        const auto sample = entry.value("benchmark").toObject();
        if (row.value("runId") == entry.value("runId") || row.value("repository") != entry.value("repository") ||
            entry.value("status") != "PASS" || entry.value("reportPath").toString().isEmpty() ||
            sample.value("compatibilityKey") != key || sample.value("measurementStatus") != "MEASURED" ||
            sample.value("medianMs").toDouble() <= 0)
            continue;
        const auto run = entry.value("runId").toString();
        baseline_->addItem(run.left(12), run);
        baseline_->setItemData(baseline_->count() - 1, run, Qt::ToolTipRole);
    }
    baseline_->setCurrentIndex(qMax(0, baseline_->findData(previous)));
}

void DashboardActivity::updateActions()
{
    if (overview_) return;
    const auto selection = selected();
    const auto id = selection.value("runId").toString();
    const bool completed = !selection.value("reportPath").toString().isEmpty();
    const bool waiting = interactiveBusy();
    const bool actionable = !waiting && !stale_;
    previous_->setEnabled(!waiting && offset_ > 0);
    next_->setEnabled(actionable && nextOffset_ >= 0);
    copy_->setEnabled(actionable && !id.isEmpty());
    const bool hasRuns = model_->rowCount() > 0;
    const bool initialLoad = readingActivity_ && !observedAt_ && !hasRuns;
    table_->parentWidget()->setVisible(hasRuns || initialLoad);
    emptyTitle_->parentWidget()->setVisible(!hasRuns && !initialLoad);
    const bool filtered = !exactRun_.isEmpty() || !search_->text().trimmed().isEmpty()
        || !kind_->currentData().toString().isEmpty() || !verdict_->currentData().toString().isEmpty()
        || !period_->currentData().toString().isEmpty() || !repositoryFilter_->currentData().toString().isEmpty();
    emptyTitle_->setText(waiting ? text("Reading local runs…", "Đang đọc lượt chạy cục bộ…")
        : filtered ? text("No matches in this view", "Không có kết quả phù hợp")
                   : text("Local verification results", "Kết quả kiểm chứng cục bộ"));
    emptyHelp_->setText(text("Complete a check in Testing or a workload in Benchmark to collect local results. Adjust the filters to find existing runs.",
                            "Hoàn tất một lượt trong Kiểm thử hoặc Đo kiểm để lưu kết quả cục bộ. Điều chỉnh bộ lọc để tìm lượt chạy đã lưu."));
    emptyHelp_->setVisible(!waiting);
    if (!inspect_) return;
    if (id != displayedRun_) {
        displayedRun_ = id;
        detail_->clear();
    }
    detail_->setVisible(!detail_->document()->isEmpty());
    inspect_->setEnabled(actionable && !selection.isEmpty());
    export_->setEnabled(actionable && table_->selectionModel()->hasSelection());
    compare_->setEnabled(actionable && completed && baseline_->count());
}

bool DashboardActivity::sharesObservation(const DashboardActivity &other) const
{
    const auto filters = requestFilters();
    return offset_ == other.offset_ && exactRun_.isEmpty() && other.exactRun_.isEmpty()
        && overviewRevisions_ == other.overviewRevisions_
        && target_.repository == other.target_.repository && target_.revision == other.target_.revision
        && filters == other.requestFilters()
        && (filters.value("repository") != "*" || repositories_ == other.repositories_);
}

bool DashboardActivity::reuseObservation(const DashboardActivity &other)
{
    if (busy_ || other.busy_ || other.stale_ || other.observedAt_ == 0 || observedAt_ > other.observedAt_
        || QDateTime::currentMSecsSinceEpoch() - other.observedAt_ >= 30000 || !sharesObservation(other)) return false;
    if (!stale_ && observedAt_ == other.observedAt_) return true;
    const bool changed = stale_ || runs_ != other.runs_;
    runs_ = other.runs_;
    aggregate_ = other.aggregate_;
    observation_ = other.observation_;
    observationError_.clear();
    nextOffset_ = other.nextOffset_;
    observedAt_ = other.observedAt_;
    stale_ = false;
    state_->setStatus(runs_.isEmpty() ? DashboardStatus::State::Empty : DashboardStatus::State::Success,
                      other.state_->text());
    if (changed) drawRuns(runs_);
    else updateActions();
    if (observationChanged) observationChanged();
    return true;
}

void DashboardActivity::expireObservation()
{
    overviewCache_.clear();
    observedAt_ = 0;
    stale_ = true;
    ++observationGeneration_;
    if (readingActivity_) cancelActivityRead();
    if (isVisible()) refresh(DashboardLoad::Background);
}

bool DashboardActivity::interactiveBusy() const
{
    return busy_ && (!readingActivity_ || !observedAt_);
}

void DashboardActivity::cancelActivityRead()
{
    if (!activityRead_) return;
    activityRead_->cancel();
    activityRead_->deleteLater();
    activityRead_.clear();
    readingActivity_ = false;
    busy_ = false;
    state_->setStatus(DashboardStatus::State::Cancelled,
        text("Refresh cancelled.", "Đã hủy làm mới."));
}

void DashboardActivity::refreshIfStale(int seconds, DashboardLoad loading)
{
    if (QDateTime::currentMSecsSinceEpoch() - observedAt_ < seconds * 1000) return;
    if (!busy_) refresh(loading);
}

void DashboardActivity::refresh(DashboardLoad loading)
{
    debounce_->stop();
    const bool foreground = loading == DashboardLoad::Foreground;
    if (busy_) {
        if (!foreground) return;
        if (!readingActivity_) {
            queued_ = true;
            return;
        }
        if (requestedGeneration_ == observationGeneration_) {
            if (activityRead_) activityRead_->setLoading(loading);
            updateActions();
            return;
        }
        cancelActivityRead();
    }
    if (target_.repository.isEmpty()) return;
    readingActivity_ = true;
    requestedGeneration_ = observationGeneration_;
    busy_ = true;
    updateActions();
    const bool showSkeleton = runs_.isEmpty() && !observedAt_;
    state_->setStatus(showSkeleton ? DashboardStatus::State::Loading : DashboardStatus::State::Refreshing,
        text("Reading local run evidence…", "Đang đọc bằng chứng lượt chạy…"), showSkeleton);
    QJsonObject request{{"limit", PageSize}, {"offset", offset_}};
    const auto filters = requestFilters();
    const auto kind = filters.value("kind").toString();
    const auto status = filters.value("verdict").toString();
    if (!kind.isEmpty()) request.insert("kind", kind);
    if (!status.isEmpty()) request.insert("status", status);
    const auto search = filters.value("search").toString();
    if (!search.isEmpty()) request.insert("search", search);
    const auto period = filters.value("period");
    if (period == "custom") {
        request.insert("from", filters.value("from").toDate().toString(Qt::ISODate));
        request.insert("to", filters.value("to").toDate().toString(Qt::ISODate));
    } else if (const int days = period.toInt(); days > 0) {
        request.insert("from", QDateTime::currentDateTimeUtc().date().addDays(1 - days).toString(Qt::ISODate));
        request.insert("to", QDateTime::currentDateTimeUtc().date().toString(Qt::ISODate));
    }
    const auto repository = filters.value("repository").toString();
    if (repository == "*") request.insert("repositories", QJsonArray::fromStringList(repositories_));
    else if (!repository.isEmpty()) request.insert("repositories", QJsonArray{repository});
    if (!overviewRevisions_.isEmpty()) {
        request.insert("repositories", QJsonArray::fromStringList(overviewRevisions_.keys()));
        request.insert("workingRevisions", overviewRevisions_);
    }
    const auto generation = observationGeneration_;
    activityRead_ = requestVerification(this, source_, target_, vietnamese_, "Activity", request, [this, generation](const auto &response, const auto &error) {
        activityRead_.clear();
        busy_ = false;
        readingActivity_ = false;
        bool inspect = false;
        if (generation == observationGeneration_) {
            observedAt_ = QDateTime::currentMSecsSinceEpoch();
            const auto result = response.value("result").toObject();
            if (response.value("status") == "PASS") {
                const auto previousRuns = runs_;
                const auto previousAggregate = aggregate_;
                runs_ = result.value("runs").toArray();
                aggregate_ = result.value("summary").toObject();
                observation_ = result;
                observationError_.clear();
                nextOffset_ = result.value("nextOffset").toInt(-1);
                if (!exactRun_.isEmpty()) {
                    QJsonArray matches;
                    for (const auto &item : runs_) {
                        if (item.toObject().value("runId") == exactRun_) matches.append(item);
                    }
                    runs_ = matches;
                    nextOffset_ = -1;
                }
                const bool update = stale_ || previousRuns != runs_ || previousAggregate != aggregate_;
                stale_ = false;
                if (update) drawRuns(runs_);
                auto message = runs_.isEmpty() ?
                    (exactRun_.isEmpty() ? text("No matching local runs.", "Chưa có lượt chạy cục bộ phù hợp.")
                         : text("Run ID %1 was not found in this observation.", "Không tìm thấy ID %1 trong lần quan sát này.")
                               .arg(exactRun_))
                    : text("%1 local matches · %2", "%1 lượt chạy cục bộ · %2")
                        .arg(exactRun_.isEmpty() ? result.value("total").toInt() : runs_.size())
                        .arg(result.value("observedAt").toString());
                if (result.value("truncated").toBool() || result.value("unreadable").toInt() > 0)
                    message += text(" · Partial scan; totals are provisional", " · Chỉ quét một phần; tổng số là tạm thời");
                const auto unreadable = result.value("unreadable").toInt();
                if (unreadable > 0)
                    message += text(" · %1 unreadable", " · %1 mục không đọc được").arg(unreadable);
                state_->setStatus(runs_.isEmpty() ? DashboardStatus::State::Empty : DashboardStatus::State::Success, message);
                inspect = inspectFocusedRun_ && !runs_.isEmpty();
                if (inspect) inspectFocusedRun_ = false;
                if (runObservation) runObservation(result);
            } else {
                stale_ = true;
                const auto reason = error.isEmpty() ? response.value("reason").toString(response.value("status").toString()) : error;
                observationError_ = reason;
                state_->setStatus(runs_.isEmpty() ? DashboardStatus::State::Error : DashboardStatus::State::Stale,
                    (runs_.isEmpty() ? text("Unavailable · ", "Không khả dụng · ")
                                    : text("Previous observation · ", "Quan sát trước · ")) + reason);
            }
            if (observationChanged) observationChanged();
        } else {
            state_->setStatus(DashboardStatus::State::Idle, {});
        }
        updateActions();
        if (inspect && generation == observationGeneration_) command("Status");
        if (std::exchange(queued_, false)) refresh();
    }, loading);
    if (observationChanged) observationChanged();

}

void DashboardActivity::drawRuns(const QJsonArray &runs)
{
    if (overview_) return;
    QSet<QString> keep;
    if (exactRun_.isEmpty()) {
        for (const auto &item : selectedRuns()) keep.insert(item.toObject().value("runId").toString());
    } else {
        keep.insert(exactRun_);
    }
    const auto previousCurrent = table_->currentIndex().siblingAtColumn(0).data(Qt::UserRole).toJsonObject().value("runId");
    const int scroll = table_->verticalScrollBar()->value();
    QHash<QString, int> rowsById;
    for (int row = 0; row < model_->rowCount(); ++row)
        rowsById.insert(model_->index(row, 0).data(Qt::UserRole).toJsonObject().value("runId").toString(), row);
    QSet<QString> incoming;
    for (const auto &entry : runs) incoming.insert(entry.toObject().value("runId").toString());
    const bool updateInPlace = runs.size() == model_->rowCount() && incoming.size() == runs.size()
        && !incoming.contains(QString{}) && std::all_of(incoming.cbegin(), incoming.cend(),
            [&rowsById](const QString &id) { return rowsById.contains(id); });
    auto *header = table_->horizontalHeader();
    bool sortChanged = false;
    drawing_ = true;
    table_->setUpdatesEnabled(false);
    if (!updateInPlace) {
        table_->setSortingEnabled(false);
        model_->removeRows(0, model_->rowCount());
    }
    for (const auto &entry : runs) {
        auto run = entry.toObject();
        const auto state = run.value("state").toString();
        const auto verdict = run.value("status").toString();
        const bool current = state == "Running" || state == "Cancelling";
        const auto progress = run.value("totalSteps").toInt();
        const auto label = current && progress > 0
            ? state + QStringLiteral(" · %1/%2").arg(run.value("completedSteps").toInt()).arg(progress) : state;
        const auto started = QDateTime::fromString(run.value("startedAt").toString(), Qt::ISODateWithMs);
        const auto duration = run.value("durationMs");
        const auto elapsedMs = duration.isDouble() ? duration.toDouble()
            : current && started.isValid() ? double(qMax<qint64>(0, started.msecsTo(QDateTime::currentDateTimeUtc()))) : -1;
        const auto elapsed = duration.isDouble() ? QString::number(duration.toDouble() / 1000, 'f', 1) + " s"
            : elapsedMs >= 0 ? QString::number(elapsedMs / 1000, 'f', 0) + " s" : QString{};
        const QStringList values{run.value("checkId").toString(), current ? QString{} : verdict, label,
            started.isValid() ? started.toLocalTime().toString("yyyy-MM-dd HH:mm") : QString{}, elapsed,
            QFileInfo(run.value("repository").toString()).fileName(), run.value("runId").toString()};
        if (!updateInPlace) model_->insertRow(model_->rowCount());
        const int row = updateInPlace ? rowsById.value(run.value("runId").toString()) : model_->rowCount() - 1;
        for (int column = 0; column < values.size(); ++column) {
            const auto index = model_->index(row, column);
            const auto &value = values.at(column);
            const QVariant typed = column == 3 ? QVariant(started.isValid() ? started.toMSecsSinceEpoch() : qint64(0))
                : column == 4 ? QVariant(elapsedMs) : QVariant(value);
            const bool changedSortValue = index.data(SortRole) != typed;
            const bool changedRecord = column == 0 && index.data(Qt::UserRole).toJsonObject() != run;
            if (updateInPlace && !changedSortValue && !changedRecord && index.data().toString() == value) continue;
            QMap<int, QVariant> roles{{Qt::DisplayRole, value}, {Qt::ToolTipRole, value}, {SortRole, typed}};
            if (column == 0) roles.insert(Qt::UserRole, run);
            model_->setItemData(index, roles);
            sortChanged |= changedSortValue && column == header->sortIndicatorSection();
        }
    }
    if (!updateInPlace) table_->setSortingEnabled(true);
    else if (sortChanged) model_->sort(header->sortIndicatorSection(), header->sortIndicatorOrder());
    auto *selection = table_->selectionModel();
    int visual = 0;
    while (visual < header->count() - 1 && table_->isColumnHidden(header->logicalIndex(visual))) ++visual;
    QModelIndex focus;
    for (int row = 0; row < model_->rowCount(); ++row) {
        const auto id = model_->index(row, 0).data(Qt::UserRole).toJsonObject().value("runId");
        if (!keep.contains(id.toString())) continue;
        const auto index = model_->index(row, header->logicalIndex(visual));
        selection->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        if (!focus.isValid() || id == previousCurrent) focus = index;
    }
    if (focus.isValid()) {
        selection->setCurrentIndex(focus, QItemSelectionModel::NoUpdate);
        if (!exactRun_.isEmpty()) table_->scrollTo(focus);
    }
    if (exactRun_.isEmpty()) table_->verticalScrollBar()->setValue(scroll);
    table_->setUpdatesEnabled(true);
    drawing_ = false;
    updateBaseline();
    updateActions();
    if (!monitor_) return;
    const auto active = aggregate_.value("active");
    const auto passed = aggregate_.value("testsPassed").toInt();
    const auto decided = aggregate_.value("testsDecided").toInt();
    summary_->setText(active.isDouble()
        ? text("Active in filtered runs: %1  ·  Test pass rate: %2",
               "Đang chạy trong bộ lọc: %1  ·  Tỷ lệ kiểm thử đạt: %2").arg(active.toInt())
              .arg(decided ? QStringLiteral("%1% (%2/%3)").arg(100 * passed / decided).arg(passed).arg(decided)
                           : text("Unavailable", "Chưa có số liệu"))
        : text("Filtered totals unavailable", "Chưa có số liệu tổng hợp theo bộ lọc"));
    static_cast<ActivityChart *>(chart_)->setData(aggregate_.value("daily").toObject());
    const auto oldest = QDateTime::fromString(aggregate_.value("oldestActiveAt").toString(), Qt::ISODateWithMs);
    if (oldest.isValid()) {
        summary_->setText(summary_->text() + text("  ·  Oldest active %1 s", "  ·  Lượt chạy lâu nhất %1 giây")
            .arg(qMax<qint64>(0, oldest.secsTo(QDateTime::currentDateTimeUtc()))));
    }
    const auto pair = aggregate_.value("benchmarkPair").toArray();
    QString trend, tooltip;
    if (pair.size() == 2) {
        const auto candidate = pair.at(0).toObject();
        const auto baseline = pair.at(1).toObject();
        const double latest = candidate.value("medianMs").toDouble();
        const double previous = baseline.value("medianMs").toDouble();
        if (previous > 0 && latest > 0) {
            trend = QStringLiteral("%1 p50: %2 → %3 ms (%4%)")
                .arg(candidate.value("workload").toString()).arg(previous, 0, 'f', 3).arg(latest, 0, 'f', 3)
                .arg((latest / previous - 1) * 100, 0, 'f', 1);
            QStringList metrics;
            for (const auto &[field, label] : QList<QPair<QString,QString>>{
                     {"p95Ms", "p95"}, {"meanMs", text("Mean", "Trung bình")},
                     {"minMs", "Min"}, {"maxMs", "Max"}}) {
                if (!baseline.value(field).isDouble() || !candidate.value(field).isDouble()) continue;
                metrics << QStringLiteral("%1: %2 → %3 ms").arg(label)
                    .arg(baseline.value(field).toDouble(), 0, 'f', 3)
                    .arg(candidate.value(field).toDouble(), 0, 'f', 3);
                if (field == "p95Ms") trend += "  ·  " + metrics.last();
            }
            metrics << baseline.value("runId").toString() << candidate.value("runId").toString();
            tooltip = metrics.join(QChar(10));
        }
    }
    benchmarkTrend_->setText(trend.isEmpty()
        ? text("Two compatible measurements are needed in the filtered runs.",
               "Cần hai phép đo tương thích trong các lượt chạy theo bộ lọc.") : trend);
    benchmarkTrend_->setToolTip(tooltip);
}

void DashboardActivity::setPlanObservation(const QJsonObject &observation)
{
    if (!plans_) return;
    const auto result = observation.value("data").toObject();
    if (observation.value("status") != "PASS" || !result.value("activePlans").isDouble()) {
        plans_->setText(text("Current plans unavailable", "Kế hoạch hiện tại không khả dụng"));
        return;
    }
    QStringList lines{text("Active plans: %1   ·   Blocked: %2   ·   Technically verified: %3",
                           "Kế hoạch đang làm: %1   ·   Bị chặn: %2   ·   Đã kiểm chứng kỹ thuật: %3")
        .arg(result.value("activePlans").toInt()).arg(result.value("blockedPlans").toInt())
        .arg(result.value("technicallyVerifiedPlans").toInt())};
    lines << text("Roadmap criteria passed: %1/%2   ·   Owner acceptance unavailable",
                  "Tiêu chí lộ trình đạt: %1/%2   ·   Chưa có dữ liệu nghiệm thu")
        .arg(result.value("criteriaPassed").toInt()).arg(result.value("criteriaTotal").toInt());
    for (const auto &item : result.value("roadmapProgress").toArray()) {
        if (lines.size() >= 5) break;
        const auto group = item.toObject();
        lines << QStringLiteral("%1 · %2/%3").arg(group.value("title").toString())
            .arg(group.value("criteriaPassed").toInt()).arg(group.value("criteriaTotal").toInt());
    }
    for (const auto &item : result.value("progress").toArray()) {
        if (lines.size() >= 8) break;
        const auto progress = item.toObject();
        if (progress.value("status") != "blocked") continue;
        const auto blockers = progress.value("blockers").toArray();
        const auto reason = blockers.isEmpty() ? progress.value("summary").toString() : blockers.first().toString();
        lines << QStringLiteral("%1 · %2").arg(progress.value("planId").toString(), reason);
    }
    plans_->setText(lines.join(QChar(10)));
}

void DashboardActivity::command(const QString &action)
{
    const auto row = selected();
    if (row.isEmpty() || interactiveBusy() || stale_ || !detail_) return;
    cancelActivityRead();
    auto runTarget = target_;
    runTarget.repository = row.value("repository").toString();
    runTarget.revision = row.value("revision").toString();
    QJsonObject request{{"runId", row.value("runId")}};
    if (action == "Compare") {
        if (!baseline_->count()) return;
        request.insert("baselineRunId", baseline_->currentData().toString());
    }
    const auto generation = observationGeneration_;
    const auto id = row.value("runId").toString();
    busy_ = true;
    updateActions();
    requestVerification(this, source_, runTarget, vietnamese_, action, request, [this, generation, id](const auto &reply, const auto &error) {
        busy_ = false;
        if (generation == observationGeneration_ && selected().value("runId") == id)
            detail_->setPlainText(error.isEmpty() ? pretty(reply) : error);
        updateActions();
        if (std::exchange(queued_, false)) refresh();
    });
}

void DashboardActivity::exportSelection()
{
    if (interactiveBusy() || stale_) return;
    cancelActivityRead();
    const auto runs = selectedRuns();
    if (runs.isEmpty()) return;
    const auto run = runs.size() == 1 ? runs.first().toObject() : QJsonObject{};
    const auto id = run.value("runId").toString();
    QMenu menu(this);
    auto *full = menu.addAction(dashboardMenuIcon(DashboardGlyph::Evidence, menu), text("Full run report (JSON)", "Báo cáo đầy đủ (JSON)"));
    full->setEnabled(!run.value("reportPath").toString().isEmpty());
    full->setToolTip(text("Select one run with a completed report.", "Chọn một lượt chạy có báo cáo hoàn chỉnh."));
    menu.setToolTipsVisible(true);
    menu.addSeparator();
    auto *json = menu.addAction(dashboardMenuIcon(DashboardGlyph::List, menu), text("Run summaries (JSON)", "Tóm tắt lượt chạy (JSON)"));
    auto *csv = menu.addAction(dashboardMenuIcon(DashboardGlyph::Columns, menu), text("Run summaries (CSV)", "Tóm tắt lượt chạy (CSV)"));
    auto *spreadsheet = menu.addAction(dashboardMenuIcon(DashboardGlyph::Columns, menu), text("Run summaries (Excel XML)", "Tóm tắt lượt chạy (Excel XML)"));
    auto *pdf = menu.addAction(dashboardMenuIcon(DashboardGlyph::Book, menu), text("Run summaries (PDF)", "Tóm tắt lượt chạy (PDF)"));
    const auto *action = menu.exec(export_->mapToGlobal(QPoint(0, export_->height())));
    if (!action) return;
    const auto suffix = action == csv ? QStringLiteral("csv") : action == spreadsheet ? QStringLiteral("xml")
        : action == pdf ? QStringLiteral("pdf") : QStringLiteral("json");
    const auto filter = action == spreadsheet ? text("Excel XML (*.xml)", "Excel XML (*.xml)")
        : QStringLiteral("%1 (*.%2)").arg(suffix.toUpper(), suffix);
    const auto path = chooseReportExportPath(this, action == full ? text("Export full run report", "Xuất báo cáo đầy đủ")
        : text("Export %1 selected run summaries", "Xuất %1 tóm tắt lượt chạy đã chọn").arg(runs.size()), filter, suffix);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().compare(suffix, Qt::CaseInsensitive) != 0) {
        detail_->setPlainText(text("Use a .%1 file for this format.", "Dùng tệp .%1 cho định dạng này.").arg(suffix));
        return;
    }
    for (const auto &item : runs) {
        if (reportExportOverwritesSource(path, item.toObject().value("reportPath").toString())) {
            detail_->setPlainText(text("Choose a path outside the selected run's source report.",
                                       "Chọn đường dẫn khác với báo cáo gốc của lượt chạy đã chọn."));
            return;
        }
    }

    if (action == full) {
        // The save dialog can process a scheduled refresh before the export starts.
        if (interactiveBusy()) return;
        cancelActivityRead();
        auto runTarget = target_;
        runTarget.repository = run.value("repository").toString();
        runTarget.revision = run.value("revision").toString();
        const auto generation = observationGeneration_;
        busy_ = true;
        updateActions();
        requestVerification(this, source_, runTarget, vietnamese_, "Export", {{"runId", id}},
            [this, id, path, generation](const auto &reply, const auto &error) {
                busy_ = false;
                const auto report = reply.value("result").toObject().value("report").toObject();
                const bool valid = reply.value("status") == "PASS" && report.value("runId") == id;
                const bool written = valid && commitBytes(path, QJsonDocument(report).toJson());
                if (generation == observationGeneration_ && selected().value("runId") == id) {
                    if (!valid) {
                        auto reason = error.isEmpty() ? reply.value("reason").toString() : error;
                        detail_->setPlainText(reason.isEmpty()
                            ? text("The completed report for this run could not be read.",
                                   "Không thể đọc báo cáo hoàn chỉnh của lượt chạy này.") : reason);
                    } else {
                        detail_->setPlainText(written
                            ? text("Full run report exported to %1", "Đã xuất báo cáo đầy đủ đến %1").arg(path)
                            : text("Could not write the export to %1", "Không thể ghi bản xuất vào %1").arg(path));
                    }
                }
                updateActions();
                if (std::exchange(queued_, false)) refresh();
            });
        return;
    }

    bool written = false;
    if (action == json) {
        written = commitBytes(path, QJsonDocument(runs).toJson());
    } else if (action == csv) {
        written = commitBytes(path, summaryCsv(runs));
    } else {
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            const QStringList labels{text("Run ID", "ID lượt chạy"), text("Workload", "Phép kiểm"),
                text("Type", "Loại"), text("Result", "Kết quả"), text("State", "Trạng thái"),
                text("Started", "Bắt đầu"), text("Completed", "Kết thúc"), text("Duration (ms)", "Thời lượng (ms)"),
                text("Repository", "Kho mã"), text("Revision", "Phiên bản"), text("Report path", "Đường dẫn báo cáo")};
            const bool encoded = action == spreadsheet ? writeSpreadsheet(file, runs)
                : writePdf(file, runs, text("Run summaries", "Tóm tắt lượt chạy"), labels);
            written = encoded && file.size() > 0 && file.commit();
        }
    }
    detail_->setPlainText(written
        ? text("Exported %1 run summaries to %2", "Đã xuất %1 tóm tắt lượt chạy đến %2").arg(runs.size()).arg(path)
        : text("Could not write the export to %1", "Không thể ghi bản xuất vào %1").arg(path));
}
