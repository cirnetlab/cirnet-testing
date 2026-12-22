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
#include <QFormLayout>
#include <QHeaderView>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTextBrowser>
#include <QStyledItemDelegate>
#include <QStyleOptionComboBox>
#include <QStyleOptionViewItem>
#include <QResizeEvent>
#include <QRegularExpressionValidator>
#include <QLocale>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include "dashboard_icons.h"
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
#include <QWidgetAction>
#include <QtMath>
#include <algorithm>
#include <utility>

namespace {
constexpr int PageSize = 40;
constexpr int StateColumn = 2;
constexpr int RunIdColumn = 6;
constexpr int SortRole = Qt::UserRole + 1;
constexpr int TypeRole = Qt::UserRole + 2;

class ReportFilterCombo final : public DashboardComboBox {
public:
    explicit ReportFilterCombo(bool repository = false) : repository_(repository) {}

    QSize sizeHint() const override
    {
        auto size = DashboardComboBox::sizeHint();
        if (repository_) return size;
        const QFontMetricsF metrics(font(), this);
        int widest = 0;
        for (int i = 0; i < count(); ++i) widest = qMax(widest, dashboardTextWidth(metrics, itemText(i)));
        QStyleOptionComboBox option;
        initStyleOption(&option);
        size.setWidth(qMax(QComboBox::sizeHint().width(), style()->sizeFromContents(
            QStyle::CT_ComboBox, &option, QSize(widest + 4, size.height()), this).width()));
        return size;
    }

protected:
    QString caption() const override
    {
        const auto name = currentData(Qt::UserRole + 1).toString();
        return name.isEmpty() ? DashboardComboBox::caption() : name;
    }

private:
    bool repository_;
};

class ReportRows final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto label = index.data().toString();
        const auto type = index.data(TypeRole).toString();
        if ((index.column() != 1 || label.isEmpty()) && (index.column() != 0 || type.isEmpty())) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem cell(option);
        initStyleOption(&cell, index);
        cell.text.clear();
        const auto *style = cell.widget ? cell.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, cell.widget);
        painter->save();
        painter->setClipRect(cell.rect);
        const bool selected = cell.state.testFlag(QStyle::State_Selected);
        const auto role = selected ? QPalette::HighlightedText : QPalette::Text;
        const auto area = cell.rect.adjusted(8, 1, -8, -1);
        if (index.column() == 0) {
            auto primary = cell.font;
            primary.setWeight(QFont::DemiBold);
            painter->setFont(primary);
            painter->setPen(cell.palette.color(role));
            const int height = QFontMetrics(primary).height();
            const auto top = area.center().y() - height + 1;
            painter->drawText(QRect(area.left(), top, area.width(), height), Qt::AlignVCenter,
                QFontMetrics(primary).elidedText(label, Qt::ElideRight, area.width()));
            painter->setFont(cell.font);
            painter->drawText(QRect(area.left(), top + height, area.width(), cell.fontMetrics.height()), Qt::AlignVCenter,
                cell.fontMetrics.elidedText(type, Qt::ElideRight, area.width()));
        } else {
            const bool dark = cell.palette.color(QPalette::Base).lightness() < 128;
            const auto ink = label == "PASS" ? QColor(dark ? "#9de6c7" : "#146040")
                : label == "FAIL" ? QColor(dark ? "#ffadb9" : "#9d283e")
                : label == "BLOCKED" ? QColor(dark ? "#ffdb94" : "#754c04") : cell.palette.color(role);
            const auto background = label == "PASS" ? QColor(dark ? "#254b42" : "#ddf2e9")
                : label == "FAIL" ? QColor(dark ? "#592e3d" : "#fce5ea")
                : label == "BLOCKED" ? QColor(dark ? "#563f24" : "#f9ecd3")
                : cell.palette.color(selected ? QPalette::Highlight : QPalette::AlternateBase);
            const int height = cell.fontMetrics.height() + 4;
            const int width = qMin(area.width(), cell.fontMetrics.horizontalAdvance(label) + 12);
            const QRect badge(area.left(), area.center().y() - height / 2, width, height);
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(background);
            painter->drawRoundedRect(badge, 5, 5);
            painter->setPen(ink);
            painter->drawText(badge, Qt::AlignCenter, cell.fontMetrics.elidedText(label, Qt::ElideRight, width));
        }
        painter->restore();
    }
};

QString runKey(const QJsonObject &value)
{
    if (value.isEmpty()) return {};
    return value.value("repository").toString() + QChar(0) + value.value("runId").toString();
}

QDateTime activityTime(QString timestamp)
{
    // Qt rounds fractional seconds beyond milliseconds. Truncate before displaying UTC day boundaries.
    static const QRegularExpression excess(QStringLiteral("(\\.\\d{3})\\d+(?=Z|[+-])"));
    timestamp.replace(excess, QStringLiteral("\\1"));
    return QDateTime::fromString(timestamp, Qt::ISODateWithMs);
}

QString pretty(const QJsonObject &value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson());
}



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
    "completedAt", "durationMs", "repository", "revision", "reportPath", "profile", "reason"};

QString summaryValue(const QJsonObject &run, const QString &key)
{
    const auto value = run.value(key);
    return value.isDouble() ? QString::number(value.toDouble(), 'g', 16) : value.toString();
}

QByteArray summaryCsv(const QJsonArray &runs)
{
    QByteArray bytes = QByteArray::fromHex("efbbbf");
    bytes += (SummaryFields.join(',') + "\r\n").toUtf8();
    for (const auto &item : runs) {
        const auto run = item.toObject();
        QStringList cells;
        for (const auto &field : SummaryFields)
            cells << csvCell(summaryValue(run, field));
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
    if (monitor_) outer->addWidget(scroll);
    else {
        pages_ = new QStackedWidget;
        pages_->addWidget(scroll);
        outer->addWidget(pages_);
    }
    auto *body = new QWidget;
    body->setObjectName("dashboardContent");
    auto *layout = new QVBoxLayout(body);
    scroll->setWidget(body);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(9);
    auto *filters = new DashboardControlRow;
    search_ = new QLineEdit;
    search_->setClearButtonEnabled(true);
    search_->setObjectName("activitySearch");
    search_->setMaxLength(256);
    search_->addAction(dashboardMenuIcon(DashboardGlyph::Search, *search_), QLineEdit::LeadingPosition);
    kind_ = new ReportFilterCombo;
    kind_->setObjectName("activityKind");
    verdict_ = new ReportFilterCombo;
    verdict_->setObjectName(monitor_ ? "activityLifecycle" : "activityVerdict");
    period_ = new ReportFilterCombo;
    period_->setObjectName("activityPeriod");
    repositoryFilter_ = new ReportFilterCombo(true);
    repositoryFilter_->setObjectName("activityRepositoryFilter");
    customDates_ = new QWidget;
    auto *dates = new QHBoxLayout(customDates_);
    dates->setContentsMargins(0, 0, 0, 0);
    from_ = new QDateEdit(QDateTime::currentDateTimeUtc().date());
    from_->setObjectName("activityDateFrom");
    to_ = new QDateEdit(QDateTime::currentDateTimeUtc().date());
    to_->setObjectName("activityDateTo");
    for (auto *field : {from_, to_}) {
        field->setCalendarPopup(true);
        field->setDisplayFormat("yyyy-MM-dd");
        dates->addWidget(field);
    }
    rangeError_ = new QLabel;
    rangeError_->setWordWrap(true);
    rangeError_->hide();
    customDates_->hide();
    auto *fromLabel = new QLabel;
    auto *toLabel = new QLabel;
    fromLabel->setObjectName("activityDateFromLabel");
    toLabel->setObjectName("activityDateToLabel");
    fromLabel->setBuddy(from_);
    toLabel->setBuddy(to_);
    dates->insertWidget(0, fromLabel);
    dates->insertWidget(2, toLabel);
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
    filters->addWidget(search_);
    reportFilters_ = filters;
    reportFacets_ = new DashboardControlRow;
    filters->addWidget(repositoryFilter_);
    filters->addWidget(kind_);
    filters->addWidget(verdict_);
    if (!monitor_) filters->addWidget(period_);
    else {
        period_->setParent(body);
        period_->hide();
    }
    views_ = new QPushButton;
    views_->setObjectName("activitySavedFilters");
    filters->addStretch();
    filters->addWidget(views_);
    filters->addWidget(refresh_);
    layout->addLayout(filters);
    layout->addLayout(reportFacets_);
    layout->addWidget(customDates_, 0, Qt::AlignLeft);
    layout->addWidget(rangeError_);
    state_ = new DashboardStatus("activityState");
    layout->addWidget(state_);
    summary_ = new QLabel;
    summary_->setObjectName("activitySummary");
    summary_->setWordWrap(true);
    layout->addWidget(summary_);
    summary_->setVisible(monitor_);

    auto *split = new QSplitter(Qt::Vertical);
    table_ = new QTableView;
    table_->setObjectName("activityRuns");
    state_->attachPlaceholder(table_->viewport());
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(monitor_ ? QAbstractItemView::SingleSelection : QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSortingEnabled(false);
    table_->setItemDelegate(new ReportRows(table_));
    table_->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->setAlternatingRowColors(monitor_);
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
    header->setSectionsClickable(true);
    header->setSortIndicatorShown(true);
    header->setSortIndicator(sortColumn_, sortOrder_);
    header->restoreState(preferences_.value(preferencesKey("columns")).toByteArray());
    if (!monitor_) {
        table_->hideColumn(StateColumn);
        table_->hideColumn(RunIdColumn);
        if (header->sortIndicatorSection() == StateColumn || header->sortIndicatorSection() == RunIdColumn)
            header->setSortIndicator(sortColumn_, sortOrder_);
    }
    if (header->hiddenSectionCount() == model_->columnCount())
        table_->showColumn(0);
    const auto saveHeader = [this, header] {
        preferences_.setValue(preferencesKey("columns"), header->saveState());
    };
    new DashboardColumns(table_, preferences_, preferencesKey("columnWidths"), {175, 94, 103, 153, 90, 138, 112}, false);
    connect(header, &QHeaderView::sectionMoved, this, saveHeader);
    connect(header, &QHeaderView::sortIndicatorChanged, this, saveHeader);
    sortColumn_ = qBound(0, header->sortIndicatorSection(), model_->columnCount() - 1);
    sortOrder_ = header->sortIndicatorOrder();
    connect(header, &QHeaderView::sortIndicatorChanged, this, [this](int column, Qt::SortOrder order) {
        if (column < 0 || drawing_) return;
        sortColumn_ = column;
        sortOrder_ = order;
        offset_ = 0;
        pageLocations_.clear();
        ++observationGeneration_;
        stale_ = true;
        refresh();
    });
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(table_, &QWidget::customContextMenuRequested, this, &DashboardActivity::showRunMenu);
    split->addWidget(table_);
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
    previous_->setObjectName("activityPreviousPage");
    next_ = new QPushButton;
    next_->setObjectName("activityNextPage");
    columns_ = new QPushButton;
    columns_->setObjectName("activityColumns");
    selectionCount_ = new QLabel;
    pageCount_ = new QLabel;
    selectionCount_->setObjectName("activitySelectionCount");
    pageCount_->setObjectName("activityPageCount");
    actions->addWidget(selectionCount_);
    actions->addStretch();
    actions->addWidget(previous_);
    actions->addWidget(pageCount_);
    actions->addWidget(next_);
    actions->addWidget(columns_);

    const auto openColumns = [this] { showColumnsMenu(columns_->mapToGlobal(QPoint(0, columns_->height()))); };
    connect(columns_, &QPushButton::clicked, this, openColumns);
    auto *columnShortcut = new QShortcut(QKeySequence("Alt+C"), table_);
    columnShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(columnShortcut, &QShortcut::activated, this, openColumns);
    connect(views_, &QPushButton::clicked, this, [this] { applySavedFilters(); });

    if (!monitor_) {
        inspect_ = new QPushButton;
        inspect_->setObjectName("activityInspect");
        export_ = new QPushButton;
        export_->setObjectName("activityExport");
        actions->addWidget(inspect_);
        actions->addWidget(export_);
        connect(inspect_, &QPushButton::clicked, this, [this] { command("Status"); });
        connect(export_, &QPushButton::clicked, this, [this] { exportSelection(); });
        connect(table_, &QTableView::activated, this, [this] { command("Status"); });
        buildReportViewer();
    } else {
        connect(table_, &QTableView::activated, this, [this](const QModelIndex &index) {
            const auto row = index.siblingAtColumn(0).data(Qt::UserRole).toJsonObject();
            if (!stale_ && runActivated && !row.value("runId").toString().isEmpty()) runActivated(row);
        });
    }
    layout->addLayout(actions);
    debounce_ = new QTimer(this);
    debounce_->setInterval(350);
    debounce_->setSingleShot(true);
    const auto scheduleFilter = [this] { filtersChanged(); debounce_->start(); };
    connect(search_, &QLineEdit::textChanged, this, scheduleFilter);
    connect(debounce_, &QTimer::timeout, this, [this] { refresh(); });
    for (auto *option : {kind_, verdict_, period_, repositoryFilter_})
        connect(option, &QComboBox::currentIndexChanged, this, [this, option] {
            if (monitor_ && option == verdict_) legacyMonitorVerdict_.clear();
            customDates_->setVisible(!monitor_ && period_->currentData() == "custom");
            filtersChanged();
            refresh();
        });
    for (auto *field : {from_, to_})
        connect(field, &QDateEdit::dateChanged, this, [this] { filtersChanged(); debounce_->start(); });
    connect(refresh_, &QPushButton::clicked, this, [this] { refresh(); });
    connect(previous_, &QPushButton::clicked, this, [this] { changePage(qMax(0, offset_ - PageSize)); });
    connect(next_, &QPushButton::clicked, this, [this] { if (nextOffset_ >= 0) changePage(nextOffset_); });
    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        if (drawing_) return;
        updateActions();
    });
    retranslate(vietnamese);
    fitToolbar();
    updateActions();
}

void DashboardActivity::buildReportViewer()
{
    auto *viewer = new QWidget;
    viewer->setObjectName("activityReportViewer");
    auto *layout = new QVBoxLayout(viewer);
    layout->setContentsMargins(14, 12, 14, 12);
    auto *header = new DashboardControlRow;
    reportBack_ = new QPushButton;
    reportBack_->setObjectName("activityBackToReports");
    reportCopy_ = new QPushButton;
    reportExport_ = new QPushButton;
    reportExport_->setIcon(dashboardMenuIcon(DashboardGlyph::Save, *reportExport_));
    connect(reportExport_, &QPushButton::clicked, this, [this] { exportSelection(reportExport_); });
    header->addWidget(reportBack_);
    header->addStretch();
    header->addWidget(reportCopy_);
    header->addWidget(reportExport_);
    layout->addLayout(header);
    reportTitle_ = new QLabel;
    reportTitle_->setObjectName("activityReportTitle");
    reportTitle_->setTextFormat(Qt::PlainText);
    reportTitle_->setWordWrap(true);
    reportMeta_ = new QLabel;
    reportMeta_->setObjectName("meta");
    reportMeta_->setTextFormat(Qt::PlainText);
    reportMeta_->setWordWrap(true);
    layout->addWidget(reportTitle_);
    layout->addWidget(reportMeta_);
    reportTabs_ = new QTabWidget;
    reportTabs_->setObjectName("activityReportSections");
    reportTabs_->setUsesScrollButtons(true);
    for (int i = 0; i < 4; ++i) {
        auto *section = new QWidget;
        auto *body = new QVBoxLayout(section);
        body->setContentsMargins(8, 8, 8, 8);
        if (i == 1) {
            auto *controls = new DashboardControlRow;
            baseline_ = new DashboardComboBox;
            baseline_->setObjectName("activityBaseline");
            baseline_->setMaximumWidth(275);
            baselineRefresh_ = new QPushButton;
            baselineRefresh_->setObjectName("activityFindBaselines");
            compare_ = new QPushButton;
            compare_->setObjectName("activityCompare");
            controls->addWidget(baselineRefresh_);
            controls->addWidget(baseline_, 1);
            controls->addWidget(compare_);
            body->addLayout(controls);
            baselineStatus_ = new QLabel;
            baselineStatus_->setObjectName("activityBaselineStatus");
            baselineStatus_->setTextFormat(Qt::PlainText);
            baselineStatus_->setWordWrap(true);
            body->addWidget(baselineStatus_);
            connect(baselineRefresh_, &QPushButton::clicked, this, &DashboardActivity::findBaselines);
            connect(baseline_, &QComboBox::currentIndexChanged, this, [this] {
                if (!comparison_.isEmpty()) {
                    comparison_ = {};
                    baselineStatus_->setText(text("Baseline changed. Compare again.", "Mốc cơ sở đã đổi. Hãy so sánh lại."));
                    renderReport();
                }
                updateActions();
            });
            connect(compare_, &QPushButton::clicked, this, [this] { command("Compare"); });
        }
        auto *reader = new QTextBrowser;
        reader->setOpenLinks(false);
        reader->setOpenExternalLinks(false);
        reader->setReadOnly(true);
        body->addWidget(reader, 1);
        reportSections_.append(reader);
        reportTabs_->addTab(section, QString{});
    }
    detail_ = new DashboardCodeView;
    detail_->setObjectName("activityDetail");
    detail_->setReadOnly(true);
    detail_->setTabChangesFocus(true);
    reportTabs_->addTab(detail_, QString{});
    layout->addWidget(reportTabs_, 1);
    pages_->addWidget(viewer);
    connect(reportBack_, &QPushButton::clicked, this, [this] {
        pages_->setCurrentIndex(0);
        table_->setFocus(Qt::BacktabFocusReason);
    });
    connect(reportCopy_, &QPushButton::clicked, this, [this] {
        const auto id = displayedReport_.value("runId").toString();
        if (!id.isEmpty()) QApplication::clipboard()->setText(id);
    });
}

QString DashboardActivity::runType(const QString &kind) const
{
    if (kind == "test") return text("Testing", "Kiểm thử");
    if (kind == "analysis") return text("Analysis", "Phân tích");
    if (kind == "software-benchmark") return text("Benchmark", "Đo kiểm");
    return kind;
}

void DashboardActivity::renderReport()
{
    if (!reportTabs_ || displayedReport_.isEmpty()) return;
    const auto &row = displayedReport_;
    const auto &details = reportDetails_;
    const auto runId = row.value("runId").toString();
    const auto value = [&](const char *key) {
        return details.contains(key) ? summaryValue(details, key) : summaryValue(row, key);
    };
    const auto stamp = [](const QString &date) {
        const auto time = activityTime(date);
        return time.isValid() ? time.toUTC().toString("yyyy-MM-dd HH:mm:ss 'UTC'") : date;
    };
    const auto field = [](const QString &label, const QString &value) {
        return value.isEmpty() ? QString{} : QStringLiteral("<p><b>%1</b><br>%2</p>")
            .arg(label.toHtmlEscaped(), value.toHtmlEscaped().replace("\n", "<br>"));
    };
    const auto jsonField = [](const QJsonValue &value) {
        if (value.isObject()) return pretty(value.toObject());
        if (value.isArray()) return QString::fromUtf8(QJsonDocument(value.toArray()).toJson());
        return QString{};
    };
    const auto group = [&](const QString &label, const QString &body) {
        return body.isEmpty() ? QString{} : QStringLiteral("<h3>%1</h3>%2").arg(label.toHtmlEscaped(), body);
    };
    const auto set = [this](int section, const QString &html, const QString &fallback) {
        auto *reader = reportSections_.at(section);
        const int scroll = reader->verticalScrollBar()->value();
        if (html.isEmpty()) reader->setPlainText(fallback);
        else reader->setHtml(html);
        reader->verticalScrollBar()->setValue(scroll);
    };
    reportTitle_->setText(value("checkId"));
    reportMeta_->setText(QStringList{QFileInfo(value("repository")).fileName(), runType(value("kind")), stamp(value("startedAt"))}.join("  ·  "));
    const auto execution = value("state");
    const bool active = execution == "Running" || execution == "Cancelling";
    QString overview = field(text("Execution state", "Trạng thái thực thi"), execution);
    if (!active && row.value("completed").toBool(!row.value("reportPath").toString().isEmpty()))
        overview += field(text("Recorded technical result", "Kết quả kỹ thuật đã ghi"), value("status"));
    overview += field(text("Duration (ms)", "Thời lượng (ms)"), value("durationMs"));
    overview += field(text("Completed (UTC)", "Hoàn tất (UTC)"), stamp(value("completedAt")));
    overview += field(text("Run ID", "ID lượt chạy"), runId.left(12) + "…");
    overview += field(text("Reason", "Lý do"), value("reason"));
    if (!reportError_.isEmpty()) overview += field(text("Report availability", "Khả dụng của báo cáo"), reportError_);
    set(0, overview, {});

    QString results;
    const auto counts = details.value("counts").toObject();
    for (const auto &name : counts.keys())
        results += field(name, summaryValue(counts, name));
    const auto measure = details.value("benchmark").toObject();
    QString stats;
    stats += field(text("Measurement status", "Trạng thái phép đo"), summaryValue(measure, "measurementStatus"));
    stats += field(text("Workload", "Phép kiểm"), summaryValue(measure, "workload"));
    stats += field(text("Methodology", "Phương pháp đo"), summaryValue(measure, "methodology"));
    struct Metric { QString key, name, unit; };
    const QList<Metric> metrics{
        {"minMs", text("Minimum", "Nhỏ nhất"), "ms"}, {"meanMs", text("Mean", "Trung bình"), "ms"},
        {"medianMs", text("Median (p50)", "Trung vị (p50)"), "ms"}, {"p90Ms", "p90", "ms"},
        {"p95Ms", "p95", "ms"}, {"p99Ms", "p99", "ms"}, {"maxMs", text("Maximum", "Lớn nhất"), "ms"},
        {"totalMs", text("Total", "Tổng"), "ms"}, {"rangeMs", text("Range", "Khoảng biến thiên"), "ms"},
        {"standardDeviationMs", text("Standard deviation", "Độ lệch chuẩn"), "ms"},
        {"varianceMs2", text("Variance", "Phương sai"), QStringLiteral("ms²")},
        {"coefficientVariationPercent", text("Coefficient of variation", "Hệ số biến thiên"), "%"},
        {"throughput", text("Throughput", "Thông lượng"), {}},
        {"sampleCount", text("Samples", "Số mẫu"), {}}, {"warmupCount", text("Warm-ups", "Số lượt khởi động"), {}}
    };
    const auto cells = [](const QStringList &values, const QString &tag) {
        QString row = "<tr>";
        for (const auto &value : values) row += "<" + tag + " align='left'>" + value.toHtmlEscaped() + "</" + tag + ">";
        return row + "</tr>";
    };
    const auto metricTable = [&](const QStringList &headings, const QString &rows) {
        return rows.isEmpty() ? QString{} : "<table cellspacing='0' cellpadding='6' width='100%'>"
            + cells(headings, "th") + rows + "</table>";
    };
    QString measurementRows;
    for (const auto &metric : metrics) {
        if (!measure.value(metric.key).isDouble()) continue;
        const auto unit = metric.key == "throughput" ? summaryValue(measure, "throughputUnit") : metric.unit;
        measurementRows += cells({metric.name, summaryValue(measure, metric.key), unit}, "td");
    }
    stats += metricTable({text("Metric", "Chỉ số"), text("Value", "Giá trị"), text("Unit", "Đơn vị")}, measurementRows);
    const auto samples = [](const QJsonArray &values) {
        QStringList numbers;
        for (const auto &sample : values)
            if (sample.isDouble()) numbers << QString::number(sample.toDouble(), 'g', 8);
        return numbers.join(", ");
    };
    stats += field(text("Recorded samples (ms)", "Mẫu đã ghi (ms)"), samples(measure.value("samplesMs").toArray()));
    results += group(text("Measurement", "Phép đo"), stats);
    QString steps;
    for (const auto &item : details.value("steps").toArray()) {
        const auto step = item.toObject();
        QStringList entries;
        for (const auto &key : {"status", "exitCode", "durationMs", "reason"}) {
            const auto data = summaryValue(step, key);
            if (!data.isEmpty()) entries << QString::fromLatin1(key) + " · " + data;
        }
        steps += field(step.value("id").toString(), entries.join("\n"));
    }
    results += group(text("Steps", "Các bước"), steps);
    if (comparison_.value("compatible") == true) {
        QString compared = field(text("Baseline run", "Lượt cơ sở"), comparison_.value("baselineRunId").toString());
        compared += field(text("Median change (%)", "Thay đổi trung vị (%)"), summaryValue(comparison_, "changePercent"));
        QString comparisonRows;
        for (const auto &item : comparison_.value("metrics").toArray()) {
            const auto observation = item.toObject();
            const auto key = observation.value("metric").toString();
            const auto metric = std::find_if(metrics.cbegin(), metrics.cend(), [&](const auto &entry) { return entry.key == key; });
            if (metric == metrics.cend() || !observation.value("baseline").isDouble()
                || !observation.value("candidate").isDouble() || !observation.value("delta").isDouble()) continue;
            const auto unit = observation.value("unit").toString(metric->unit);
            const auto format = [&](const char *column) {
                const auto number = observation.value(column).toDouble();
                const auto sign = QByteArrayView(column) == "delta" && number > 0 ? "+" : "";
                return sign + QString::number(number, 'g', 8) + (unit.isEmpty() ? QString{} : " " + unit);
            };
            comparisonRows += cells({metric->name, format("baseline"), format("candidate"), format("delta")}, "td");
        }
        compared += metricTable({text("Metric", "Chỉ số"), text("Baseline", "Cơ sở"),
            text("Candidate", "Ứng viên"), text("Delta", "Chênh lệch")}, comparisonRows);
        if (comparison_.value("metrics").toArray().isEmpty())
            compared += field(text("Median delta (ms)", "Chênh lệch trung vị (ms)"), summaryValue(comparison_, "deltaMs"));
        compared += field(text("Baseline samples (ms)", "Mẫu cơ sở (ms)"), samples(comparison_.value("baselineSamplesMs").toArray()));
        compared += field(text("Candidate samples (ms)", "Mẫu ứng viên (ms)"), samples(comparison_.value("samplesMs").toArray()));
        results = group(text("Benchmark comparison", "Đối chiếu đo kiểm"), compared) + results;
    }
    set(1, results, text("No results were recorded for this run.", "Lượt chạy này chưa có kết quả được ghi."));
    QString provenance = field(text("Repository", "Kho mã"), value("repository"));
    provenance += field(text("Source revision", "Revision nguồn"), value("revision"));
    provenance += field(text("Verification profile SHA-256", "SHA-256 của cấu hình kiểm chứng"), summaryValue(row, "profile"));
    const auto plan = details.value("provenance").toObject();
    for (const auto &key : {"sourceMode", "runner", "fingerprint", "environmentSha256", "compiler"}) {
        const auto item = plan.value(key);
        provenance += field(QString::fromLatin1(key), item.isString() ? item.toString() : jsonField(item));
    }
    provenance += field(text("Compiler version", "Phiên bản trình biên dịch"), value("compilerVersion"));
    set(2, provenance, {});

    QString artifacts = field(text("Report path", "Đường dẫn báo cáo"), value("reportPath"));
    artifacts += field(text("Event log", "Nhật ký sự kiện"), value("logPath"));
    artifacts += field(text("Artifact publication", "Công bố hiện vật"), value("artifactPublicationReason"));
    const auto artifactSummary = details.value("artifactSummary").toObject();
    for (const auto &name : artifactSummary.keys()) {
        const auto item = artifactSummary.value(name);
        artifacts += field(name, item.isString() ? item.toString() : item.isDouble() ? summaryValue(artifactSummary, name) : jsonField(item));
    }
    for (const auto &item : details.value("steps").toArray()) {
        const auto step = item.toObject();
        QString streams;
        for (const auto &channel : {"stdout", "stderr"}) {
            const auto log = step.value(channel).toObject();
            for (const auto &name : {"path", "sha256", "bytes"})
                streams += field(QString::fromLatin1(channel) + " · " + QString::fromLatin1(name), summaryValue(log, name));
        }
        artifacts += group(step.value("id").toString(), streams);
    }
    set(3, artifacts, text("No artifacts or logs were recorded.", "Chưa ghi nhận hiện vật hoặc nhật ký."));
}

void DashboardActivity::fitToolbar()
{
    if (overview_) return;
    const bool compact = width() < 690;
    const auto caption = compact ? QString{} : refresh_->accessibleName();
    const int active = monitor_ ? int(!period_->currentData().toString().isEmpty()) + int(!legacyMonitorVerdict_.isEmpty())
                                : int(!workload_.isEmpty());
    const auto name = text("Filters", "Bộ lọc");
    views_->setAccessibleName(active ? text("Filters (%1 active)", "Bộ lọc (%1 đang dùng)").arg(active) : name);
    views_->setToolTip(views_->accessibleName());
    views_->setText(active ? (compact ? QString::number(active) : name + QStringLiteral(" (%1)").arg(active))
                           : (compact ? QString{} : name));
    if (refresh_->text() != caption) refresh_->setText(caption);
    for (auto *button : {views_, refresh_}) button->setFixedHeight(search_->sizeHint().height());
    const int available = width() - 48 - refresh_->sizeHint().width() - views_->sizeHint().width() - 24
        - (!back_ || back_->isHidden() ? 0 : back_->sizeHint().width() + 6);
    const int repositoryLimit = compact ? 180 : qMax(210, available - 240);
    const int repositoryWidth = qMin(repositoryLimit, repositoryFilter_->sizeHint().width());
    repositoryFilter_->setMaximumWidth(repositoryLimit);
    const int room = available - repositoryWidth;
    QList<QComboBox *> facets{kind_, verdict_};
    if (!monitor_) facets.append(period_);
    const int facetCount = int(facets.size());
    int optional = 6 * facetCount;
    for (const auto *filter : facets) optional += filter->sizeHint().width();
    const bool wrap = room - optional < 180;
    const int facetLimit = wrap ? qMax(145, (width() - 62) / facetCount) : QWIDGETSIZE_MAX;
    for (auto *filter : facets) filter->setMaximumWidth(facetLimit);
    if (wrap != filtersWrapped_) {
        filtersWrapped_ = wrap;
        for (auto *filter : facets) {
            if (wrap) {
                reportFilters_->removeWidget(filter);
                reportFacets_->addWidget(filter);
            } else {
                reportFacets_->removeWidget(filter);
                reportFilters_->insertWidget(reportFilters_->count() - 3, filter);
            }
        }
    }
    const int bounded = qBound(180, room - (wrap ? 0 : optional), 280);
    if (search_->width() != bounded || search_->maximumWidth() != bounded) search_->setFixedWidth(bounded);
}

void DashboardActivity::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    fitToolbar();
}

void DashboardActivity::showRunMenu(const QPoint &point)
{
    const auto index = table_->indexAt(point);
    if (!index.isValid() || stale_) return;
    auto *selection = table_->selectionModel();
    if (!selection->isRowSelected(index.row()))
        selection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QMenu menu(this);
    auto *open = menu.addAction(dashboardMenuIcon(DashboardGlyph::Open, menu), text("Open report", "Mở báo cáo"));
    const auto row = selected();
    const auto id = row.value("runId").toString();
    auto *copy = menu.addAction(dashboardMenuIcon(DashboardGlyph::List, menu), text("Copy Run ID", "Chép ID lượt chạy"));
    auto *save = export_ ? menu.addAction(dashboardMenuIcon(DashboardGlyph::Save, menu), export_->text()) : nullptr;
    open->setEnabled(inspect_ ? inspect_->isEnabled() : runActivated && !id.isEmpty());
    copy->setEnabled(!id.isEmpty());
    if (save) save->setEnabled(export_->isEnabled());
    const auto chosen = menu.exec(table_->viewport()->mapToGlobal(point));
    if (chosen == open) {
        if (inspect_) inspect_->click();
        else if (runActivated) runActivated(row);
    } else if (chosen == copy) QApplication::clipboard()->setText(id);
    else if (chosen && chosen == save) export_->click();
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
    search_->setPlaceholderText(text("Search runs", "Tìm lượt chạy"));
    search_->setAccessibleName(search_->placeholderText());
    replace(kind_, {{text("All workload types", "Mọi loại phép kiểm"), {}}, {text("Tests", "Kiểm thử"), "test"},
        {text("Analysis", "Phân tích"), "analysis"}, {text("Benchmarks", "Đo kiểm"), "software-benchmark"}});
    kind_->setItemData(0, text("All types", "Mọi loại"), Qt::UserRole + 1);
    if (monitor_)
        replace(verdict_, {{text("All run states", "Mọi trạng thái"), {}}, {text("Running", "Đang chạy"), "Running"},
            {text("Cancelling", "Đang hủy"), "Cancelling"}, {text("Interrupted", "Bị gián đoạn"), "Interrupted"}});
    else
        replace(verdict_, {{text("All results", "Mọi kết quả"), {}}, {"PASS", "PASS"}, {"FAIL", "FAIL"}, {"BLOCKED", "BLOCKED"},
            {"NOT_RUN", "NOT_RUN"}, {"CANCELLED", "CANCELLED"}});
    replace(period_, {{text("Any date", "Mọi ngày"), {}}, {text("Today", "Hôm nay"), "1"},
        {text("Last 7 days", "7 ngày qua"), "7"}, {text("Last 30 days", "30 ngày qua"), "30"},
        {text("Custom dates", "Khoảng ngày"), "custom"}});
    period_->setItemData(period_->findData("custom"), text("Custom", "Tùy chỉnh"), Qt::UserRole + 1);
    repositoryFilter_->setAccessibleName(text("Repository filter", "Lọc kho mã"));
    from_->setAccessibleName(text("From date (UTC)", "Từ ngày (UTC)"));
    to_->setAccessibleName(text("Through date (UTC)", "Đến ngày (UTC)"));
    setRepositoryChoices(registeredRepositories_);
    refresh_->setAccessibleName(text("Refresh", "Làm mới"));
    refresh_->setToolTip(refresh_->accessibleName());
    refresh_->setText(refresh_->accessibleName());
    refresh_->setIcon(dashboardMenuIcon(DashboardGlyph::Refresh, *refresh_));
    previous_->setText(QStringLiteral("‹"));
    previous_->setAccessibleName(text("Previous page", "Trang trước"));
    previous_->setToolTip(previous_->accessibleName());
    next_->setText(QStringLiteral("›"));
    next_->setAccessibleName(text("Next page", "Trang sau"));
    next_->setToolTip(next_->accessibleName());
    rangeError_->setText(text("From must be on or before To (UTC).", "Ngày bắt đầu phải trước hoặc bằng ngày kết thúc (UTC)."));
    customDates_->findChild<QLabel *>("activityDateFromLabel")->setText(text("From", "Từ ngày"));
    customDates_->findChild<QLabel *>("activityDateToLabel")->setText(text("Through (UTC)", "Đến hết ngày (UTC)"));
    columns_->setText(text("Columns", "Cột"));
    columns_->setToolTip(text("Show or hide columns (Alt+C)", "Hiện hoặc ẩn cột (Alt+C)"));
    views_->setIcon(dashboardMenuIcon(DashboardGlyph::Filter, *views_));
    fitToolbar();
    kind_->setAccessibleName(text("Workload type", "Loại phép kiểm"));
    verdict_->setAccessibleName(monitor_ ? text("Run lifecycle", "Vòng đời lượt chạy") : text("Run result", "Kết quả lượt chạy"));
    period_->setAccessibleName(text("Date range", "Khoảng ngày"));
    model_->setHorizontalHeaderLabels({text("Workload", "Phép kiểm"), text("Result", "Kết quả"),
        text("State", "Trạng thái"), text("Started (UTC)", "Bắt đầu (UTC)"), text("Duration", "Thời lượng"),
        text("Repository", "Kho mã"), text("Run ID", "ID lượt chạy")});
    if (back_) back_->setText(text("Back to run monitoring", "Về Theo dõi lượt chạy"));
    from_->setAccessibleName(text("From date (UTC)", "Từ ngày (UTC)"));
    to_->setAccessibleName(text("Through date (UTC)", "Đến hết ngày (UTC)"));
    if (inspect_) {
        baseline_->setAccessibleName(text("Compatible baseline", "Mốc đo tương thích"));
        baseline_->setPlaceholderText(text("Compatible baselines", "Các mốc tương thích"));
        baselineRefresh_->setText(text("Find baselines", "Tìm mốc đối chiếu"));
        reportBack_->setText(text("‹  Run reports", "‹  Báo cáo lượt chạy"));
        reportCopy_->setText(text("Copy Run ID", "Chép ID lượt chạy"));
        const QStringList sections{text("Overview", "Tổng quan"), text("Results", "Kết quả"), text("Provenance", "Nguồn gốc"),
            text("Artifacts && logs", "Hiện vật và nhật ký"), text("Raw JSON", "JSON gốc")};
        for (int i = 0; i < sections.size(); ++i) reportTabs_->setTabText(i, sections.at(i));
        renderReport();
        inspect_->setText(text("Open report", "Mở báo cáo"));
        compare_->setText(text("Compare", "So sánh"));
        export_->setText(text("Export", "Xuất"));
        reportExport_->setText(export_->text());
    }
}

void DashboardActivity::showColumnsMenu(const QPoint &position)
{
    QMenu menu(this);
    auto *header = table_->horizontalHeader();
    for (int visual = 0; visual < header->count(); ++visual) {
        const int column = header->logicalIndex(visual);
        if (!monitor_ && (column == StateColumn || column == RunIdColumn)) continue;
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
    if (!monitor_) {
        auto *entry = new QWidgetAction(&menu);
        auto *field = new QLineEdit;
        field->setObjectName("activityWorkloadId");
        field->setMaxLength(80);
        field->setClearButtonEnabled(true);
        field->setMinimumWidth(220);
        field->setPlaceholderText(text("Exact workload ID", "ID phép kiểm chính xác"));
        field->setAccessibleName(field->placeholderText());
        field->setValidator(new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}"), field));
        field->setText(workload_);
        connect(field, &QLineEdit::textChanged, this, [this](const QString &value) {
            workload_ = value;
            filtersChanged();
            debounce_->start();
        });
        entry->setDefaultWidget(field);
        menu.addAction(entry);
        menu.addSeparator();
    } else {
        auto *entry = new QWidgetAction(&menu);
        auto *fields = new QWidget;
        auto *form = new QFormLayout(fields);
        form->setContentsMargins(12, 8, 12, 8);
        auto *date = new ReportFilterCombo;
        date->setObjectName("activityAdvancedDate");
        for (int i = 0; i < period_->count(); ++i) date->addItem(period_->itemText(i), period_->itemData(i));
        date->setCurrentIndex(period_->currentIndex());
        form->addRow(text("Date range (UTC)", "Khoảng ngày (UTC)"), date);
        auto *from = new QDateEdit(from_->date());
        auto *to = new QDateEdit(to_->date());
        from->setObjectName("activityAdvancedFrom");
        to->setObjectName("activityAdvancedTo");
        for (auto *field : {from, to}) {
            field->setCalendarPopup(true);
            field->setDisplayFormat("yyyy-MM-dd");
        }
        form->addRow(text("From", "Từ ngày"), from);
        form->addRow(text("Through", "Đến hết ngày"), to);
        const auto showDates = [form, date, from, to] {
            const bool custom = date->currentData() == "custom";
            form->setRowVisible(from, custom);
            form->setRowVisible(to, custom);
        };
        showDates();
        connect(date, &QComboBox::currentIndexChanged, fields, [this, showDates](int index) {
            showDates();
            period_->setCurrentIndex(index);
        });
        connect(from, &QDateEdit::dateChanged, from_, &QDateEdit::setDate);
        connect(to, &QDateEdit::dateChanged, to_, &QDateEdit::setDate);
        if (!legacyMonitorVerdict_.isEmpty()) {
            auto *legacy = new QLabel(text("Saved result filter · %1", "Bộ lọc kết quả đã lưu · %1").arg(legacyMonitorVerdict_));
            legacy->setTextFormat(Qt::PlainText);
            form->addRow(legacy);
        }
        entry->setDefaultWidget(fields);
        menu.addAction(entry);
        menu.addSeparator();
    }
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
    return {{"workload", workload_}, {"search", search_->text()}, {"kind", kind_->currentData()},
            {"verdict", monitor_ ? QVariant(legacyMonitorVerdict_) : verdict_->currentData()},
            {"lifecycle", monitor_ ? verdict_->currentData() : QVariant{}},
            {"period", period_->currentData()}, {"repository", repositoryFilter_->currentData()},
            {"from", from_->date()}, {"to", to_->date()}};
}

QVariantMap DashboardActivity::requestFilters() const
{
    const auto current = currentFilters();
    QVariantMap filters;
    for (const auto *key : {"search", "workload", "kind", "verdict", "lifecycle", "period", "repository"}) {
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
    workload_ = monitor_ ? QString{} : filters.value("workload").toString();
    kind_->setCurrentIndex(qMax(0, kind_->findData(filters.value("kind"))));
    verdict_->setCurrentIndex(qMax(0, verdict_->findData(filters.value(monitor_ ? "lifecycle" : "verdict"))));
    legacyMonitorVerdict_.clear();
    if (monitor_ && verdict_->currentData().toString().isEmpty()) {
        const auto legacy = filters.value("verdict").toString();
        if (QStringList{"PASS", "FAIL", "BLOCKED", "NOT_RUN", "CANCELLED"}.contains(legacy))
            legacyMonitorVerdict_ = legacy;
    }
    period_->setCurrentIndex(qMax(0, period_->findData(filters.value("period"))));
    repositoryFilter_->setCurrentIndex(qMax(0, repositoryFilter_->findData(filters.value("repository"))));
    if (filters.value("from").toDate().isValid()) from_->setDate(filters.value("from").toDate());
    if (filters.value("to").toDate().isValid()) to_->setDate(filters.value("to").toDate());
    customDates_->setVisible(!monitor_ && period_->currentData() == "custom");
    filtersChanged();
    refresh();
}

void DashboardActivity::changePage(int offset)
{
    if (offset == offset_ || busy_) return;
    if (pageLocations_.size() >= 16 && !pageLocations_.contains(visibleOffset_)) pageLocations_.erase(pageLocations_.begin());
    auto &page = pageLocations_[visibleOffset_];
    page.selected.clear();
    for (const auto &entry : selectedRuns()) page.selected.append(runKey(entry.toObject()));
    page.current = runKey(table_->currentIndex().siblingAtColumn(0).data(Qt::UserRole).toJsonObject());
    page.scroll = table_->verticalScrollBar()->value();
    offset_ = offset;
    stale_ = true;
    refresh();
}

void DashboardActivity::filtersChanged()
{
    exactRun_.clear();
    inspectFocusedRun_ = false;
    pageLocations_.clear();
    offset_ = 0;
    nextOffset_ = -1;
    ++observationGeneration_;
    observedAt_ = 0;
    stale_ = true;
    if (!overview_) {
        table_->selectionModel()->clear();
        fitToolbar();
    }
    updateActions();
}

void DashboardActivity::focusRun(const QString &runId, const QString &repository)
{
    if (runId.isEmpty()) return;
    const QSignalBlocker searchBlock(search_), kindBlock(kind_), verdictBlock(verdict_), periodBlock(period_);
    search_->setText(runId);
    workload_.clear();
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



void DashboardActivity::setReturnToDashboard(bool enabled)
{
    if (back_) {
        back_->setVisible(enabled);
        fitToolbar();
    }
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
    const auto currentName = QFileInfo(target_.repository).fileName();
    repositoryFilter_->addItem(currentName.isEmpty() ? text("Selected repository", "Kho mã đang chọn")
        : text("%1 (current)", "%1 (hiện tại)").arg(currentName), QString{});
    repositoryFilter_->setItemData(0, target_.repository, Qt::ToolTipRole);
    repositoryFilter_->setItemData(0, currentName, Qt::UserRole + 1);
    repositoryFilter_->addItem(text("All registered repositories", "Mọi kho mã đã đăng ký"), "*");
    repositoryFilter_->setItemData(1, text("All repositories", "Mọi kho mã"), Qt::UserRole + 1);
    for (const auto &path : std::as_const(repositories_)) {
        repositoryFilter_->addItem(QFileInfo(path).fileName(), path);
        repositoryFilter_->setItemData(repositoryFilter_->count() - 1, path, Qt::ToolTipRole);
    }
    repositoryFilter_->setCurrentIndex(qMax(0, repositoryFilter_->findData(selected)));
    if (views_) fitToolbar();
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
    if (detail_) {
        pages_->setCurrentIndex(0);
        displayedReport_ = reportDetails_ = comparison_ = {};
        detail_->clear();
    }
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

void DashboardActivity::findBaselines()
{
    if (baselineRead_ || interactiveBusy() || stale_ || displayedReport_.isEmpty()) return;
    const auto id = displayedReport_.value("runId").toString();
    const auto benchmark = displayedReport_.value("benchmark").toObject();
    if (displayedReport_.value("status") != "PASS" || benchmark.value("measurementStatus") != "MEASURED"
        || benchmark.value("compatibilityKey").toString().isEmpty() || benchmark.value("medianMs").toDouble() <= 0) return;
    auto target = target_;
    target.repository = displayedReport_.value("repository").toString();
    target.revision = displayedReport_.value("revision").toString();
    const auto previous = baseline_->currentData();
    const auto generation = observationGeneration_;
    baselineCandidate_.clear();
    baseline_->clear();
    baselineStatus_->setText(text("Searching this repository's stored benchmarks…", "Đang tìm lượt đo kiểm đã lưu trong kho mã…"));
    baselineRead_ = requestVerification(this, source_, target, vietnamese_, "Activity",
        {{"baselineFor", id}, {"limit", 80}}, [this, id, previous, generation](const auto &reply, const auto &error) {
        baselineRead_.clear();
        if (generation != observationGeneration_ || displayedReport_.value("runId") != id) {
            baselineStatus_->clear();
            updateActions();
            return;
        }
        if (reply.value("status") != "PASS") {
            baselineStatus_->setText(error.isEmpty() ? reply.value("reason").toString() : error);
            updateActions();
            return;
        }
        const auto result = reply.value("result").toObject();
        const QSignalBlocker block(baseline_);
        const auto format = QStringLiteral("%1  ·  %2");
        for (const auto &item : result.value("runs").toArray()) {
            const auto row = item.toObject();
            const auto run = row.value("runId").toString();
            if (run.isEmpty() || run == id || row.value("repository") != displayedReport_.value("repository")) continue;
            baseline_->addItem(format.arg(run.left(12), row.value("startedAt").toString().left(10)), run);
            baseline_->setItemData(baseline_->count() - 1, run, Qt::ToolTipRole);
        }
        baseline_->setCurrentIndex(qMax(0, baseline_->findData(previous)));
        baselineCandidate_ = id;
        const bool partial = result.value("truncated").toBool() || result.value("unreadable").toInt() > 0;
        const auto total = result.value("total").toInt();
        baselineStatus_->setText((baseline_->count()
            ? text("%1 of %2 compatible baselines", "%1/%2 mốc tương thích").arg(baseline_->count()).arg(total)
            : text("No compatible baseline found", "Chưa tìm thấy mốc tương thích"))
            + (partial ? text(" · Partial scan", " · Chỉ quét một phần") : QString{}));
        updateActions();
    });
    updateActions();
}

void DashboardActivity::updateActions()
{
    if (overview_) return;
    const auto selection = selected();
    const bool waiting = interactiveBusy();
    const bool actionable = !waiting && !stale_;
    previous_->setEnabled(!waiting && offset_ > 0);
    next_->setEnabled(actionable && nextOffset_ >= 0);
    const int total = exactRun_.isEmpty() ? observation_.value("total").toInt() : int(runs_.size());
    const bool hasRuns = model_->rowCount() > 0;
    const bool paginated = offset_ > 0 || nextOffset_ >= 0;
    const bool partial = observation_.value("truncated").toBool() || observation_.value("unreadable").toInt() > 0;
    previous_->setVisible(paginated);
    next_->setVisible(paginated);
    pageCount_->setVisible(paginated);
    pageCount_->setText(partial ? text("Page %1", "Trang %1").arg(offset_ / PageSize + 1)
        : QStringLiteral("%1 / %2").arg(offset_ / PageSize + 1).arg(qMax(1, (total + PageSize - 1) / PageSize)));
    const auto count = table_->selectionModel()->selectedRows(0).size();
    selectionCount_->setVisible(!monitor_ && count > 0);
    selectionCount_->setText(text("%1 selected", "Đã chọn %1").arg(count));
    columns_->setVisible(!monitor_ || hasRuns);
    const bool initialLoad = readingActivity_ && !observedAt_ && !hasRuns;
    table_->parentWidget()->setVisible(hasRuns || initialLoad);
    const bool filtered = !exactRun_.isEmpty() || !requestFilters().isEmpty();

    if (monitor_) {
        const bool available = !stale_ && observedAt_ && !observation_.isEmpty();
        auto filters = requestFilters();
        filters.remove("repository");
        const bool narrowed = !filters.isEmpty();
        const bool compactEmpty = available && !partial && !hasRuns && !narrowed;
        search_->setVisible(!compactEmpty);
        kind_->setVisible(!compactEmpty);
        verdict_->setVisible(!compactEmpty);
        views_->setVisible(!compactEmpty);
        emptyTitle_->parentWidget()->setVisible(available && !hasRuns && !readingActivity_);
        emptyTitle_->setText(partial ? text("No matching runs in the scanned data", "Không có lượt phù hợp trong phần đã quét")
            : narrowed ? text("No runs match these filters", "Không có lượt chạy khớp bộ lọc")
                       : text("No runs to monitor", "Không có lượt chạy cần theo dõi"));
        emptyHelp_->setText(text("Adjust the filters to widen the view.", "Điều chỉnh bộ lọc để mở rộng phạm vi."));
        emptyHelp_->setVisible(narrowed);
        const auto lifecycle = observation_.value("lifecycleCounts").toObject();
        const int running = lifecycle.value("Running").toInt(-1);
        const int cancelling = lifecycle.value("Cancelling").toInt(-1);
        const int interrupted = lifecycle.value("Interrupted").toInt(-1);
        QStringList counts;
        if (available && running >= 0 && cancelling >= 0 && interrupted >= 0 && running + cancelling + interrupted > 0) {
            if (running || !partial) counts.append(text("%1 running", "%1 đang chạy").arg(running));
            if (cancelling || !partial) counts.append(text("%1 cancelling", "%1 đang hủy").arg(cancelling));
            if (interrupted || !partial) counts.append(text("%1 interrupted", "%1 bị gián đoạn").arg(interrupted));
        }
        summary_->setText(counts.join("  ·  "));
        summary_->setVisible(!counts.isEmpty());
        state_->setVisible(!state_->text().isEmpty());
    } else {
        emptyTitle_->parentWidget()->setVisible(!hasRuns && !initialLoad);
        emptyTitle_->setText(waiting ? text("Reading local runs…", "Đang đọc lượt chạy cục bộ…")
            : filtered ? text("No matches in this view", "Không có kết quả phù hợp")
                       : text("Local verification results", "Kết quả kiểm chứng cục bộ"));
        emptyHelp_->setText(text("Complete a check in Testing or a workload in Benchmark to collect local results. Adjust the filters to find existing runs.",
            "Hoàn tất một lượt trong Kiểm thử hoặc Đo kiểm để lưu kết quả cục bộ. Điều chỉnh bộ lọc để tìm lượt chạy đã lưu."));
        emptyHelp_->setVisible(!waiting);
    }
    if (!inspect_) return;
    const auto benchmark = displayedReport_.value("benchmark").toObject();
    const bool measurable = displayedReport_.value("status") == "PASS"
        && benchmark.value("measurementStatus") == "MEASURED" && benchmark.value("medianMs").toDouble() > 0
        && !benchmark.value("compatibilityKey").toString().isEmpty();
    baselineRefresh_->setVisible(measurable);
    baselineRefresh_->setEnabled(actionable && !baselineRead_);
    baseline_->setVisible(measurable);
    baseline_->setEnabled(!waiting && !baselineRead_ && baseline_->count() > 0);
    baselineStatus_->setVisible(measurable);
    compare_->setVisible(measurable);
    inspect_->setEnabled(actionable && !selection.isEmpty());
    export_->setEnabled(actionable && table_->selectionModel()->hasSelection());
    reportExport_->setEnabled(actionable && !displayedReport_.isEmpty());
    compare_->setEnabled(actionable && !baselineRead_ && baseline_->count()
        && baselineCandidate_ == displayedReport_.value("runId").toString());
}

bool DashboardActivity::sharesObservation(const DashboardActivity &other) const
{
    const auto filters = requestFilters();
    return monitor_ == other.monitor_ && overview_ == other.overview_
        && sortColumn_ == other.sortColumn_ && sortOrder_ == other.sortOrder_
        && offset_ == other.offset_ && exactRun_.isEmpty() && other.exactRun_.isEmpty()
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
    const bool invalidRange = !overview_ && period_->currentData() == "custom" && from_->date() > to_->date();
    if (!overview_) rangeError_->setVisible(invalidRange);
    if (invalidRange) return;
    readingActivity_ = true;
    requestedGeneration_ = observationGeneration_;
    busy_ = true;
    updateActions();
    const bool showSkeleton = runs_.isEmpty() && !observedAt_;
    state_->setStatus(showSkeleton ? DashboardStatus::State::Loading : DashboardStatus::State::Refreshing,
        text("Reading local run evidence…", "Đang đọc bằng chứng lượt chạy…"), showSkeleton);
    state_->show();
    QJsonObject request{{"limit", PageSize}, {"offset", offset_}};
    if (!overview_) {
        static const QStringList fields{"checkId", "status", "state", "startedAt", "durationMs", "repository", "runId"};
        request.insert("sort", fields.at(sortColumn_));
        request.insert("descending", sortOrder_ == Qt::DescendingOrder);
        if (exactRun_.isEmpty()) request.insert("state", monitor_ ? "monitoring" : "completed");
    }
    const auto filters = requestFilters();
    const auto kind = filters.value("kind").toString();
    const auto status = filters.value("verdict").toString();
    if (!kind.isEmpty()) request.insert("kind", kind);
    if (!status.isEmpty()) request.insert("status", status);
    if (const auto lifecycle = filters.value("lifecycle").toString(); !lifecycle.isEmpty())
        request.insert("lifecycle", lifecycle);
    const auto search = filters.value("search").toString();
    if (!search.isEmpty()) request.insert("search", search);
    const auto workload = filters.value("workload").toString();
    if (!workload.isEmpty()) request.insert("workload", workload);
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
    activityRead_ = requestVerification(this, source_, target_, vietnamese_, "Activity", request, [this, generation, loading](const auto &response, const auto &error) {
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
                const auto total = result.value("total").toInt();
                if (offset_ > 0 && runs_.isEmpty() && offset_ >= total) {
                    offset_ = (qMax(1, total) - 1) / PageSize * PageSize;
                    refresh(loading);
                    return;
                }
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
                    : overview_ ? text("%1 local matches", "%1 lượt chạy cục bộ").arg(result.value("total").toInt())
                    : text("%1 local matches · UTC", "%1 lượt chạy cục bộ · UTC")
                        .arg(exactRun_.isEmpty() ? result.value("total").toInt() : runs_.size());
                const bool partial = result.value("truncated").toBool() || result.value("unreadable").toInt() > 0;
                if (monitor_) message.clear();
                if (partial) {
                    if (!message.isEmpty()) message += " · ";
                    message += text("Partial scan; totals are provisional", "Chỉ quét một phần; tổng số là tạm thời");
                }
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
    PageLocation location;
    if (offset_ == visibleOffset_) {
        for (const auto &item : selectedRuns()) location.selected.append(runKey(item.toObject()));
        location.current = runKey(table_->currentIndex().siblingAtColumn(0).data(Qt::UserRole).toJsonObject());
        location.scroll = table_->verticalScrollBar()->value();
    } else location = pageLocations_.value(offset_);
    visibleOffset_ = offset_;
    const QSet<QString> keep(location.selected.begin(), location.selected.end());
    QHash<QString, int> rowsById;
    for (int row = 0; row < model_->rowCount(); ++row)
        rowsById.insert(runKey(model_->index(row, 0).data(Qt::UserRole).toJsonObject()), row);
    QSet<QString> incoming;
    for (const auto &entry : runs) incoming.insert(runKey(entry.toObject()));
    bool sameOrder = runs.size() == model_->rowCount() && incoming.size() == runs.size() && !incoming.contains(QString{});
    for (int i = 0; sameOrder && i < runs.size(); ++i)
        sameOrder = rowsById.value(runKey(runs.at(i).toObject()), -1) == i;
    const bool updateInPlace = sameOrder;
    auto *header = table_->horizontalHeader();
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
        const auto stateLabel = monitor_ ? (state == "Running" ? text("Running", "Đang chạy")
            : state == "Cancelling" ? text("Cancelling", "Đang hủy")
            : state == "Interrupted" ? text("Interrupted", "Bị gián đoạn") : state) : state;
        const auto label = current && progress > 0
            ? stateLabel + QStringLiteral(" · %1/%2").arg(run.value("completedSteps").toInt()).arg(progress) : stateLabel;
        const auto started = activityTime(run.value("startedAt").toString());
        const auto duration = run.value("durationMs");
        const auto elapsedMs = duration.isDouble() ? duration.toDouble()
            : current && started.isValid() ? double(qMax<qint64>(0, started.msecsTo(QDateTime::currentDateTimeUtc()))) : -1;
        const auto elapsed = duration.isDouble() ? QString::number(duration.toDouble() / 1000, 'f', 1) + " s"
            : elapsedMs >= 0 ? QString::number(elapsedMs / 1000, 'f', 0) + " s" : QString{};
        const QStringList values{run.value("checkId").toString(), current ? QString{} : verdict, label,
            started.isValid() ? started.toUTC().toString("yyyy-MM-dd HH:mm") : QString{}, elapsed,
            QFileInfo(run.value("repository").toString()).fileName(), run.value("runId").toString().left(12)};
        if (!updateInPlace) model_->insertRow(model_->rowCount());
        const int row = updateInPlace ? rowsById.value(runKey(run)) : model_->rowCount() - 1;
        for (int column = 0; column < values.size(); ++column) {
            const auto index = model_->index(row, column);
            const auto &value = values.at(column);
            const QVariant typed = column == 3 ? QVariant(started.isValid() ? started.toMSecsSinceEpoch() : qint64(0))
                : column == 4 ? QVariant(elapsedMs) : column == 2 ? QVariant(state) : QVariant(value);
            const bool changedSortValue = index.data(SortRole) != typed;
            const bool changedRecord = column == 0 && index.data(Qt::UserRole).toJsonObject() != run;
            if (updateInPlace && !changedSortValue && !changedRecord && index.data().toString() == value) continue;
            const auto tip = column == 6 ? run.value("runId").toString() : column == 3 && !value.isEmpty() ? value + " UTC" : value;
            QMap<int, QVariant> roles{{Qt::DisplayRole, value}, {Qt::ToolTipRole, tip}, {SortRole, typed}};
            if (column == 0) {
                roles.insert(Qt::UserRole, run);
                roles.insert(TypeRole, runType(run.value("kind").toString()));
                roles.insert(Qt::SizeHintRole, QSize(0, table_->fontMetrics().height() * 2 + 10));
            }
            model_->setItemData(index, roles);
        }
    }
    auto *selection = table_->selectionModel();
    int visual = 0;
    while (visual < header->count() - 1 && table_->isColumnHidden(header->logicalIndex(visual))) ++visual;
    QModelIndex focus;
    for (int row = 0; row < model_->rowCount(); ++row) {
        const auto entry = model_->index(row, 0).data(Qt::UserRole).toJsonObject();
        const auto id = runKey(entry);
        if (exactRun_.isEmpty() ? !keep.contains(id) : entry.value("runId") != exactRun_) continue;
        const auto index = model_->index(row, header->logicalIndex(visual));
        selection->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        if (!focus.isValid() || id == location.current) focus = index;
    }
    if (focus.isValid()) {
        selection->setCurrentIndex(focus, QItemSelectionModel::NoUpdate);
        if (!exactRun_.isEmpty()) table_->scrollTo(focus);
    }
    if (exactRun_.isEmpty()) table_->verticalScrollBar()->setValue(location.scroll);
    table_->setUpdatesEnabled(true);
    drawing_ = false;
    updateActions();
}

void DashboardActivity::command(const QString &action)
{
    const bool comparing = action == "Compare";
    const auto row = comparing ? displayedReport_ : selected();
    if (row.isEmpty() || interactiveBusy() || stale_ || !detail_) return;
    if (comparing && (!baseline_->count() || baselineCandidate_ != row.value("runId").toString())) return;
    cancelActivityRead();
    auto runTarget = target_;
    runTarget.repository = row.value("repository").toString();
    runTarget.revision = row.value("revision").toString();
    QJsonObject request{{"runId", row.value("runId")}};
    const auto baselineId = comparing ? baseline_->currentData().toString() : QString{};
    if (comparing) {
        request.insert("baselineRunId", baselineId);
        baselineStatus_->setText(text("Validating compatible reports…", "Đang xác minh báo cáo tương thích…"));
    } else {
        if (baselineRead_) {
            baselineRead_->cancel();
            baselineRead_->deleteLater();
            baselineRead_.clear();
        }
        displayedReport_ = row;
        reportDetails_ = comparison_ = {};
        baseline_->clear();
        baselineCandidate_.clear();
        baselineStatus_->clear();
        reportError_ = text("Loading run report…", "Đang tải báo cáo lượt chạy…");
        detail_->setPlainText(reportError_);
        reportTabs_->setCurrentIndex(0);
        for (auto *section : reportSections_) section->verticalScrollBar()->setValue(0);
        renderReport();
        pages_->setCurrentIndex(1);
    }
    const auto generation = observationGeneration_;
    const auto id = row.value("runId").toString();
    busy_ = true;
    updateActions();
    requestVerification(this, source_, runTarget, vietnamese_, action, request,
        [this, comparing, generation, id, baselineId](const auto &reply, const auto &error) {
        busy_ = false;
        if (generation == observationGeneration_ && displayedReport_.value("runId") == id) {
            const auto result = reply.value("result").toObject();
            const auto reason = error.isEmpty() ? reply.value("reason").toString() : error;
            if (comparing) {
                comparison_ = reply.value("status") == "PASS" && result.value("runId") == id
                    && result.value("baselineRunId") == baselineId && baseline_->currentData() == baselineId ? result : QJsonObject{};
                baselineStatus_->setText(comparison_.isEmpty()
                    ? (reason.isEmpty() ? text("Comparison unavailable", "Không thể đối chiếu") : reason)
                    : text("Compared compatible recorded measurements", "Đã đối chiếu các phép đo tương thích"));
            } else {
                reportDetails_ = result.value("runId") == id && result.value("revision") == displayedReport_.value("revision")
                    ? result : QJsonObject{};
                reportError_ = reportDetails_.isEmpty()
                    ? (reason.isEmpty() ? text("Run details are unavailable.", "Chi tiết lượt chạy không khả dụng.") : reason)
                    : QString{};
                detail_->setPlainText(reportError_.isEmpty() ? pretty(reply) : reportError_);
            }
            renderReport();
        } else if (!comparing && displayedReport_.value("runId") == id && reportDetails_.isEmpty()) {
            reportError_ = text("The run list changed. Open the report again to refresh it.", "Danh sách đã đổi. Mở lại báo cáo để làm mới.");
            detail_->setPlainText(reportError_);
            renderReport();
        }
        updateActions();
        if (std::exchange(queued_, false)) refresh();
    });
}

void DashboardActivity::exportSelection(QPushButton *anchor)
{
    if (interactiveBusy() || stale_) return;
    cancelActivityRead();
    const auto runs = anchor && !displayedReport_.isEmpty() ? QJsonArray{displayedReport_} : selectedRuns();
    if (runs.isEmpty()) return;
    auto *button = anchor ? anchor : export_;
    const auto run = runs.size() == 1 ? runs.first().toObject() : QJsonObject{};
    const auto id = run.value("runId").toString();
    QMenu menu(this);
    menu.setObjectName("activityExportMenu");
    auto *full = menu.addAction(dashboardMenuIcon(DashboardGlyph::Evidence, menu), text("Full run report (JSON)", "Báo cáo đầy đủ (JSON)"));
    full->setEnabled(!run.value("reportPath").toString().isEmpty());
    full->setToolTip(text("Select one run with a completed report.", "Chọn một lượt chạy có báo cáo hoàn chỉnh."));
    menu.setToolTipsVisible(true);
    menu.addSeparator();
    auto *json = menu.addAction(dashboardMenuIcon(DashboardGlyph::List, menu), text("Run summaries (JSON)", "Tóm tắt lượt chạy (JSON)"));
    auto *csv = menu.addAction(dashboardMenuIcon(DashboardGlyph::Columns, menu), text("Run summaries (CSV)", "Tóm tắt lượt chạy (CSV)"));
    auto *spreadsheet = menu.addAction(dashboardMenuIcon(DashboardGlyph::Columns, menu), text("Run summaries (Excel XML)", "Tóm tắt lượt chạy (Excel XML)"));
    auto *pdf = menu.addAction(dashboardMenuIcon(DashboardGlyph::Book, menu), text("Run summaries (PDF)", "Tóm tắt lượt chạy (PDF)"));
    const auto *action = menu.exec(button->mapToGlobal(QPoint(0, button->height())));
    if (!action) return;
    const auto suffix = action == csv ? QStringLiteral("csv") : action == spreadsheet ? QStringLiteral("xml")
        : action == pdf ? QStringLiteral("pdf") : QStringLiteral("json");
    const auto filter = action == spreadsheet ? text("Excel XML (*.xml)", "Excel XML (*.xml)")
        : QStringLiteral("%1 (*.%2)").arg(suffix.toUpper(), suffix);
    const auto path = chooseReportExportPath(this, action == full ? text("Export full run report", "Xuất báo cáo đầy đủ")
        : text("Export %1 selected run summaries", "Xuất %1 tóm tắt lượt chạy đã chọn").arg(runs.size()), filter, suffix);
    if (path.isEmpty()) return;
    const auto notifyExport = [this, button](DashboardStatus::State severity, const QString &message) {
        state_->setStatus(severity, message);
        if (button == reportExport_) {
            reportMeta_->setToolTip(message);
            QToolTip::showText(reportExport_->mapToGlobal(QPoint(0, reportExport_->height())), message, reportExport_);
        }
    };
    if (QFileInfo(path).suffix().compare(suffix, Qt::CaseInsensitive) != 0) {
        notifyExport(DashboardStatus::State::Error, text("Use a .%1 file for this format.", "Dùng tệp .%1 cho định dạng này.").arg(suffix));
        return;
    }
    if (reportExportOverwritesSource(path, {})) {
        notifyExport(DashboardStatus::State::Error, text("Choose a path outside the source reports.",
                          "Chọn đường dẫn nằm ngoài các báo cáo gốc."));
        return;
    }
    for (const auto &item : runs) {
        if (reportExportOverwritesSource(path, item.toObject().value("reportPath").toString())) {
            notifyExport(DashboardStatus::State::Error, text("Choose a path outside the source reports.",
                                       "Chọn đường dẫn nằm ngoài các báo cáo gốc."));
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
            [this, id, path, generation, notifyExport](const auto &reply, const auto &error) {
                busy_ = false;
                const auto report = reply.value("result").toObject().value("report").toObject();
                const bool valid = reply.value("status") == "PASS" && report.value("runId") == id;
                const bool written = valid && commitBytes(path, QJsonDocument(report).toJson());
                if (generation == observationGeneration_) {
                    if (!valid) {
                        auto reason = error.isEmpty() ? reply.value("reason").toString() : error;
                        notifyExport(DashboardStatus::State::Error, reason.isEmpty()
                            ? text("The completed report for this run could not be read.",
                                   "Không thể đọc báo cáo hoàn chỉnh của lượt chạy này.") : reason);
                    } else {
                        notifyExport(written ? DashboardStatus::State::Success : DashboardStatus::State::Error, written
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
                text("Repository", "Kho mã"), text("Revision", "Phiên bản"), text("Report path", "Đường dẫn báo cáo"),
                text("Profile SHA-256", "SHA-256 cấu hình"), text("Reason", "Lý do")};
            const bool encoded = action == spreadsheet ? writeSpreadsheet(file, runs)
                : writePdf(file, runs, text("Run summaries", "Tóm tắt lượt chạy"), labels);
            written = encoded && file.size() > 0 && file.commit();
        }
    }
    notifyExport(written ? DashboardStatus::State::Success : DashboardStatus::State::Error, written
        ? text("Exported %1 run summaries to %2", "Đã xuất %1 tóm tắt lượt chạy đến %2").arg(runs.size()).arg(path)
        : text("Could not write the export to %1", "Không thể ghi bản xuất vào %1").arg(path));
}
