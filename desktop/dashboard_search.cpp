#include "dashboard_search.h"
#include "dashboard_workflow.h"

#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QTextDocument>
#include <QTextLayout>
#include <QPainter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QPushButton>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <utility>

namespace {
constexpr int ContextRole = Qt::UserRole + 1;

class SearchResultRow final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {220, option.fontMetrics.height() * 2 + 14};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto style = option;
        initStyleOption(&style, index);
        style.widget->style()->drawPrimitive(QStyle::PE_PanelItemViewItem, &style, painter, style.widget);
        const auto area = style.rect.adjusted(12, 4, -12, -4);
        const auto context = index.data(ContextRole).toString();
        painter->save();
        painter->setClipRect(style.rect);
        auto titleFont = style.font;
        titleFont.setWeight(QFont::DemiBold);
        const QFontMetrics titleMetrics(titleFont);
        auto titleArea = area;
        if (!context.isEmpty()) titleArea.setHeight(titleMetrics.height() + 1);
        painter->setFont(titleFont);
        painter->setPen(style.palette.color(QPalette::Text));
        painter->drawText(titleArea, Qt::AlignLeft | Qt::AlignVCenter,
                          titleMetrics.elidedText(style.text, Qt::ElideRight, titleArea.width()));
        if (!context.isEmpty()) {
            auto color = style.palette.color(QPalette::Text);
            color.setAlphaF(0.72);
            painter->setPen(color);
            painter->setFont(style.font);
            const auto contextArea = area.adjusted(0, titleArea.height() + 1, 0, 0);
            const auto line = style.fontMetrics.elidedText(context, Qt::ElideRight, contextArea.width());
            const auto term = index.data(Qt::UserRole + 2).toString();
            QTextLayout snippet(line, style.font);
            QList<QTextLayout::FormatRange> formats;
            QTextCharFormat normal;
            normal.setForeground(color);
            formats.append({0, int(line.size()), normal});
            if (!term.isEmpty()) {
                QTextCharFormat emphasis;
                const auto highlight = style.widget->window()->palette().color(QPalette::Highlight);
                emphasis.setBackground(highlight);
                emphasis.setForeground(highlight.lightness() > 140 ? Qt::black : Qt::white);
                emphasis.setFontWeight(QFont::DemiBold);
                for (auto at = line.indexOf(term, 0, Qt::CaseInsensitive); at >= 0;
                     at = line.indexOf(term, at + term.size(), Qt::CaseInsensitive))
                    formats.append({int(at), int(term.size()), emphasis});
            }
            snippet.setFormats(formats);
            snippet.beginLayout();
            snippet.createLine();
            snippet.endLayout();
            snippet.draw(painter, contextArea.topLeft());
        }
        if (style.state & QStyle::State_HasFocus) {
            painter->setPen(style.palette.color(QPalette::Highlight));
            painter->setRenderHint(QPainter::Antialiasing);
            painter->drawRoundedRect(QRectF(style.rect).adjusted(1, 1, -1, -1), 5, 5);
        }
        painter->restore();
    }
};
}

DashboardSearch::DashboardSearch(QPushButton *anchor, QWidget *parent) : QWidget(parent), anchor_(anchor)
{
    setObjectName("workspaceSearchPanel");
    setAttribute(Qt::WA_StyledBackground);
    parent->installEventFilter(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(7);
    auto *controls = new QHBoxLayout;
    title_ = new QLabel;
    title_->setObjectName("workspaceSearchTitle");
    query_ = new QLineEdit;
    query_->setObjectName("workspaceSearchInput");
    query_->setClearButtonEnabled(true);
    query_->setMaxLength(160);
    close_ = new QPushButton;
    close_->setObjectName("workspaceSearchClose");
    controls->addWidget(title_, 1);
    controls->addWidget(close_);
    layout->addLayout(controls);
    layout->addWidget(query_);
    results_ = new QListWidget;
    results_->setObjectName("workspaceSearchResults");
    results_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results_->setUniformItemSizes(true);
    results_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results_->setItemDelegate(new SearchResultRow(results_));
    layout->addWidget(results_);
    feedback_ = new QLabel;
    feedback_->setObjectName("workspaceSearchFeedback");
    feedback_->setTextFormat(Qt::PlainText);
    feedback_->setWordWrap(true);
    layout->addWidget(feedback_);

    debounce_ = new QTimer(this);
    debounce_->setInterval(280);
    debounce_->setSingleShot(true);
    connect(query_, &QLineEdit::textChanged, this, [this] {
        cancelRunLookup();
        runUnavailable_ = false;
        observedRunTerm_.clear();
        runs_.clear();
        debounce_->start();
        rebuild();
    });
    connect(debounce_, &QTimer::timeout, this, &DashboardSearch::search);
    connect(close_, &QPushButton::clicked, this, &DashboardSearch::dismiss);
    connect(query_, &QLineEdit::returnPressed, this, [this] { finish(results_->currentRow()); });
    connect(results_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) { finish(results_->row(item)); });
    connect(results_, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) { finish(results_->row(item)); });
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, &DashboardSearch::dismiss);
    for (const auto &[key, direction] : {qMakePair(Qt::Key_Down, 1), qMakePair(Qt::Key_Up, -1)}) {
        auto *move = new QShortcut(QKeySequence(key), query_);
        move->setContext(Qt::WidgetShortcut);
        connect(move, &QShortcut::activated, this, [this, direction] {
            if (results_->count()) results_->setCurrentRow(qBound(0, results_->currentRow() + direction, results_->count() - 1));
        });
    }
    hide();
}

void DashboardSearch::setContext(const DashboardConnection &source, const DashboardConnection &target)
{
    const bool changedSource = source_.repository != source.repository || source_.revision != source.revision ||
        source_.engine != source.engine || source_.shell != source.shell ||
        source_.profile != source.profile || source_.fixture != source.fixture || source_.installed != source.installed ||
        source_.verificationStorage != source.verificationStorage;
    if (changedSource) {
        for (auto *reader : std::as_const(readers_)) reader->cancel();
        if (documentProjection_) {
            documentProjection_->cancel();
            documentProjection_->deleteLater();
            documentProjection_.clear();
        }
        catalog_.clear();
        documents_.clear();
        documentSearchLimited_ = false;
        indexedReferences_ = totalReferences_ = -1;
        plans_.clear();
        prepared_.clear();
        pending_.clear();
        unavailable_.clear();
    }
    if (changedSource || target_.repository != target.repository || target_.revision != target.revision) {
        cancelRunLookup();
        runUnavailable_ = false;
        observedRunTerm_.clear();
        runs_.clear();
        if (isVisible()) debounce_->start();
    }
    source_ = source;
    target_ = target;
}

QString DashboardSearch::text(const char *en, const char *vi) const
{
    return QString::fromUtf8(vietnamese_ ? vi : en);
}

void DashboardSearch::setPages(const QList<QPair<QString, QString>> &pages, bool vietnamese)
{
    if (vietnamese_ == vietnamese && pageNames_ == pages) return;
    vietnamese_ = vietnamese;
    pageNames_ = pages;
    pages_.clear();
    for (const auto &[route, title] : pages) pages_.append({route, {}, title, {}});
    title_->setText(text("Search workspace", "Tìm trong không gian làm việc"));
    query_->setPlaceholderText(text("Pages, plans, task IDs, documents or runs", "Trang, kế hoạch, mã nhiệm vụ, tài liệu hoặc lượt chạy"));
    query_->setAccessibleName(query_->placeholderText());
    close_->setText("Esc");
    close_->setToolTip(text("Close search", "Đóng tìm kiếm"));
    close_->setAccessibleName(close_->toolTip());
    results_->setAccessibleName(text("Global search results", "Kết quả tìm kiếm toàn cục"));
    if (isVisible()) rebuild();
}

void DashboardSearch::observePlans(const QJsonObject &observation)
{
    plans_.clear();
    if (observation.value("status") == "PASS") {
        for (const auto &row : observation.value("data").toObject().value("planMetrics").toArray()) {
            const auto plan = row.toObject();
            const auto id = plan.value("id").toString();
            if (!id.isEmpty()) plans_.append({"Roadmap", id, plan.value("title").toString(id), plan.value("repository").toString()});
        }
    }
    if (isVisible()) rebuild();
}

void DashboardSearch::observeCatalog(const QString &query, const QJsonObject &response)
{
    if (query != "Tasks" && query != "Rules" && query != "Archive") return;
    const auto sections = response.value("sections").toArray();
    if (std::none_of(sections.cbegin(), sections.cend(), [](const auto &section) {
            return section.toObject().value("status") == "PASS";
        })) return;
    if (auto *reader = readers_.value(query)) reader->cancel();
    pending_.insert(query);
    readSource(query, response, {});
}

void DashboardSearch::open()
{
    show();
    raise();
    query_->setFocus(Qt::ShortcutFocusReason);
    query_->selectAll();
    rebuild();
    if (!query_->text().trimmed().isEmpty()) debounce_->start();
}

bool DashboardSearch::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible())
        fitPanel();
    return QWidget::eventFilter(watched, event);
}

void DashboardSearch::fitPanel()
{
    const auto parent = parentWidget();
    const int right = parent->width() - 22;
    const int width = qMin(570, qMax(0, right - 22));
    const int top = anchor_->mapTo(parent, QPoint(0, anchor_->height() + 8)).y();
    const auto preferred = sizeHint();
    setGeometry(right - width, top, width, preferred.height());
}

void DashboardSearch::dismiss()
{
    debounce_->stop();
    for (auto *reader : std::as_const(readers_)) reader->cancel();
    pending_.clear();
    for (const auto &route : std::as_const(unavailable_)) prepared_.remove(route);
    unavailable_.clear();
    observedRunTerm_.clear();
    cancelRunLookup();
    hide();
    if (dismissed) dismissed();
}

void DashboardSearch::cancelRunLookup()
{
    if (!runLookup_) return;
    runLookup_->cancel();
    runLookup_->deleteLater();
    runLookup_.clear();
}

void DashboardSearch::search()
{
    const auto term = query_->text().trimmed();
    if (term.isEmpty() || !isVisible() || source_.repository.isEmpty() || source_.engine.isEmpty() ||
        source_.shell.isEmpty() || source_.revision.isEmpty()) return;
    const QStringList routes = source_.fixture ? QStringList{"Tasks"} : QStringList{"SearchDocuments", "Tasks", "Rules", "Archive"};
    for (const auto &key : routes) {
        if (pending_.size() >= 2) break;
        if (pending_.contains(key) || prepared_.contains(key) || (key == "SearchDocuments" && documentProjection_)) continue;
        if (key == "Rules" && (pending_.contains("SearchDocuments") || documentProjection_)) continue;
        auto *&reader = readers_[key];
        if (!reader) {
            reader = new CoreClient(this);
            connect(reader, &CoreClient::completed, this, [this, key](const auto &reply, const auto &error) {
                readSource(key, reply, error);
            });
        }
        pending_.insert(key);
        reader->request(source_, key);
    }
    if (!runLookup_ && term != observedRunTerm_ && !source_.fixture && !target_.repository.isEmpty() && !target_.revision.isEmpty()) {
        runLookup_ = requestVerification(this, source_, target_, vietnamese_, "Activity", {{"search", term}, {"limit", 30}},
            [this, term](const auto &reply, const auto &error) {
                runLookup_.clear();
                observedRunTerm_ = term;
                runUnavailable_ = !error.isEmpty() || reply.value("status") != "PASS";
                runs_.clear();
                for (const auto &row : reply.value("result").toObject().value("runs").toArray()) {
                    const auto run = row.toObject();
                    const auto id = run.value("runId").toString();
                    if (!id.isEmpty()) runs_.append({"Evidence", id, run.value("checkId").toString(id),
                        QFileInfo(run.value("repository").toString()).fileName() + " · " + run.value("status").toString()
                            + " · " + run.value("revision").toString()});
                }
                rebuild();
            });
    }
    rebuild();
}

void DashboardSearch::readSource(const QString &query, const QJsonObject &reply, const QString &error)
{
    if (!pending_.remove(query)) return;
    prepared_.insert(query);
    if (query == "SearchDocuments") {
        QJsonObject data;
        for (const auto &item : reply.value("sections").toArray()) {
            const auto section = item.toObject();
            if (section.value("id") != "Searchable documents" || section.value("status") != "PASS") continue;
            data = section.value("data").toObject();
            break;
        }
        if (data.isEmpty()) {
            unavailable_.insert(query);
            rebuild();
            if (isVisible()) QTimer::singleShot(0, this, &DashboardSearch::search);
            return;
        }
        const auto indexedReferences = data.value("indexedReferences").toInt(-1);
        const auto totalReferences = data.value("referenceCatalogAvailable").toBool()
            ? data.value("referenceTotal").toInt(-1) : -1;
        if (!prepared_.contains("Rules") && totalReferences >= 0 && indexedReferences == totalReferences) {
            // A complete reference batch also contains the reference catalog.
            for (const auto &value : data.value("documents").toArray()) {
                const auto row = value.toObject();
                if (row.value("route") == "Rules")
                    catalog_["Rules"].append({"Rules", row.value("id").toString(), row.value("title").toString(),
                                              row.value("path").toString()});
            }
            prepared_.insert("Rules");
        }
        auto projected = std::make_shared<QList<QPair<Match, QString>>>();
        DashboardCommand command;
        command.timeoutMs = 10000;
        command.preflight = [projected, rows = data.value("documents").toArray()] {
            QTextDocument document;
            for (const auto &value : rows) {
                const auto row = value.toObject();
                Match match{row.value("route").toString(), row.value("id").toString(), row.value("title").toString(), {}};
                if (match.id.isEmpty() || !QStringList{"Rules", "Archive", "Tasks"}.contains(match.route)) continue;
                document.setMarkdown(row.value("text").toString(),
                    QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML);
                projected->append({std::move(match), document.toPlainText()});
            }
            return QString{};
        };
        documentProjection_ = new DashboardProcess(std::move(command), this);
        connect(documentProjection_, &DashboardProcess::completed, this,
                [this, projected, partial = data.value("incomplete").toBool(),
                 indexed = indexedReferences, total = totalReferences,
                 query](const auto &result) {
            documentProjection_->deleteLater();
            documentProjection_.clear();
            const bool passed = result.failure == DashboardCommandResult::Failure::None;
            if (passed) documents_ = std::move(*projected);
            documentSearchLimited_ = passed && partial;
            indexedReferences_ = passed ? indexed : -1;
            totalReferences_ = passed ? total : -1;
            if (!passed) unavailable_.insert(query);
            if (isVisible()) search();
        });
        return;
    }
    QList<Match> records;
    bool readable = false;
    if (error.isEmpty()) {
        const auto expected = query == "Tasks" ? "Tasks" : query == "Rules" ? "Technical references" : "Imported records";
        for (const auto &item : reply.value("sections").toArray()) {
            const auto section = item.toObject();
            if (section.value("id") != expected || section.value("status") != "PASS") continue;
            readable = true;
            auto value = section.value("data");
            if (value.toObject().contains("schemaVersion") && value.toObject().contains("result"))
                value = value.toObject().value("result");
            const auto rows = value.isArray() ? value.toArray() : QJsonArray{value};
            for (const auto &row : rows) {
                const auto record = row.toObject();
                if (query == "Rules" && !record.value("available").toBool(true)) continue;
                const auto path = record.value("path").toString();
                const auto id = record.value("id").toString(path);
                if (!id.isEmpty()) records.append({query, id, record.value("title").toString(path.isEmpty() ? id : path),
                                                   record.value("state").toString(query == "Rules" ? path : QString{})});
            }
        }
    }
    catalog_.insert(query, records);
    if (!readable) unavailable_.insert(query);
    rebuild();
    if (isVisible() && !debounce_->isActive())
        QTimer::singleShot(0, this, &DashboardSearch::search);
}

void DashboardSearch::rebuild()
{
    const auto term = query_->text().trimmed();
    QString previousRoute, previousId;
    if (const int row = results_->currentRow(); row >= 0 && row < matches_.size()) {
        previousRoute = matches_.at(row).route;
        previousId = matches_.at(row).id;
    }
    matches_.clear();
    QList<Match> all = pages_;
    if (!term.isEmpty()) {
        all += plans_;
        all += runs_;
        for (const auto &section : std::as_const(catalog_)) all += section;
    }
    const auto score = [&term](const Match &entry) {
        if (term.isEmpty() || entry.id.compare(term, Qt::CaseInsensitive) == 0) return 0;
        if (entry.title.startsWith(term, Qt::CaseInsensitive) || entry.id.startsWith(term, Qt::CaseInsensitive)) return 1;
        return 2;
    };
    for (const auto &candidate : std::as_const(all)) {
        if (term.isEmpty() || (candidate.title + " " + candidate.id + " " + candidate.extra + " " + candidate.route)
                            .contains(term, Qt::CaseInsensitive))
            matches_.append(candidate);
    }
    auto phrase = term;
    if (phrase.size() > 2 && phrase.startsWith('"') && phrase.endsWith('"'))
        phrase = phrase.sliced(1, phrase.size() - 2).trimmed();
    if (!phrase.isEmpty()) {
        for (const auto &[entry, contents] : std::as_const(documents_)) {
            const auto start = contents.indexOf(phrase, 0, Qt::CaseInsensitive);
            if (start < 0) continue;
            const auto first = qMax<qsizetype>(0, start - 36);
            const auto length = phrase.size() + (start - first) + 70;
            auto match = entry;
            match.highlight = phrase;
            match.snippet = (first > 0 ? QStringLiteral("…") : QString{})
                + contents.mid(first, length).simplified()
                + (first + length < contents.size() ? QStringLiteral("…") : QString{});
            const auto existing = std::find_if(matches_.begin(), matches_.end(), [&](const Match &candidate) {
                return candidate.route == match.route && candidate.id == match.id;
            });
            if (existing == matches_.end()) matches_.append(std::move(match));
            else {
                existing->snippet = match.snippet;
                existing->highlight = match.highlight;
            }
        }
    }
    std::stable_sort(matches_.begin(), matches_.end(), [&](const auto &a, const auto &b) {
        if (score(a) != score(b)) return score(a) < score(b);
        return QString::compare(a.title, b.title, Qt::CaseInsensitive) < 0;
    });
    const int count = matches_.size();
    if (matches_.size() > 80) matches_.resize(80);
    results_->clear();
    int current = 0;
    for (int i = 0; i < matches_.size(); ++i) {
        const auto &entry = matches_.at(i);
        QString context;
        if (!entry.id.isEmpty()) {
            for (const auto &page : std::as_const(pages_))
                if (page.route == entry.route) { context = page.title; break; }
            if (entry.id != entry.title) context += " · " + entry.id;
        }
        if (context.isEmpty()) context = text("Workspace page", "Trang làm việc");
        auto *item = new QListWidgetItem(entry.title, results_);
        item->setData(ContextRole, entry.snippet.isEmpty() ? context : entry.snippet);
        item->setData(Qt::UserRole + 2, entry.highlight);
        item->setData(Qt::AccessibleDescriptionRole, context + (entry.snippet.isEmpty() ? QString{} : " · " + entry.snippet));
        item->setToolTip(entry.title + "\n" + context + (entry.extra.isEmpty() ? QString{} : "\n" + entry.extra)
            + (entry.snippet.isEmpty() ? QString{} : "\n" + entry.snippet));
        if (entry.route == previousRoute && entry.id == previousId) current = i;
    }
    results_->setVisible(!matches_.isEmpty());
    if (results_->count()) {
        results_->setCurrentRow(current);
        results_->setFixedHeight(results_->sizeHintForRow(0) * qMin(4, results_->count()) + 2);
    }
    if (term.isEmpty()) {
        feedback_->setText(text("↑ ↓ Select  ·  Enter Open", "↑ ↓ Chọn  ·  Enter Mở"));
    } else if (!pending_.isEmpty() || runLookup_ || documentProjection_ || debounce_->isActive()) {
        feedback_->setText(text("Searching local records…", "Đang tìm trong hồ sơ cục bộ…"));
    } else if (count > matches_.size()) {
        feedback_->setText(text("Showing the first %1 matches. Refine the search.", "Đang hiện %1 kết quả đầu tiên. Hãy thu hẹp truy vấn.").arg(matches_.size()));
    } else if (matches_.isEmpty()) {
        feedback_->setText(unavailable_.isEmpty() && !runUnavailable_ ? text("No matching records.", "Chưa có hồ sơ phù hợp.")
            : text("No matches in available sources. Some sources failed.", "Không có kết quả trong nguồn khả dụng. Có nguồn đọc lỗi."));
    } else if (!term.isEmpty() && (!unavailable_.isEmpty() || runUnavailable_)) {
        feedback_->setText(text("Some sources are unavailable.", "Một số nguồn không khả dụng."));
    } else {
        feedback_->setText(text("%1 results  ·  ↑ ↓ Select  ·  Enter Open", "%1 kết quả  ·  ↑ ↓ Chọn  ·  Enter Mở").arg(count));
    }
    if (!term.isEmpty() && pending_.isEmpty() && !documentProjection_ && !debounce_->isActive()) {
        QString coverage;
        if (totalReferences_ >= 0 && indexedReferences_ >= 0)
            coverage = text("References indexed (%1/%2).", "Đã lập chỉ mục tài liệu tham chiếu (%1/%2).")
                .arg(indexedReferences_).arg(totalReferences_);
        if (documentSearchLimited_)
            coverage += ' ' + text("Document content search is limited.", "Tìm nội dung tài liệu có giới hạn.");
        else if (totalReferences_ > 0 && indexedReferences_ == totalReferences_)
            coverage += ' ' + text("Document content coverage is complete.", "Đã bao phủ đầy đủ nội dung tài liệu.");
        if (!coverage.isEmpty()) feedback_->setText(feedback_->text() + ' ' + coverage.trimmed());
    }
    if (isVisible()) fitPanel();
}

void DashboardSearch::finish(int row)
{
    if (!isVisible() || row < 0 || row >= matches_.size()) return;
    const auto match = matches_.at(row);
    dismiss();
    if (activated) activated(match.route, match.id, match.highlight);
}
