#include "dashboard.h"
#include "dashboard_icons.h"
#include "dashboard_columns.h"
#include "dashboard_color_contrast.h"
#include "dashboard_table_rows.h"
#include "dashboard_typography.h"
#include "dashboard_activity.h"
#include "dashboard_search.h"
#include "dashboard_registry.h"
#include <QStyleHints>
#include <QStyledItemDelegate>
#include "dashboard_pages.h"
#include "dashboard_process.h"
#include "dashboard_status.h"
#include "dashboard_settings.h"
#include "dashboard_workflow.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCache>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QResource>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QDir>
#include <QGridLayout>
#include <QHeaderView>
#include <QIcon>
#include <QIconEngine>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableView>
#include <QAbstractTableModel>
#include <QSortFilterProxyModel>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QRegularExpression>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextFragment>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <array>
#include <utility>

class DashboardRecordModel final : public DashboardTableRows {
public:
    explicit DashboardRecordModel(QObject *parent = nullptr) : DashboardTableRows(2, parent)
    {
        setHeaders({"Task", "Readiness", "ID", "Revision"});
    }

    void replace(QList<QStringList> values, const QStringList &headings)
    {
        setHeaders(headings);
        setRows(std::move(values));
    }
};

namespace {
struct Page {
    const char *query;
    const char *english;
    const char *vietnamese;
};

class DashboardLoadingBar final : public QWidget {
public:
    explicit DashboardLoadingBar(QWidget *parent) : QWidget(parent)
    {
        setObjectName("workspaceLoadingBar");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        parent->installEventFilter(this);
        window()->installEventFilter(this);
        syncWidth();
        hide();

        visibilityDelay_.setSingleShot(true);
        connect(&visibilityDelay_, &QTimer::timeout, this, [this] {
            if (loading_) {
                shown_.restart();
                raise();
            }
            setVisible(loading_);
        });
        frameTimer_.setInterval(32);
        connect(&frameTimer_, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    }

    void setLoading(bool active)
    {
        loading_ = active;
        visibilityDelay_.stop();
        if (active && isHidden()) visibilityDelay_.start(150);
        else if (!active && !isHidden())
            visibilityDelay_.start(qMax(110, 180 - int(shown_.elapsed())));
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object == parent() && event->type() == QEvent::Resize) syncWidth();
        if (object == window() && event->type() == QEvent::WindowStateChange) updateMotion();
        return QWidget::eventFilter(object, event);
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        updateMotion();
    }

    void hideEvent(QHideEvent *event) override
    {
        frameTimer_.stop();
        QWidget::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const auto accent = palette().color(QPalette::Highlight);
        auto track = accent;
        track.setAlpha(55);
        painter.fillRect(rect(), track);

        const qreal length = width() * 0.24;
        const qreal phase = frameTimer_.isActive() ? (elapsed_.elapsed() % 1300) / 1300.0 : 0.5;
        const qreal offset = (width() + length) * phase - length;
        auto edge = accent;
        edge.setAlpha(0);
        QLinearGradient sweep(offset, 0, offset + length, 0);
        sweep.setColorAt(0, edge);
        sweep.setColorAt(0.52, accent);
        sweep.setColorAt(1, edge);
        painter.fillRect(QRectF(offset, 0, length, height()), sweep);
    }

private:
    void syncWidth() { setGeometry(0, 0, parentWidget()->width(), 3); }

    void updateMotion()
    {
        if (isVisible() && !window()->isMinimized() && style()->styleHint(QStyle::SH_Widget_Animate, nullptr, this)) {
            elapsed_.restart();
            frameTimer_.start();
        } else {
            frameTimer_.stop();
        }
        update();
    }

    bool loading_ = false;
    QTimer visibilityDelay_;
    QTimer frameTimer_;
    QElapsedTimer elapsed_, shown_;
};

class HistoricalTaskRows final : public DashboardTableRowDelegate {
public:
    using DashboardTableRowDelegate::DashboardTableRowDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto size = DashboardTableRowDelegate::sizeHint(option, index);
        size.setHeight(option.fontMetrics.lineSpacing() * 2 + 12);
        return size;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto item = option;
        initStyleOption(&item, index);
        const auto title = item.text;
        item.text.clear();
        const auto *style = item.widget ? item.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &item, painter, item.widget);
        const auto ink = item.palette.color(item.state.testFlag(QStyle::State_Selected)
            ? QPalette::HighlightedText : QPalette::Text);
        painter->save();
        painter->setClipRect(item.rect);
        painter->setPen(ink);
        auto font = item.font;
        font.setWeight(QFont::DemiBold);
        painter->setFont(font);
        const QFontMetrics heading(font);
        auto area = item.rect.adjusted(9, 5, -8, 0);
        area.setHeight(heading.lineSpacing());
        painter->drawText(area, Qt::AlignLeft | Qt::AlignVCenter,
                          heading.elidedText(title, Qt::ElideRight, area.width()));
        const auto id = index.siblingAtColumn(2).data().toString();
        area.translate(0, area.height() + 1);
        painter->setFont(item.font);
        painter->drawText(area, Qt::AlignLeft | Qt::AlignVCenter,
                          item.fontMetrics.elidedText(id, Qt::ElideRight, area.width()));
        painter->restore();
    }
};

class NavigationGroups final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto size = QStyledItemDelegate::sizeHint(option, index);
        if (const auto *view = qobject_cast<const QListWidget *>(option.widget)) {
            const int textWidth = qMax(1, view->viewport()->width() - view->iconSize().width() - 26);
            const auto bounds = option.fontMetrics.boundingRect(0, 0, textWidth, 0, Qt::TextWordWrap,
                                                               index.data().toString());
            size.setHeight(qMax(size.height(), bounds.height() + 12));
        }
        if (startsGroup(index.row())) size.rheight() += 8;
        return size;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto item = option;
        if (startsGroup(index.row())) {
            painter->save();
            painter->setPen(QColor(174, 202, 230, 78));
            painter->drawLine(item.rect.left() + 7, item.rect.top() + 3,
                              item.rect.right() - 7, item.rect.top() + 3);
            painter->restore();
            item.rect.adjust(0, 8, 0, 0);
        }
        QStyledItemDelegate::paint(painter, item, index);
    }

private:
    static bool startsGroup(int row) { return row == 2 || row == 6 || row == 9; }
};

constexpr std::array pages{
    Page{"Overview","Dashboard","Tổng quan"},
    Page{"Repositories","Repositories","Kho mã"},
    Page{"Roadmap","Roadmap & Plans","Lộ trình và kế hoạch"},
    Page{"Tasks","Historical tasks","Nhiệm vụ lịch sử"},
    Page{"Progress","Progress & Changelog","Tiến độ và nhật ký"},
    Page{"Continuity","Task Continuity","Tiếp nối nhiệm vụ"},
    Page{"Quality","Testing","Kiểm thử"},
    Page{"Benchmark","Benchmark","Đo kiểm"},
    Page{"Evidence","Reports & Evidence","Báo cáo và bằng chứng"},
    Page{"Rules","Rules & Skills","Quy tắc và kỹ năng"},
    Page{"Archive","Archive","Lưu trữ"},
    Page{"Settings","Settings","Cài đặt"},
    Page{"Tools","Environments","Môi trường"},
};

enum ArchiveTab { ArchivedRecords, Trash, HistoricalTasks, ImportedDocuments };

QLabel *plainLabel(const char *name = "")
{
    auto *label = new QLabel;
    label->setObjectName(name);
    label->setTextFormat(Qt::PlainText);
    return label;
}

QScrollArea *scrollingPage()
{
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->viewport()->setObjectName("dashboardViewport");
    area->viewport()->setAttribute(Qt::WA_StyledBackground);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    area->setSizeAdjustPolicy(QAbstractScrollArea::AdjustIgnored);
    return area;
}

QString textValue(const QJsonValue &value)
{
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson());
    if (value.isArray())
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson());
    return value.toVariant().toString();
}

QJsonValue payload(const QJsonObject &section)
{
    const auto data = section.value("data");
    const auto object = data.toObject();
    return object.contains("schemaVersion") && object.contains("result") ? object.value("result") : data;
}

QString historicalReadiness(const QString &state, bool vietnamese)
{
    if (state == "completion-unverified") return vietnamese ? QStringLiteral("Chưa kiểm chứng") : QStringLiteral("Unverified");
    if (state == "accepted") return vietnamese ? QStringLiteral("Đã nghiệm thu") : QStringLiteral("Accepted");
    if (state == "cancelled") return vietnamese ? QStringLiteral("Đã hủy") : QStringLiteral("Cancelled");
    if (state == "continuity") return vietnamese ? QStringLiteral("Cần tiếp tục") : QStringLiteral("Needs resume");
    if (state == "in-review") return vietnamese ? QStringLiteral("Đang rà soát") : QStringLiteral("In review");
    if (state == "ready") return vietnamese ? QStringLiteral("Sẵn sàng") : QStringLiteral("Ready");
    if (state == "blocked") return vietnamese ? QStringLiteral("Bị chặn") : QStringLiteral("Blocked");
    return state;
}

QString shortened(const QString &revision)
{
    return revision.isEmpty() ? QStringLiteral("—") : revision.left(12);
}

class LocalTextDocument final : public QTextDocument {
public:
    using QTextDocument::QTextDocument;

protected:
    QVariant loadResource(int type, const QUrl &) override
    {
        // Pinned Markdown may contain image syntax. Never resolve its resource URLs.
        if (type == QTextDocument::ImageResource) {
            QImage placeholder(1, 1, QImage::Format_ARGB32_Premultiplied);
            placeholder.fill(Qt::transparent);
            return placeholder;
        }
        return {};
    }
};

class DocumentBrowser final : public QTextBrowser {
public:
    explicit DocumentBrowser(bool refreshViewportOnScroll = false) : refreshViewportOnScroll_(refreshViewportOnScroll)
    {
        setOpenLinks(false);
        setOpenExternalLinks(false);
        setDocument(new LocalTextDocument(this));
        setUndoRedoEnabled(false);
        document()->setDocumentMargin(12);
    }

    void markdown(const QString &source)
    {
        ensurePolished();
        if (refreshViewportOnScroll_) document()->setLayoutEnabled(false);
        document()->setDefaultFont(font());
        document()->setMarkdown(source, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML);
        // Local documents are shown as content. Links have no implicit navigation authority.
        QList<QPair<int,int>> links;
        for (auto block = document()->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto fragment = it.fragment();
                if (fragment.isValid() && fragment.charFormat().isAnchor())
                    links.append({fragment.position(), fragment.length()});
            }
        }
        for (const auto &link : links) {
            QTextCursor cursor(document());
            cursor.setPosition(link.first);
            cursor.setPosition(link.first + link.second, QTextCursor::KeepAnchor);
            QTextCharFormat style;
            style.setAnchor(false);
            style.setAnchorHref({});
            style.setFontUnderline(false);
            style.setForeground(palette().brush(QPalette::Text));
            cursor.mergeCharFormat(style);
        }
        if (refreshViewportOnScroll_) document()->setLayoutEnabled(true);
        moveCursor(QTextCursor::Start);
    }

protected:
    void scrollContentsBy(int dx, int dy) override
    {
        QTextBrowser::scrollContentsBy(dx, dy);
        if (refreshViewportOnScroll_) viewport()->update();
    }

    bool event(QEvent *event) override
    {
        const bool handled = QTextBrowser::event(event);
        if (dashboardFontEvent(event->type()))
            document()->setDefaultFont(font());
        return handled;
    }

private:
    const bool refreshViewportOnScroll_;
};


class ReferenceLibrary final : public QWidget {
public:
    ReferenceLibrary(const DashboardConnection &connection, QSettings &preferences, bool vietnamese,
                     QWidget *parent, std::function<void()> refresh)
        : QWidget(parent), source_(connection), preferences_(preferences), vietnamese_(vietnamese), reader_(this)
    {
        setObjectName("referenceLibrary");
        setAttribute(Qt::WA_StyledBackground);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);

        auto *toolbar = new DashboardControlRow;
        toolbar->setSpacing(8);
        search_ = new QLineEdit;
        search_->setObjectName("referenceSearch");
        search_->setClearButtonEnabled(true);
        search_->setMinimumWidth(145);
        search_->setMaximumWidth(320);
        search_->addAction(dashboardMenuIcon(DashboardGlyph::Search, *search_), QLineEdit::LeadingPosition);
        toolbar->addWidget(search_, 1);
        categoryFilter_ = new DashboardComboBox;
        categoryFilter_->setObjectName("referenceCategoryFilter");
        toolbar->addWidget(categoryFilter_);
        toolbar->addStretch();
        pin_ = new QLabel;
        pin_->setObjectName("meta");
        toolbar->addWidget(pin_);
        refresh_ = new QPushButton;
        refresh_->setObjectName("referenceRefresh");
        refresh_->setIcon(dashboardMenuIcon(DashboardGlyph::Refresh, *refresh_));
        toolbar->addWidget(refresh_);
        layout->addLayout(toolbar);
        feedback_ = textLabel({}, "referenceCatalogStatus");
        layout->addWidget(feedback_);
        noMatches_ = textLabel({}, "referenceCatalogStatus");
        noMatches_->hide();
        layout->addWidget(noMatches_);
        connect(refresh_, &QPushButton::clicked, this, [this, refresh] {
            rememberPosition();
            reload_ = true;
            cache_.clear();
            reader_.cancel();
            requested_.clear();
            refresh();
        });

        split_ = new DashboardSplitter(Qt::Horizontal);
        split_->setObjectName("referenceSplitter");
        split_->setChildrenCollapsible(false);
        tree_ = new QTreeWidget;
        tree_->setObjectName("referenceTree");
        tree_->setColumnCount(2);
        tree_->header()->setStretchLastSection(false);
        tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tree_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tree_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        tree_->setExpandsOnDoubleClick(false);
        tree_->setUniformRowHeights(true);
        enableDashboardOverlayScrollBar(tree_);
        split_->addWidget(tree_);

        auto *panel = new QFrame;
        panel->setObjectName("referenceReaderPanel");
        auto *body = new QVBoxLayout(panel);
        body->setContentsMargins(12, 10, 12, 10);
        body->setSpacing(7);
        auto *heading = new DashboardControlRow;
        category_ = textLabel({}, "badge");
        category_->setWordWrap(false);
        heading->addWidget(category_);
        heading->addStretch();
        english_ = new QPushButton("EN");
        vietnameseButton_ = new QPushButton("VI");
        english_->setObjectName("referenceEnglish");
        vietnameseButton_->setObjectName("referenceVietnamese");
        for (auto *button : {english_, vietnameseButton_}) {
            button->setCheckable(true);
            heading->addWidget(button);
        }
        body->addLayout(heading);
        title_ = textLabel({}, "referenceDocumentTitle");
        title_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        body->addWidget(title_);
        readerStatus_ = textLabel({}, "referenceReaderStatus");
        body->addWidget(readerStatus_);
        browser_ = new DocumentBrowser(true);
        browser_->setObjectName("referenceMarkdown");
        browser_->setMinimumWidth(0);
        auto *findBar = new QWidget;
        findBar->setObjectName("referenceFindBar");
        auto *findControls = new DashboardControlRow(findBar);
        find_ = new QLineEdit;
        find_->setObjectName("referenceFind");
        find_->setClearButtonEnabled(true);
        findControls->addWidget(find_, 1);
        findResult_ = textLabel({}, "meta");
        findControls->addWidget(findResult_);
        findPrevious_ = new QPushButton;
        findNext_ = new QPushButton;
        closeFind_ = new QPushButton;
        for (auto *button : {findPrevious_, findNext_, closeFind_}) findControls->addWidget(button);
        body->addWidget(findBar);
        findBar->hide();
        connect(findPrevious_, &QPushButton::clicked, this, [this] { findText(true); });
        connect(findNext_, &QPushButton::clicked, this, [this] { findText(); });
        connect(find_, &QLineEdit::returnPressed, this, [this] { findText(); });
        connect(find_, &QLineEdit::textEdited, this, [this] { findResult_->clear(); });
        const auto closeFind = [this, findBar] { findBar->hide(); browser_->setFocus(); };
        connect(closeFind_, &QPushButton::clicked, this, closeFind);
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), findBar);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        connect(escape, &QShortcut::activated, this, closeFind);
        body->addWidget(browser_, 1);

        technical_ = new QToolButton;
        technical_->setObjectName("referenceTechnical");
        technical_->setCheckable(true);
        technical_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setDashboardDisclosureIcon(technical_, false);
        body->addWidget(technical_, 0, Qt::AlignLeft);
        metadata_ = new QWidget;
        auto *sourceLayout = new QVBoxLayout(metadata_);
        sourceLayout->setContentsMargins(2, 0, 2, 0);
        provenance_ = textLabel({}, "meta");
        provenance_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        sourceLayout->addWidget(provenance_);
        copySource_ = new QPushButton;
        copySource_->setObjectName("referenceCopySource");
        sourceLayout->addWidget(copySource_, 0, Qt::AlignLeft);
        body->addWidget(metadata_);
        metadata_->hide();
        technical_->hide();
        connect(technical_, &QToolButton::toggled, this, [this](bool open) {
            metadata_->setVisible(open && technical_->isVisible());
            setDashboardDisclosureIcon(technical_, open);
        });
        connect(copySource_, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(provenance_->text()); });

        split_->addWidget(panel);
        layout->addWidget(split_, 1);
        restoreSplit();
        connect(split_, &QSplitter::splitterMoved, this, [this] {
            const auto sizes = split_->sizes();
            const int total = sizes.value(0) + sizes.value(1);
            if (total) preferences_.setValue(splitPreference(), qRound(100.0 * sizes[0] / total));
        });

        connect(search_, &QLineEdit::textChanged, this, [this] { filter(); });
        connect(categoryFilter_, &QComboBox::currentIndexChanged, this, [this] { filter(); });
        const auto savedLanguage = preferences_.value("references/readerLanguage").toString();
        if (savedLanguage == "en" || savedLanguage == "vi") preferredLanguage_ = savedLanguage;
        connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
            if (!item) return;
            const auto key = item->data(0, Qt::UserRole).toString();
            if (!byKey_.contains(key) || selected_ == key) return;
            selected_ = key;
            navigationLanguage_.clear();
            highlight_.clear();
            readSelection();
        });
        for (auto *button : {english_, vietnameseButton_}) {
            connect(button, &QPushButton::clicked, this, [this, button] {
                preferredLanguage_ = button == english_ ? "en" : "vi";
                preferences_.setValue("references/readerLanguage", preferredLanguage_);
                navigationLanguage_.clear();
                highlight_.clear();
                readSelection();
            });
        }
        connect(&reader_, &CoreClient::completed, this, [this](const QJsonObject &reply, const QString &error) {
            const auto id = std::exchange(requested_, QString{});
            if (id.isEmpty() || active_.id != id) return;
            QJsonObject document;
            QString reason = error;
            for (const auto &entry : reply.value("sections").toArray()) {
                const auto section = entry.toObject();
                if (section.value("id") == "Committed document" && section.value("status") == "PASS")
                    document = payload(section).toObject();
                if (reason.isEmpty() && section.value("status") != "PASS") reason = section.value("reason").toString();
            }
            static const QRegularExpression sha(QStringLiteral("\\A[0-9a-f]{64}\\z"));
            if (document.value("path") != active_.path || document.value("revision") != source_.revision ||
                !sha.match(document.value("sha256").toString()).hasMatch() || !document.value("text").isString()) {
                render({});
                readerStatus_->setText(reason.isEmpty() ? copy("Document unavailable at this revision.",
                                                               "Tài liệu không có tại revision này.") : reason);
                readerStatus_->show();
                return;
            }
            const auto cost = qMax(1, int(document.value("text").toString().size() * 2 / 1024) + 1);
            cache_.insert(cacheKey(id), new QJsonObject(document), cost);
            render(document);
        });
        retranslate(vietnamese);
    }

    void updateCatalog(const QJsonObject &response, const QString &error, bool busy, bool vietnamese)
    {
        if (vietnamese != vietnamese_) retranslate(vietnamese);
        refresh_->setEnabled(!busy);
        QJsonArray rows;
        QString issue = error;
        for (const auto &entry : response.value("sections").toArray()) {
            const auto section = entry.toObject();
            if (section.value("id") == "Technical references" && section.value("status") == "PASS") {
                const auto data = payload(section);
                rows = data.isArray() ? data.toArray() : data.isObject() ? QJsonArray{data} : QJsonArray{};
            } else if (issue.isEmpty() && section.value("status") == "BLOCKED") issue = section.value("reason").toString();
        }
        feedback_->setText(busy ? copy("Loading pinned references…", "Đang tải danh mục đã ghim…") :
            !issue.isEmpty() ? issue : rows.isEmpty() ? copy("No pinned references available.", "Chưa có tài liệu đã ghim.") : QString{});
        feedback_->setVisible(!feedback_->text().isEmpty());
        if (!busy && (catalog_ != rows || reload_)) {
            catalog_ = rows;
            if (std::exchange(reload_, false)) active_ = {};
            rebuild();
        }
    }

    void focusDocument(const QString &id, const QString &highlight)
    {
        if (id.isEmpty()) {
            search_->setFocus();
            return;
        }
        pendingId_ = id;
        pendingHighlight_ = highlight;
        selectPending();
    }

    void openFind()
    {
        auto *bar = find_->parentWidget();
        bar->show();
        find_->setFocus(Qt::ShortcutFocusReason);
        find_->selectAll();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        const auto orientation = event->size().width() < 690 ? Qt::Vertical : Qt::Horizontal;
        if (split_ && split_->orientation() != orientation) {
            split_->setOrientation(orientation);
            restoreSplit();
            QTimer::singleShot(0, tree_, [tree = tree_] {
                if (auto *item = tree->currentItem(); item && !item->isHidden()) tree->scrollToItem(item);
            });
        }
    }

private:
    struct Variant { QString id, path, title; bool available = false; };
    struct Reference { QString category; QStringList folders; Variant en, vi; bool navigationIndex = false; };

    QString copy(const char *english, const char *vietnamese) const
    {
        return QString::fromUtf8(vietnamese_ ? vietnamese : english);
    }

    static QLabel *textLabel(const QString &value, const char *name)
    {
        auto *text = new QLabel(value);
        text->setObjectName(name);
        text->setTextFormat(Qt::PlainText);
        text->setWordWrap(true);
        text->setMinimumWidth(0);
        return text;
    }

    QString categoryName(const QString &key) const
    {
        if (key == "instructions") return copy("Agent Instructions", "Chỉ dẫn Agent");
        if (key == "policies") return copy("Policies", "Chính sách");
        if (key == "rules") return copy("Rules", "Quy tắc");
        if (key == "skills") return copy("Skills", "Kỹ năng");
        if (key == "docs") return copy("Documentation", "Tài liệu");
        if (key == "hooks") return copy("Hooks", "Hook");
        if (key == "workflows") return copy("Workflows", "Quy trình");
        return key;
    }

    QString splitPreference() const
    {
        return split_->orientation() == Qt::Horizontal ? "references/horizontalShare" : "references/verticalShare";
    }

    void restoreSplit()
    {
        const int share = qBound(20, preferences_.value(splitPreference(), 30).toInt(), 65);
        split_->setSizes({10 * share, 10 * (100 - share)});
    }

    void retranslate(bool vietnamese)
    {
        vietnamese_ = vietnamese;
        search_->setPlaceholderText(copy("Filter documents", "Lọc tài liệu"));
        search_->setToolTip(copy("Filter by title, category or path. Use Ctrl+F to find text in the current document.",
                                 "Lọc theo tiêu đề, danh mục hoặc đường dẫn. Dùng Ctrl+F để tìm trong tài liệu đang đọc."));
        search_->setAccessibleName(search_->placeholderText());
        const auto libraryName = copy("Reference library", "Thư viện tham chiếu");
        tree_->setHeaderLabels({libraryName, QString{}});
        tree_->setAccessibleName(libraryName);
        {
            categoryFilter_->setAccessibleName(copy("Document category", "Danh mục tài liệu"));
        }
        find_->setPlaceholderText(copy("Find in document", "Tìm trong tài liệu"));
        find_->setAccessibleName(find_->placeholderText());
        findPrevious_->setText(copy("Previous", "Trước"));
        findNext_->setText(copy("Next", "Sau"));
        closeFind_->setText(copy("Close", "Đóng"));
        const auto revision = source_.revision.left(8);
        pin_->setText(copy("Pinned · %1", "Đã ghim · %1").arg(revision));
        pin_->setToolTip(copy("Pinned reference · Read-only", "Tham chiếu đã ghim · Chỉ đọc"));
        pin_->setAccessibleName(pin_->toolTip() + " · " + revision);
        refresh_->setText(copy("Refresh", "Làm mới"));
        english_->setAccessibleName(copy("English", "Tiếng Anh"));
        vietnameseButton_->setAccessibleName(copy("Vietnamese", "Tiếng Việt"));
        technical_->setText(copy("Source metadata", "Thông tin nguồn"));
        copySource_->setText(copy("Copy source metadata", "Sao chép thông tin nguồn"));
        if (const auto *document = cache_.object(cacheKey(rendered_))) describeSource(*document);
        rebuild();
    }

    QString referenceTitle(const Reference &reference) const
    {
        if (vietnamese_ && !reference.vi.title.isEmpty()) return reference.vi.title;
        return !reference.en.title.isEmpty() ? reference.en.title : reference.vi.title;
    }

    void rebuild()
    {
        const QSignalBlocker paused(tree_);
        const int scroll = tree_->verticalScrollBar()->value();
        if (!filtering_) rememberGroups();
        byKey_.clear();
        byId_.clear();
        for (const auto &value : catalog_) {
            const auto row = value.toObject();
            const auto id = row.value("id").toString();
            const auto path = row.value("path").toString();
            if (id.isEmpty() || path.isEmpty()) continue;
            const bool vi = row.value("language") == "vi" || path.startsWith("vi/");
            const auto key = row.value("key").toString(id.startsWith("vi-") ? id.mid(3) : id);
            auto &reference = byKey_[key];
            reference.navigationIndex = row.value("navigationIndex").toBool();
            reference.category = row.value("category").toString(path == "AGENTS.md" || path == "vi/AGENTS.md"
                                                                 ? QStringLiteral("instructions") : path.section('/', 1, 1));
            if (reference.folders.isEmpty())
                for (const auto &folder : row.value("groups").toArray()) reference.folders.append(folder.toString());
            auto &entry = vi ? reference.vi : reference.en;
            auto title = row.value("title").toString();
            if (title.isEmpty() || title == path) {
                auto stem = QFileInfo(path).completeBaseName();
                if (stem == "SKILL") stem = path.section('/', -2, -2);
                if (stem.startsWith("cirnet-")) stem.remove(0, 7);
                title = stem.replace('-', ' ');
                if (!title.isEmpty()) title[0] = title[0].toUpper();
            }
            entry = {id, path, title, row.value("available").toBool(true)};
            byId_.insert(id, key);
        }

        tree_->clear();
        leaves_.clear();
        const QHash<QString, DashboardGlyph> glyphs{
            {"instructions", DashboardGlyph::Evidence}, {"policies", DashboardGlyph::Shield},
            {"rules", DashboardGlyph::List}, {"skills", DashboardGlyph::Tools}
        };
        QStringList categories;
        for (auto it = byKey_.cbegin(); it != byKey_.cend(); ++it)
            if (!it->category.isEmpty() && !it->navigationIndex) categories.append(it->category);
        categories.removeDuplicates();
        categories.sort(Qt::CaseSensitive);
        const QStringList preferredOrder{"instructions", "policies", "rules", "skills", "docs"};
        QStringList orderedCategories;
        for (const auto &key : preferredOrder) {
            if (categories.removeOne(key)) orderedCategories.append(key);
        }
        orderedCategories.append(categories);
        const QSignalBlocker pausedCategory(categoryFilter_);
        const auto previousCategory = categoryFilter_->currentData();
        categoryFilter_->clear();
        categoryFilter_->addItem(copy("All categories", "Mọi danh mục"), QString{});
        for (const auto &key : orderedCategories) categoryFilter_->addItem(categoryName(key), key);
        categoryFilter_->setCurrentIndex(qMax(0, categoryFilter_->findData(previousCategory)));
        for (const auto &key : orderedCategories) {
            const auto glyph = glyphs.value(key, DashboardGlyph::Book);
            auto *group = new QTreeWidgetItem(tree_, {categoryName(key)});
            group->setFlags(Qt::ItemIsEnabled);
            auto font = tree_->font();
            font.setBold(true);
            group->setFont(0, font);
            group->setIcon(0, dashboardMenuIcon(glyph, *tree_));
            QStringList members;
            for (auto it = byKey_.cbegin(); it != byKey_.cend(); ++it)
                if (it->category == key && !it->navigationIndex) members.append(it.key());
            std::sort(members.begin(), members.end(), [this](const auto &left, const auto &right) {
                return QString::localeAwareCompare(referenceTitle(byKey_[left]), referenceTitle(byKey_[right])) < 0;
            });
            group->setData(0, Qt::UserRole + 1, key);
            group->setText(1, QLocale().toString(members.size()));
            group->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
            QHash<QString, QTreeWidgetItem *> folders;
            for (const auto &member : members) {
                const auto &reference = byKey_[member];
                auto *parent = group;
                QString folderKey = key;
                const auto path = (!reference.en.path.isEmpty() ? reference.en.path : reference.vi.path).split('/');
                for (qsizetype i = 0; i < reference.folders.size(); ++i) {
                    folderKey += '/' + path.value(i + 2);
                    auto *&folder = folders[folderKey];
                    if (!folder) {
                        folder = new QTreeWidgetItem(parent, {reference.folders.at(i)});
                        folder->setFlags(Qt::ItemIsEnabled);
                        folder->setData(0, Qt::UserRole + 1, folderKey);
                        folder->setIcon(0, dashboardMenuIcon(DashboardGlyph::Book, *tree_));
                    }
                    parent = folder;
                }
                const bool skillRoot = key == "skills" && path.constLast() == "SKILL.md" && parent != group;
                auto *item = skillRoot ? parent : new QTreeWidgetItem(parent);
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                item->setText(0, referenceTitle(reference));
                item->setData(0, Qt::UserRole, member);
                item->setToolTip(0, referenceTitle(reference));
                item->setIcon(0, dashboardMenuIcon(skillRoot ? DashboardGlyph::Tools : DashboardGlyph::Evidence, *tree_));
                leaves_.insert(member, item);
            }
            group->setExpanded(expansion_.value(key, true));
        }
        filter();
        if (!selectPending()) {
            if (!byKey_.contains(selected_)) {
                selected_.clear();
                for (QTreeWidgetItemIterator it(tree_, QTreeWidgetItemIterator::Selectable); *it; ++it) {
                    selected_ = (*it)->data(0, Qt::UserRole).toString();
                    break;
                }
            }
            if (auto *item = leaves_.value(selected_)) tree_->setCurrentItem(item);
            readSelection();
        }
        tree_->verticalScrollBar()->setValue(scroll);
    }

    void rememberGroups()
    {
        for (QTreeWidgetItemIterator it(tree_, QTreeWidgetItemIterator::HasChildren); *it; ++it) {
            const auto *group = *it;
            expansion_.insert(group->data(0, Qt::UserRole + 1).toString(), group->isExpanded());
        }
    }

    void filter()
    {
        const auto query = search_->text().trimmed();
        const auto category = categoryFilter_->currentData().toString();
        const bool applyFilter = !query.isEmpty() || !category.isEmpty();
        if (!filtering_ && applyFilter) rememberGroups();
        filtering_ = applyFilter;
        const QSignalBlocker paused(tree_);
        int visible = 0;
        for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
            auto *group = tree_->topLevelItem(i);
            const auto key = group->data(0, Qt::UserRole + 1).toString();
            const int matches = filterBranch(group, query, category.isEmpty() || category == key);
            visible += matches;
        }
        if (auto *reading = leaves_.value(selected_); reading && !reading->isHidden()) tree_->setCurrentItem(reading);
        noMatches_->setText(copy("No matching documents", "Không có tài liệu phù hợp"));
        noMatches_->setVisible(filtering_ && !visible && !catalog_.isEmpty());
    }

    int filterBranch(QTreeWidgetItem *item, const QString &query, bool categoryMatches)
    {
        int matches = 0;
        const auto member = byKey_.constFind(item->data(0, Qt::UserRole).toString());
        if (categoryMatches && member != byKey_.cend()) {
            const auto &row = member.value();
            const auto terms = QStringList{row.en.title, row.vi.title, row.en.path, row.vi.path,
                row.en.id, row.vi.id, categoryName(row.category), row.folders.join(' ')}.join(' ');
            matches = terms.contains(query, Qt::CaseInsensitive);
        }
        for (int i = 0; i < item->childCount(); ++i) matches += filterBranch(item->child(i), query, categoryMatches);
        item->setHidden(!matches);
        if (item->childCount()) {
            const auto branch = item->data(0, Qt::UserRole + 1).toString();
            item->setExpanded(!query.isEmpty() || expansion_.value(branch, !item->parent()));
        }
        if (!item->parent()) item->setText(1, QLocale().toString(matches));
        return matches;
    }

    bool selectPending()
    {
        const auto selected = byId_.value(pendingId_);
        if (selected.isEmpty()) return false;
        const auto id = std::exchange(pendingId_, {});
        const auto &reference = byKey_[selected];
        selected_ = selected;
        navigationLanguage_ = reference.vi.id == id ? "vi" : "en";
        highlight_ = std::exchange(pendingHighlight_, {});
        auto *item = leaves_.value(selected);
        if (!item) {
            const QSignalBlocker paused(tree_);
            tree_->setCurrentItem(nullptr);
            readSelection();
            return true;
        }
        if (categoryFilter_->currentIndex() && categoryFilter_->currentData() != reference.category)
            categoryFilter_->setCurrentIndex(0);
        if (item->isHidden()) search_->clear();
        for (auto *parent = item->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
        const QSignalBlocker paused(tree_);
        tree_->setCurrentItem(item);
        tree_->scrollToItem(item);
        readSelection();
        return true;
    }

    QString cacheKey(const QString &id) const { return source_.revision + '@' + id; }

    void rememberPosition()
    {
        if (!rendered_.isEmpty()) positions_.insert(rendered_, browser_->verticalScrollBar()->value());
    }

    void readSelection()
    {
        const auto reference = byKey_.value(selected_);
        const auto preference = preferredLanguage_.isEmpty() ? (vietnamese_ ? "vi" : "en") : preferredLanguage_;
        const auto desired = navigationLanguage_.isEmpty() ? preference : navigationLanguage_;
        const bool missing = desired == "vi" ? !reference.vi.available : !reference.en.available;
        const auto &entry = desired == "vi" ? (missing ? reference.en : reference.vi) : (missing ? reference.vi : reference.en);
        category_->setText(selected_.isEmpty() ? QString{} : categoryName(reference.category));
        category_->setVisible(!selected_.isEmpty());
        english_->setEnabled(reference.en.available);
        vietnameseButton_->setEnabled(reference.vi.available);
        english_->setToolTip(reference.en.available ? QString{} : copy("English reference unavailable", "Không có tài liệu tiếng Anh"));
        vietnameseButton_->setToolTip(reference.vi.available ? QString{} : copy("Vietnamese translation unavailable", "Chưa có bản dịch tiếng Việt"));
        english_->setChecked(entry.available && entry.id == reference.en.id);
        vietnameseButton_->setChecked(entry.available && entry.id == reference.vi.id);
        translationMissing_ = missing && entry.available
            ? (desired == "vi" ? vietnameseButton_->toolTip() : english_->toolTip()) : QString{};
        const auto title = entry.title.isEmpty() ? referenceTitle(reference) : entry.title;
        title_->setText(title.isEmpty() ? copy("Select a reference", "Chọn tài liệu tham chiếu") : title);

        if (active_.id == entry.id && active_.path == entry.path && (requested_ == entry.id || rendered_ == entry.id)
            && entry.available) {
            updateReaderStatus(translationMissing_, requested_ == entry.id);
            if (!highlight_.isEmpty() && rendered_ == entry.id) highlightCurrent();
            return;
        }
        rememberPosition();
        reader_.cancel();
        requested_.clear();
        active_ = entry;
        render({});
        if (!entry.available) {
            updateReaderStatus(selected_.isEmpty() ? QString{} : copy("Document unavailable at this revision.",
                                                                    "Tài liệu không có tại revision này."), false);
            return;
        }
        if (const auto *cached = cache_.object(cacheKey(entry.id))) {
            render(*cached);
            return;
        }
        requested_ = entry.id;
        updateReaderStatus(translationMissing_, true);
        reader_.request(source_, "Document", entry.id);
    }

    void updateReaderStatus(const QString &message, bool loading)
    {
        const auto loadingText = loading ? copy("Loading document…", "Đang tải tài liệu…") : QString{};
        readerStatus_->setText(message.isEmpty() ? loadingText : loading ? loadingText + ' ' + message : message);
        readerStatus_->setVisible(!readerStatus_->text().isEmpty());
    }

    void findText(bool previous = false)
    {
        const auto query = find_->text();
        if (query.isEmpty()) {
            findResult_->clear();
            return;
        }
        const auto flags = previous ? QTextDocument::FindFlags(QTextDocument::FindBackward) : QTextDocument::FindFlags{};
        const auto cursor = browser_->textCursor();
        if (!browser_->find(query, flags)) {
            browser_->moveCursor(previous ? QTextCursor::End : QTextCursor::Start);
            if (!browser_->find(query, flags)) {
                browser_->setTextCursor(cursor);
                findResult_->setText(copy("No matches", "Không tìm thấy"));
                return;
            }
        }
        findResult_->clear();
    }

    void highlightCurrent()
    {
        if (highlight_.isEmpty()) return;
        browser_->moveCursor(QTextCursor::Start);
        if (!browser_->find(std::exchange(highlight_, {}))) browser_->verticalScrollBar()->setValue(positions_.value(rendered_));
    }

    void describeSource(const QJsonObject &document)
    {
        provenance_->setText(document.isEmpty() ? QString{} : QStringList{
            copy("Checkout", "Thư mục checkout") + " · " + QDir::toNativeSeparators(source_.repository),
            copy("Path", "Đường dẫn") + " · " + active_.path,
            copy("Revision", "Revision") + " · " + source_.revision,
            "SHA-256 · " + document.value("sha256").toString()}.join('\n'));
    }

    void render(const QJsonObject &document)
    {
        rendered_ = document.isEmpty() ? QString{} : active_.id;
        const auto markdown = document.value("text").toString();
        findResult_->clear();
        browser_->markdown(markdown);
        technical_->setVisible(!document.isEmpty());
        metadata_->setVisible(!document.isEmpty() && technical_->isChecked());
        describeSource(document);
        if (!document.isEmpty()) {
            updateReaderStatus(translationMissing_, false);
            browser_->verticalScrollBar()->setValue(positions_.value(rendered_));
            highlightCurrent();
        }
    }

    DashboardConnection source_;
    QSettings &preferences_;
    bool vietnamese_, filtering_ = false, reload_ = false;
    CoreClient reader_;
    QCache<QString, QJsonObject> cache_{2048};
    QJsonArray catalog_;
    QHash<QString, Reference> byKey_;
    QHash<QString, QString> byId_;
    QHash<QString, QTreeWidgetItem *> leaves_;
    QHash<QString, bool> expansion_;
    QHash<QString, int> positions_;
    Variant active_;
    QString selected_, preferredLanguage_, navigationLanguage_, requested_, rendered_, pendingId_, pendingHighlight_, highlight_, translationMissing_;
    QLineEdit *search_, *find_;
    QComboBox *categoryFilter_;
    QLabel *pin_, *feedback_, *noMatches_, *category_, *title_, *readerStatus_, *provenance_, *findResult_;
    QPushButton *findPrevious_, *findNext_, *closeFind_;
    QPushButton *refresh_, *english_, *vietnameseButton_, *copySource_;
    QToolButton *technical_;
    QWidget *metadata_;
    QSplitter *split_ = nullptr;
    QTreeWidget *tree_;
    DocumentBrowser *browser_;
};

void paintNavigationGlyph(QPainter &painter, int index, const QColor &ink)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(ink, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const auto line = [&](qreal x, qreal y, qreal endX, qreal endY) {
        painter.drawLine(QPointF(x, y), QPointF(endX, endY));
    };
    switch (index) {
    case 0:
        painter.drawPolyline(QPolygonF{{2, 9}, {10, 2}, {18, 9}});
        painter.drawPolyline(QPolygonF{{4.5, 7.5}, {4.5, 17.5}, {8.2, 17.5}, {8.2, 12}, {11.8, 12}, {11.8, 17.5}, {15.5, 17.5}, {15.5, 7.5}});
        break;
    case 1:
        painter.drawEllipse(QRectF(3, 2.5, 14, 5));
        line(3, 5, 3, 15); line(17, 5, 17, 15);
        for (int y : {7, 12}) painter.drawArc(QRectF(3, y, 14, 6), 0, -180 * 16);
        break;
    case 2:
        painter.drawRoundedRect(QRectF(3, 5, 14, 12), 1.5, 1.5);
        line(6.5, 2.5, 6.5, 6.5); line(13.5, 2.5, 13.5, 6.5); line(3, 9, 17, 9);
        break;
    case 3:
        painter.drawPolyline(QPolygonF{{3, 15}, {7, 10}, {12, 12}, {17, 5}});
        painter.setBrush(ink);
        for (const auto point : {QPointF(3, 15), QPointF(7, 10), QPointF(12, 12), QPointF(17, 5)})
            painter.drawEllipse(point, .7, .7);
        break;
    case 4:
        painter.drawRoundedRect(QRectF(3, 3, 8.5, 8.5), 1.4, 1.4);
        painter.drawRoundedRect(QRectF(8.5, 8.5, 8.5, 8.5), 1.4, 1.4);
        break;
    case 5:
        painter.drawArc(QRectF(3, 3, 14, 14), 42 * 16, -310 * 16);
        painter.drawPolyline(QPolygonF{{14.5, 2.5}, {15.8, 5.8}, {12.5, 5.5}});
        line(10, 6.5, 10, 10); line(10, 10, 13, 12);
        break;
    case 6:
        painter.drawPolyline(QPolygonF{{8, 3}, {8, 9}, {3.5, 16}, {4.2, 17.5},
                                       {15.8, 17.5}, {16.5, 16}, {12, 9}, {12, 3}});
        line(6.5, 3, 13.5, 3); line(6.5, 12, 13.5, 12);
        break;
    case 7:
        painter.drawRect(QRectF(3, 11, 4, 6));
        painter.drawRect(QRectF(8, 7, 4, 10));
        painter.drawRect(QRectF(13, 3, 4, 14));
        break;
    case 8:
        painter.drawPolygon(QPolygonF{{4, 2.5}, {11, 2.5}, {16, 7.5}, {16, 17.5}, {4, 17.5}});
        painter.drawPolyline(QPolygonF{{11, 2.5}, {11, 7.5}, {16, 7.5}});
        line(7, 11, 13, 11); line(7, 14, 11, 14);
        break;
    case 9: {
        QPainterPath book;
        book.moveTo(10, 5);
        book.cubicTo(7.5, 3, 4.5, 3, 2.5, 4);
        book.lineTo(2.5, 16);
        book.cubicTo(5, 15, 7.5, 15, 10, 17);
        book.cubicTo(12.5, 15, 15, 15, 17.5, 16);
        book.lineTo(17.5, 4);
        book.cubicTo(15.5, 3, 12.5, 3, 10, 5);
        painter.drawPath(book);
        line(10, 5, 10, 17);
        break;
    }
    case 10:
        painter.drawRoundedRect(QRectF(3.5, 7, 13, 10), 1.3, 1.3);
        painter.drawRoundedRect(QRectF(2.5, 3.5, 15, 4), 1, 1);
        line(8, 11, 12, 11);
        break;
    case int(DashboardGlyph::Open):
        painter.drawPolyline(QPolygonF{{2.5, 15.5}, {2.5, 4.5}, {7.8, 4.5}, {10, 7}, {17, 7}, {17, 9}});
        painter.drawPolygon(QPolygonF{{2.5, 15.5}, {5.5, 9}, {18, 9}, {15, 15.5}});
        break;
    case int(DashboardGlyph::Edit):
        painter.drawPolygon(QPolygonF{{3, 17}, {4, 12}, {13.5, 2.5}, {17.5, 6.5}, {8, 16}});
        line(11.8, 4.2, 15.8, 8.2);
        break;
    case int(DashboardGlyph::Add):
        painter.drawRoundedRect(QRectF(3, 3, 14, 14), 2, 2);
        line(6.5, 10, 13.5, 10); line(10, 6.5, 10, 13.5);
        break;
    case int(DashboardGlyph::Trash):
        line(3, 5.5, 17, 5.5);
        painter.drawPolyline(QPolygonF{{7, 5.5}, {8, 3}, {12, 3}, {13, 5.5}});
        painter.drawPolyline(QPolygonF{{4.5, 5.5}, {6, 17}, {14, 17}, {15.5, 5.5}});
        line(8.3, 8.6, 8.6, 14); line(11.7, 8.6, 11.4, 14);
        break;
    case int(DashboardGlyph::Remove):
        painter.drawEllipse(QRectF(2.8, 2.8, 14.4, 14.4));
        line(7.5, 7.5, 12.5, 12.5); line(12.5, 7.5, 7.5, 12.5);
        break;
    case int(DashboardGlyph::Restore): {
        QPainterPath path;
        path.moveTo(3, 9); path.lineTo(11, 9);
        path.cubicTo(18, 9, 18, 16.5, 11, 16.5);
        painter.drawPath(path);
        painter.drawPolyline(QPolygonF{{7, 5}, {3, 9}, {7, 13}});
        break;
    }
    case int(DashboardGlyph::Save):
        painter.drawPolygon(QPolygonF{{3, 3}, {14, 3}, {17, 6}, {17, 17}, {3, 17}});
        painter.drawPolyline(QPolygonF{{6, 3}, {6, 8}, {13, 8}, {13, 3}});
        painter.drawPolyline(QPolygonF{{6, 17}, {6, 11}, {14, 11}, {14, 17}});
        break;
    case int(DashboardGlyph::Filter):
        painter.drawPolygon(QPolygonF{{3, 4}, {17, 4}, {12, 10}, {12, 15}, {8, 17}, {8, 10}});
        break;
    case int(DashboardGlyph::Columns):
        painter.drawRoundedRect(QRectF(3, 4, 14, 12), 1.2, 1.2);
        line(8, 4, 8, 16); line(12, 4, 12, 16);
        break;
    case int(DashboardGlyph::Fit):
        line(3, 5, 3, 15); line(17, 5, 17, 15); line(5, 10, 15, 10);
        painter.drawPolyline(QPolygonF{{8, 7}, {5, 10}, {8, 13}});
        painter.drawPolyline(QPolygonF{{12, 7}, {15, 10}, {12, 13}});
        break;
    case int(DashboardGlyph::MoveUp):
    case int(DashboardGlyph::MoveDown): {
        const bool up = index == int(DashboardGlyph::MoveUp);
        line(10, 4, 10, 16);
        if (up) painter.drawPolyline(QPolygonF{{5, 9}, {10, 4}, {15, 9}});
        else painter.drawPolyline(QPolygonF{{5, 11}, {10, 16}, {15, 11}});
        break;
    }
    case 11: {
        QPolygonF teeth;
        for (int i = 0; i < 32; ++i) {
            const qreal angle = qreal(i) * 3.141592653589793 / 16.0;
            const qreal radius = i % 4 == 1 || i % 4 == 2 ? 8 : 6.4;
            teeth.append({10 + radius * std::cos(angle), 10 + radius * std::sin(angle)});
        }
        painter.drawPolygon(teeth);
        painter.drawEllipse(QRectF(7.3, 7.3, 5.4, 5.4));
        break;
    }
    case 20:
        painter.drawPolyline(QPolygonF{{2, 10}, {5.5, 10}, {8, 4}, {12, 16}, {14.5, 10}, {18, 10}});
        break;
    case 21:
        painter.drawEllipse(QRectF(2.8, 2.8, 14.4, 14.4));
        painter.drawPolyline(QPolygonF{{6.5, 10}, {9, 12.5}, {13.8, 7.5}});
        break;
    case 22:
        painter.drawEllipse(QRectF(2.8, 2.8, 14.4, 14.4));
        line(10, 6, 10, 10); line(10, 10, 13, 11.8);
        break;
    case 23:
        painter.drawPolygon(QPolygonF{{10, 2.5}, {17, 6.5}, {10, 10.5}, {3, 6.5}});
        for (qreal y : {10.0, 13.5}) painter.drawPolyline(QPolygonF{{3, y}, {10, y + 4}, {17, y}});
        break;
    case 24: {
        QPainterPath shield;
        shield.moveTo(10, 2.5);
        shield.lineTo(17, 5);
        shield.cubicTo(17, 11, 15, 15, 10, 17.5);
        shield.cubicTo(5, 15, 3, 11, 3, 5);
        shield.closeSubpath();
        painter.drawPath(shield);
        painter.drawPolyline(QPolygonF{{7, 9.5}, {9.2, 11.7}, {13, 7.9}});
        break;
    }
    case 25:
        for (int y : {5, 10, 15}) { line(3, y, 3.3, y); line(6, y, 17, y); }
        break;
    case 26:
        painter.drawEllipse(QRectF(7, 2.5, 6, 6));
        painter.drawArc(QRectF(3.7, 10.6, 12.6, 10), 0, 180 * 16);
        line(3.7, 15.6, 3.7, 17); line(3.7, 17, 16.3, 17); line(16.3, 17, 16.3, 15.6);
        break;
    case 27:
        painter.drawPolyline(QPolygonF{{8, 5}, {13, 10}, {8, 15}});
        break;
    case 28: {
        QPainterPath bell;
        bell.moveTo(3, 14); bell.lineTo(5, 11); bell.lineTo(5, 7);
        bell.cubicTo(5, 1.7, 15, 1.7, 15, 7);
        bell.lineTo(15, 11); bell.lineTo(17, 14); bell.closeSubpath();
        painter.drawPath(bell);
        painter.drawArc(QRectF(8, 14, 4, 4), 0, -180 * 16);
        break;
    }
    case 29:
        painter.drawArc(QRectF(3, 3, 14, 14), 20 * 16, 150 * 16);
        painter.drawArc(QRectF(3, 3, 14, 14), 200 * 16, 150 * 16);
        painter.drawPolyline(QPolygonF{{16.8, 2.8}, {16.8, 7.4}, {12.2, 7.4}});
        painter.drawPolyline(QPolygonF{{3.2, 17.2}, {3.2, 12.6}, {7.8, 12.6}});
        break;
    case 16:
    case 17: {
        const qreal edge = index == 16 ? 8 : 12;
        const qreal point = index == 16 ? 12 : 8;
        line(5, edge, 10, point);
        line(10, point, 15, edge);
        break;
    }
    case 18:
        painter.drawPolygon(QPolygonF{QPointF(10, 2.5), QPointF(18, 17), QPointF(2, 17)});
        line(10, 7, 10, 11); line(10, 14, 10, 14.2);
        break;
    case 19:
        painter.drawEllipse(QRectF(3, 3, 14, 14));
        line(10, 7, 10, 7.2); line(10, 10, 10, 14);
        break;
    case 13:
        painter.drawEllipse(QRectF(2.75, 2.75, 10.25, 10.25));
        line(11.5, 11.5, 17, 17);
        break;
    case 14:
    case 15:
        painter.drawRoundedRect(QRectF(2.5, 3.5, 15, 13), 2, 2);
        line(7, 4, 7, 16);
        if (index == 14) {
            line(14, 7.5, 11, 10); line(11, 10, 14, 12.5);
        } else {
            line(11, 7.5, 14, 10); line(14, 10, 11, 12.5);
        }
        break;
    case 12: {
        QPainterPath wrench;
        wrench.moveTo(9, 9);
        wrench.cubicTo(7, 5, 10, 2, 14, 2.7);
        wrench.lineTo(11.6, 5.4); wrench.lineTo(14.3, 8.1); wrench.lineTo(17, 5.5);
        wrench.cubicTo(18.4, 9, 15.5, 12.5, 11.5, 11.4);
        wrench.lineTo(5.4, 17.5);
        wrench.cubicTo(3.5, 19.2, 1, 16.5, 2.7, 14.9);
        wrench.closeSubpath();
        painter.drawPath(wrench);
        break;
    }
    default:
        painter.drawEllipse(QRectF(3.5, 3.5, 13, 13));
        painter.drawEllipse(QRectF(7.5, 7.5, 5, 5));
        line(10, 1.5, 10, 3.5); line(10, 16.5, 10, 18.5);
        line(1.5, 10, 3.5, 10); line(16.5, 10, 18.5, 10);
    }
}

class NavigationIconEngine final : public QIconEngine {
public:
    NavigationIconEngine(int index, QColor ink, const QWidget *widget = nullptr,
                         QPalette::ColorRole role = QPalette::ButtonText)
        : index_(index), ink_(std::move(ink)), widget_(widget), role_(role) {}

    QIconEngine *clone() const override { return new NavigationIconEngine(index_, ink_, widget_, role_); }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        const auto size = qMin(rect.width(), rect.height());
        painter->save();
        painter->translate(rect.x() + (rect.width() - size) / 2.0, rect.y() + (rect.height() - size) / 2.0);
        painter->scale(size / 20.0, size / 20.0);
        const auto color = widget_ ? widget_->palette().color(mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active, role_) : ink_;
        paintNavigationGlyph(*painter, index_, color);
        painter->restore();
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
        const QSize logicalSize = size / scale;
#else
        const QSize logicalSize = size;
#endif
        QPixmap image(logicalSize * scale);
        image.setDevicePixelRatio(scale);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        paint(&painter, QRect(QPoint{}, logicalSize), mode, state);
        return image;
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

private:
    int index_;
    QColor ink_;
    QPointer<const QWidget> widget_;
    QPalette::ColorRole role_;
};

QIcon navigationIcon(int index, const QColor &ink)
{
    return QIcon(new NavigationIconEngine(index, ink));
}
}

QIcon dashboardOutlineIcon(DashboardGlyph glyph, const QColor &color)
{
    return navigationIcon(int(glyph), color);
}

QIcon dashboardMenuIcon(DashboardGlyph glyph, const QWidget &menu)
{
    return QIcon(new NavigationIconEngine(int(glyph), {}, &menu, QPalette::WindowText));
}

QIcon dashboardFeatureIcon(QStyle::StandardPixmap symbol, const QWidget *widget)
{
    int index = 8;
    switch (symbol) {
    case QStyle::SP_ComputerIcon: index = 7; break;
    case QStyle::SP_DirIcon:
    case QStyle::SP_DirOpenIcon: index = 1; break;
    case QStyle::SP_FileDialogListView: index = 2; break;
    case QStyle::SP_DialogApplyButton: index = 21; break;
    case QStyle::SP_MessageBoxWarning: index = 18; break;
    case QStyle::SP_MessageBoxInformation: index = 19; break;
    default: break;
    }
    return QIcon(new NavigationIconEngine(index, {}, widget, QPalette::WindowText));
}

void setDashboardDisclosureIcon(QAbstractButton *button, bool expanded)
{
    button->setIconSize({17, 17});
    button->setIcon(QIcon(new NavigationIconEngine(expanded ? 17 : 16, {}, button)));
}

Dashboard::Dashboard(DashboardConnection connection, QSettings &preferences, QWidget *parent, QSettings *workspacePreferences)
    : QMainWindow(parent), connection_(std::move(connection)), preferences_(preferences),
      workspacePreferences_(workspacePreferences ? *workspacePreferences : preferences), client_(this), detailClient_(this)
{
    static const bool glyphsRegistered = [] {
        Q_INIT_RESOURCE(dashboard_glyphs);
        return true;
    }();
    Q_UNUSED(glyphsRegistered);
    vietnamese_ = preferences_.value("vietnamese", false).toBool();
    if (&workspacePreferences_ != &preferences_) workspacePreferences_.setValue("vietnamese", vietnamese_);
    appearance_ = DashboardAppearance::load(preferences_);
    light_ = appearance_.isLight();
    compact_ = preferences_.value("compact", false).toBool();
    fontSize_ = appearance_.interfaceSize;
    const auto automatic = preferences_.value("autoRefresh", true).toBool();
    setWindowTitle("CIRNET Dashboard");
    resize(1360, 840);
    setMinimumSize(760, 520);

    auto *root = new QWidget;
    root->setObjectName("canvas");
    auto *layout = new QHBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    setCentralWidget(root);
    auto *loading = new DashboardLoadingState(this);
    auto *loadingBar = new DashboardLoadingBar(root);
    connect(loading, &DashboardLoadingState::loadingChanged, loadingBar, &DashboardLoadingBar::setLoading);

    rail_ = new QFrame;
    rail_->setObjectName("rail");
    auto *railLayout = new QVBoxLayout(rail_);
    railLayout->setContentsMargins(12, 15, 12, 13);
    railLayout->setSpacing(16);
    auto *identity = new QHBoxLayout;
    brand_ = plainLabel("brand");
    brand_->setText("CIRNETLAB");
    collapse_ = new QPushButton;
    collapse_->setObjectName("collapse");
    collapse_->setFixedWidth(38);
    collapse_->setIconSize({20, 20});
    collapse_->setIcon(navigationIcon(14, QColor("#e1edff")));
    identity->addWidget(brand_, 1);
    identity->addWidget(collapse_);
    railLayout->addLayout(identity);
    navigation_ = new QListWidget;
    navigation_->setObjectName("navigation");
    navigation_->setItemDelegate(new NavigationGroups(navigation_));
    navigation_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navigation_->setWordWrap(true);
    navigation_->setResizeMode(QListView::Adjust);
    navigation_->setIconSize({20, 20});
    for (size_t index = 0; index < pages.size(); ++index)
        navigation_->addItem(new QListWidgetItem);
    if (!connection_.fixture) navigation_->item(3)->setHidden(true);
    railLayout->addWidget(navigation_, 1);
    layout->addWidget(rail_);

    auto *workspace = new QWidget;
    auto *main = new QVBoxLayout(workspace);
    main->setContentsMargins(22, 17, 22, 13);
    main->setSpacing(11);
    layout->addWidget(workspace, 1);
    auto *bar = new DashboardControlRow;
    heading_ = plainLabel("heading");
    heading_->setWordWrap(true);
    refresh_ = new QPushButton;
    refresh_->setObjectName("refresh");
    searchButton_ = new QPushButton;
    searchButton_->setObjectName("workspaceSearch");
    searchButton_->setIconSize({19, 19});
    notificationButton_ = new QPushButton;
    notificationButton_->setObjectName("workspaceNotifications");
    bar->addWidget(heading_, 1);
    bar->addWidget(searchButton_);
    bar->addWidget(notificationButton_);
    bar->addWidget(refresh_);
    main->addLayout(bar);
    search_ = new DashboardSearch(searchButton_, workspace);
    search_->activated = [this](const auto &route, const auto &id, const auto &highlight) { openSearchResult(route, id, highlight); };
    search_->dismissed = [this] { searchButton_->setFocus(); };
    connect(searchButton_, &QPushButton::clicked, search_, &DashboardSearch::open);
    connect(notificationButton_, &QPushButton::clicked, this, &Dashboard::openNotifications);
    connect(new QShortcut(QKeySequence("Ctrl+K"), this), &QShortcut::activated, search_, &DashboardSearch::open);
    source_ = plainLabel("source");
    source_->setWordWrap(true);
    source_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    main->addWidget(source_);
    status_ = plainLabel("availability");
    status_->setWordWrap(true);
    main->addWidget(status_);
    overviewToolbar_ = new QWidget;
    overviewToolbar_->setObjectName("overviewToolbar");
    auto *overviewControls = new QVBoxLayout(overviewToolbar_);
    overviewControls->setContentsMargins(0, 1, 0, 3);
    auto *overviewActions = new DashboardControlRow;
    overviewControls->addLayout(overviewActions);
    overviewRepository_ = new DashboardComboBox;
    overviewRepository_->setObjectName("overviewRepository");
    overviewActions->addWidget(overviewRepository_);
    overviewSource_ = plainLabel("overviewWorkingState");
    overviewActions->addWidget(overviewSource_);
    overviewHistory_ = new QPushButton;
    overviewHistory_->setObjectName("overviewHistory");
    overviewHistory_->setProperty("textAction", true);
    auto *history = new QMenu(overviewHistory_);
    for (const auto *route : {"CommittedEvidence", "ArchiveHub"}) {
        auto *entry = history->addAction(dashboardMenuIcon(QLatin1StringView(route) == QLatin1StringView("ArchiveHub")
            ? DashboardGlyph::Archive : DashboardGlyph::History, *history), QString{});
        entry->setObjectName(route);
        connect(entry, &QAction::triggered, this, [this, route] { openOverviewLink({route, {}, {}}); });
    }
    overviewHistory_->setMenu(history);
    overviewActions->addWidget(overviewHistory_);
    overviewActions->addStretch();
    overviewCoverage_ = new QToolButton;
    overviewCoverage_->setObjectName("overviewCoverage");
    overviewCoverage_->setCheckable(true);
    overviewCoverage_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    overviewActions->addWidget(overviewCoverage_);
    overviewUpdated_ = plainLabel("overviewUpdated");
    overviewUpdated_->setWordWrap(true);
    overviewControls->addWidget(overviewUpdated_);
    overviewDetails_ = plainLabel("overviewSourceDetails");
    overviewDetails_->setWordWrap(true);
    overviewDetails_->hide();
    overviewControls->addWidget(overviewDetails_);
    connect(overviewCoverage_, &QToolButton::toggled, this, [this](bool expanded) {
        overviewDetails_->setVisible(expanded);
        setDashboardDisclosureIcon(overviewCoverage_, expanded);
    });
    setDashboardDisclosureIcon(overviewCoverage_, false);
    main->addWidget(overviewToolbar_);
    overviewScopeTimer_.setSingleShot(true);
    overviewScopeTimer_.setInterval(300);
    connect(&overviewScopeTimer_, &QTimer::timeout, this, [this] {
        if (!showsCurrentDevelopment()) return;
        refresh(false, DashboardLoad::Background);
    });
    connect(overviewRepository_, &QComboBox::currentIndexChanged, this, [this] {
        syncOverviewScope();
        renderPage();
        refresh(false);
    });
    toast_ = new QFrame(workspace);
    toast_->setObjectName("workspaceToast");
    auto *toastLayout = new QGridLayout(toast_);
    toastLayout->setContentsMargins(15, 9, 9, 12);
    toastLayout->setHorizontalSpacing(8);
    toastLayout->setVerticalSpacing(3);
    toastTitle_ = plainLabel("workspaceToastTitle");
    toastMessage_ = plainLabel("workspaceToastMessage");
    toastMessage_->setWordWrap(true);
    toastClose_ = new QPushButton(QStringLiteral("×"));
    toastClose_->setObjectName("workspaceToastClose");
    toastClose_->setFlat(true);
    toastLayout->addWidget(toastTitle_, 0, 0);
    toastLayout->addWidget(toastClose_, 0, 1, Qt::AlignRight);
    toastLayout->addWidget(toastMessage_, 1, 0, 1, 2);
    toastLayout->setColumnStretch(0, 1);
    toast_->hide();
    connect(toastClose_, &QPushButton::clicked, this, [this] {
        noticeTimer_.stop();
        toast_->hide();
    });

    surface_ = new QStackedWidget;
    surface_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    dataPage_ = scrollingPage();
    settings_ = new DashboardSettings(connection_, light_, vietnamese_, fontSize_, automatic);
    settings_->setTablePreferences(preferences_);
    settings_->setAppearance(appearance_);
    target_ = {connection_.repository, connection_.revision, {}};
    updateSearchContext();
    recordsPage_ = makeRecordWorkspace();
    surface_->addWidget(dataPage_);
    surface_->addWidget(recordsPage_);
    surface_->addWidget(settings_);
    main->addWidget(surface_, 1);

    connect(navigation_, &QListWidget::currentRowChanged, this, &Dashboard::showPage);
    connect(collapse_, &QPushButton::clicked, this, [this] {
        compact_ = rail_->width() > 70;
        preferences_.setValue("compact", compact_);
        adaptLayout();
    });
    connect(refresh_, &QPushButton::clicked, this, [this] {
        if (pageKey() == "ArchivePlanning" && archiveTabs_) {
            reloadPlanningWorkspace(archiveTabs_->findChild<QWidget *>("planningRecovery"));
            return;
        }
        if (refreshingVisibleQuery()) stopRefresh();
        else refresh();
    });
    connect(new QShortcut(QKeySequence("Ctrl+B"), this), &QShortcut::activated, collapse_, &QPushButton::click);
    connect(new QShortcut(QKeySequence::Refresh, this), &QShortcut::activated, this, [this] {
        if (refresh_->isVisible() || (pageKey() == "Evidence" && workspaces_.contains("Evidence") && !visibleActivity()))
            refresh_->click();
        else if (pageKey() == "Rules") {
            if (auto *reload = surface_->currentWidget()->findChild<QPushButton *>("referenceRefresh"); reload && reload->isEnabled())
                reload->click();
        } else if (pageKey() == "Roadmap" || pageKey() == "ArchivePlanning") {
            if (auto *reload = surface_->currentWidget()->findChild<QPushButton *>("planReload"); reload && reload->isVisible())
                reload->click();
        }
        else if (pageKey() == "Overview" || pageKey() == "Evidence" || pageKey() == "Progress")
            refresh();
    });
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated, this, [this] {
        if (pageKey() == "Rules") {
            if (auto *workspace = workspaces_.value("Rules")) {
                static_cast<ReferenceLibrary *>(workspace)->openFind();
                return;
            }
        }
        if (filter_->isVisible()) {
            filter_->setFocus();
            filter_->selectAll();
            return;
        }
        for (const auto *name : {"activitySearch", "repositorySearch", "toolSearch", "verificationHistorySearch", "progressSearch", "planSearch", "referenceSearch"}) {
            for (auto *search : surface_->currentWidget()->findChildren<QLineEdit *>(name)) {
                if (!search->isVisible()) continue;
                search->setFocus();
                search->selectAll();
                return;
            }
        }
        search_->open();
    });
    settings_->connectionChangeAllowed = [this] { return !hasActiveVerification(); };
    connect(settings_, &DashboardSettings::connectionSaved, this, &Dashboard::applyConnection);
    connect(settings_, &DashboardSettings::preferencesChanged, this, &Dashboard::applyPreferences);
    const auto paintAppearance = [this](const DashboardAppearance &value) {
        appearance_ = value;
        light_ = value.isLight();
        fontSize_ = value.interfaceSize;
        applyAppearance();
    };
    connect(settings_, &DashboardSettings::appearanceApplied, this, [this, paintAppearance](const DashboardAppearance &value) {
        value.save(preferences_);
        preferences_.setValue("light", value.isLight());
        preferences_.setValue("fontSize", value.interfaceSize);
        preferences_.sync();
        if (value != appearance_) paintAppearance(value);
    });
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this, paintAppearance] {
        if (appearance_.mode == DashboardAppearance::Mode::System) paintAppearance(appearance_);
    });
#endif
    activityTimer_.setInterval(30000);
    connect(&activityTimer_, &QTimer::timeout, this, [this] {
        if (!isVisible() || isMinimized()) return;
        bool running = !activeRuns_.isEmpty();
        for (const auto &key : {QStringLiteral("Quality"), QStringLiteral("Benchmark")})
            if (auto *page = workspaces_.value(key)) running |= static_cast<VerificationWorkspace *>(page)->isRunning();
        const int interval = running ? 10000 : 30000;
        if (activityTimer_.interval() != interval) activityTimer_.setInterval(interval);
        auto *observed = showsCurrentDevelopment() ? overviewActivity_ : visibleActivity();
        if (!observed && running) observed = overviewActivity_;
        if (observed && (running || refreshTimer_.isActive()))
            observed->refreshIfStale(running ? 9 : 29);
    });
    activityTimer_.start();
    connect(&client_, &CoreClient::completed, this, &Dashboard::receivePage);
    connect(&detailClient_, &CoreClient::completed, this, &Dashboard::receiveDetail);
    refreshTimer_.setParent(this);
    refreshTimer_.setObjectName("workspaceBackgroundRefresh");
    refreshTimer_.setInterval(60000);
    connect(&refreshTimer_, &QTimer::timeout, this, [this] {
        if (refreshTimer_.isActive() && isVisible() && !isMinimized()) {
            refresh(false, DashboardLoad::Background);
            startBackgroundRefresh();
        }
    });
    if (automatic) refreshTimer_.start();
    backgroundTimer_.setParent(this);
    backgroundTimer_.setSingleShot(true);
    backgroundTimer_.setObjectName("workspacePreloadQueue");
    backgroundTimer_.setInterval(150);
    connect(&backgroundTimer_, &QTimer::timeout, this, &Dashboard::nextBackgroundRead);
    noticeTimer_.setSingleShot(true);
    connect(&noticeTimer_, &QTimer::timeout, toast_, &QWidget::hide);
    QTimer::singleShot(500, this, &Dashboard::startBackgroundRefresh);
    applyAppearance();
    if (!connection_.fixture) {
        workspaceFor("Repositories");
        const auto saved = repositories_->selection();
        if (!saved.path.isEmpty()) selectRepository(saved);
    }
    navigation_->setCurrentRow(0);
    adaptLayout();
}

QWidget *Dashboard::makeRecordWorkspace()
{
    auto *body = new QWidget;
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(11);
    auto *toolbar = new DashboardControlRow;
    toolbar->setObjectName("recordToolbar");
    filter_ = new QLineEdit;
    filter_->setObjectName("filter");
    filter_->setClearButtonEnabled(true);
    filter_->addAction(dashboardMenuIcon(DashboardGlyph::Search, *filter_), QLineEdit::LeadingPosition);
    stateFilter_ = new DashboardComboBox;
    stateFilter_->setObjectName("taskStateFilter");
    recordCount_ = plainLabel("meta");
    recordCount_->setWordWrap(false);
    recordCount_->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
    inspectorToggle_ = new QPushButton;
    inspectorToggle_->setObjectName("toggleInspector");
    toolbar->addWidget(filter_, 1);
    toolbar->addWidget(stateFilter_);
    documentSort_ = new DashboardComboBox;
    documentSort_->setObjectName("archiveDocumentSort");
    documentSort_->addItem(QString{}, "path");
    documentSort_->addItem(QString{}, "title");
    documentSort_->hide();
    toolbar->addWidget(documentSort_);
    toolbar->addStretch();
    archivePin_ = plainLabel("meta");
    archivePin_->hide();
    toolbar->addWidget(archivePin_);
    toolbar->addWidget(recordCount_);
    recordColumns_ = new QPushButton;
    recordColumns_->setObjectName("taskTableColumns");
    toolbar->addWidget(recordColumns_);
    toolbar->addWidget(inspectorToggle_);
    layout->addLayout(toolbar);
    taskStatus_ = new DashboardStatus("taskTableStatus");
    layout->addWidget(taskStatus_);

    recordsSplit_ = new DashboardSplitter(Qt::Horizontal);
    recordsSplit_->setChildrenCollapsible(false);
    layout->addWidget(recordsSplit_, 1);
    recordLists_ = new QStackedWidget;
    recordLists_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    table_ = new QTableView;
    recordModel_ = new DashboardRecordModel(table_);
    recordProxy_ = new QSortFilterProxyModel(table_);
    recordProxy_->setSortCaseSensitivity(Qt::CaseInsensitive);
    recordProxy_->setSourceModel(recordModel_);
    table_->setModel(recordProxy_);
    table_->setSortingEnabled(true);
    table_->setObjectName("records");
    taskStatus_->attachPlaceholder(table_->viewport());
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    enableDashboardTableRowHover(table_);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->setWordWrap(false);
    table_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(table_->fontMetrics().lineSpacing() * 2 + 12);
    table_->setItemDelegateForColumn(0, new HistoricalTaskRows(table_));
    table_->setAlternatingRowColors(true);
    if (preferences_.value("taskTableHeader").toByteArray().isEmpty()) {
        table_->hideColumn(2);
        table_->hideColumn(3);
    }
    installColumnMenu(table_, "taskTableHeader");
    connect(recordColumns_, &QPushButton::clicked, this, [this] {
        showColumnMenu(table_, "taskTableHeader", recordColumns_->mapToGlobal(QPoint(0, recordColumns_->height())));
    });
    documents_ = new QListWidget;
    documents_->setObjectName("documents");
    documents_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    documents_->setUniformItemSizes(true);
    recordLists_->addWidget(table_);
    recordLists_->addWidget(documents_);
    recordsSplit_->addWidget(recordLists_);

    inspector_ = new QFrame;
    inspector_->setObjectName("panel");
    inspector_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    auto *panel = new QVBoxLayout(inspector_);
    panel->setContentsMargins(13, 13, 13, 12);
    panel->setSpacing(6);
    recordHeading_ = plainLabel("panelTitle");
    recordHeading_->setWordWrap(true);
    recordMeta_ = plainLabel("meta");
    recordMeta_->setWordWrap(true);
    recordMeta_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    panel->addWidget(recordHeading_);
    panel->addWidget(recordMeta_);
    detail_ = new DocumentBrowser;
    detail_->setObjectName("detail");
    panel->addWidget(detail_, 1);

    auto *actions = new DashboardControlRow;
    actions->addStretch(1);
    related_ = new QPushButton;
    related_->setObjectName("related");
    taskOperations_ = new QPushButton;
    taskOperations_->setObjectName("taskOperations");

    actions->addWidget(related_);
    actions->addWidget(taskOperations_);
    panel->addLayout(actions);
    recordsSplit_->addWidget(inspector_);
    recordsSplit_->setStretchFactor(0, 6);
    recordsSplit_->setStretchFactor(1, 5);
    recordsSplit_->setSizes({610, 500});

    taskFilterTimer_.setSingleShot(true);
    taskFilterTimer_.setInterval(100);
    connect(&taskFilterTimer_, &QTimer::timeout, this, &Dashboard::filterTasksInBackground);
    connect(filter_, &QLineEdit::textChanged, this, &Dashboard::queueRecordFilter);
    connect(stateFilter_, &QComboBox::currentIndexChanged, this, &Dashboard::fillRecords);
    connect(documentSort_, &QComboBox::currentIndexChanged, this, &Dashboard::fillRecords);
    connect(table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
        [this](const QModelIndex &index) { selectRecord(recordProxy_->mapToSource(index).row()); });
    connect(table_, &QTableView::doubleClicked, this, [this] { openRecord(); });
    auto *openTask = new QShortcut(QKeySequence(Qt::Key_Return), table_);
    openTask->setContext(Qt::WidgetShortcut);
    connect(openTask, &QShortcut::activated, this, [this] { openRecord(); });
    connect(documents_, &QListWidget::currentRowChanged, this, &Dashboard::selectRecord);
    connect(documents_, &QListWidget::itemActivated, this, [this] { openRecord(); });
    connect(related_, &QPushButton::clicked, this, [this] { openRecord(); });
    connect(taskOperations_, &QPushButton::clicked, this, [this] { previewTaskOperation("TaskVerification"); });
    connect(inspectorToggle_, &QPushButton::clicked, this, [this] {
        inspectorHidden_ = !inspectorHidden_;
        inspector_->setVisible(!inspectorHidden_);
        updateChrome();
    });
    return body;
}

QString Dashboard::label(const char *english, const char *vietnamese) const
{
    return QString::fromUtf8(vietnamese_ ? vietnamese : english);
}

QString Dashboard::pageKey() const
{
    const auto index = navigation_->currentRow();
    const auto key = index < 0 ? QStringLiteral("Overview") : QString::fromLatin1(pages.at(index).query);
    if (key == "Archive" && !connection_.fixture && hasConnection()) {
        const int tab = archiveTabs_ ? archiveTabs_->currentIndex() : ArchivedRecords;
        if (tab == HistoricalTasks) return "Tasks";
        if (tab == ImportedDocuments) return "Archive";
        return "ArchivePlanning";
    }
    return key;
}

bool Dashboard::usesRecords() const
{
    const auto key = pageKey();
    return key == "Tasks" || key == "Archive";
}

bool Dashboard::hasConnection() const
{
    return !connection_.repository.isEmpty() && !connection_.revision.isEmpty()
        && !connection_.engine.isEmpty() && !connection_.shell.isEmpty();
}

void Dashboard::showPage(int index)
{
    if (index < 0)
        return;
    if (archiveTabs_ && (previousPage_ == "Archive" || previousPage_ == "Tasks")) {
        auto &location = archiveReaders_[previousPage_];
        location.scroll = detail_->verticalScrollBar()->value();
        location.listScroll = previousPage_ == "Tasks" ? table_->verticalScrollBar()->value() : documents_->verticalScrollBar()->value();
    }
    if (!previousPage_.isEmpty()) {
        pageFilters_[previousPage_] = filter_->text();
        pageSelections_[previousPage_] = selectedId_;
        pageStates_[previousPage_] = stateFilter_->currentData().toString();
        if (previousPage_ == "Tasks" || previousPage_ == "Archive") {
            const auto prefix = "workspace/recordFilters/" + previousPage_;
            workspacePreferences_.setValue(prefix + "/text", pageFilters_.value(previousPage_));
            workspacePreferences_.setValue(prefix + "/state", pageStates_.value(previousPage_));
        }
    }
    if (previousPage_ == "Continuity" && pageKey() != previousPage_)
        expireCheckpointInspections(workspaces_.value("Continuity"));
    previousPage_ = pageKey();
    if (!showsCurrentDevelopment()) {
        overviewDiscoveryQueue_.clear();
        cancelOverviewDiscovery();
    }
    demoteSnapshotRefresh();
    detailClient_.cancel();
    checkpointDetailPending_ = false;
    inspectorHidden_ = false;
    inspector_->show();
    selectedId_ = pageSelections_.value(previousPage_);
    inspectedId_.clear();
    {
        const QSignalBlocker filterSignals(filter_);
        const QSignalBlocker stateSignals(stateFilter_);
        const auto prefix = "workspace/recordFilters/" + previousPage_;
        filter_->setText(pageFilters_.value(previousPage_, workspacePreferences_.value(prefix + "/text").toString()));
        stateFilter_->clear();
        stateFilter_->addItem({}, pageStates_.value(previousPage_, workspacePreferences_.value(prefix + "/state").toString()));
    }
    renderPage();
    refresh(false);
}

void Dashboard::navigate(const QString &query)
{
    if (!connection_.fixture && hasConnection() && (query == "Tasks" || query == "ArchiveHub" || query == "Archive")) {
        int index = 0;
        while (QByteArrayView(pages.at(index).query) != "Archive") ++index;
        workspaceFor("ArchivePlanning");
        const int tab = query == "Tasks" ? HistoricalTasks : query == "Archive" ? ImportedDocuments : ArchivedRecords;
        if (archiveTabs_) archiveTabs_->setCurrentIndex(tab);
        navigation_->setCurrentRow(index);
        return;
    }
    for (int index = 0; index < static_cast<int>(pages.size()); ++index) {
        if (query == QLatin1String(pages.at(index).query)) {
            navigation_->setCurrentRow(index);
            return;
        }
    }
}

void Dashboard::updateSearchContext()
{
    if (!search_) return;
    auto target = connection_;
    target.repository = target_.path;
    target.revision = target_.revision;
    search_->setContext(connection_, target);
}

void Dashboard::openSearchResult(const QString &route, const QString &id, const QString &highlight)
{
    if (route == "Rules" && !connection_.fixture && hasConnection()) {
        navigate(route);
        if (auto *workspace = workspaceFor(route)) static_cast<ReferenceLibrary *>(workspace)->focusDocument(id, highlight);
        return;
    }
    if (route == "Tasks" || route == "Archive") {
        pendingRecordRoute_ = id.isEmpty() ? QString{} : route;
        pendingRecordId_ = id;
        pendingHighlight_ = highlight;
        if (pageKey() == route) {
            if (usesRecords()) readRecords();
            return;
        }
    }
    navigate(route);
    if (route == "Evidence" && reports_) {
        reports_->setReturnToDashboard(false);
        if (auto *tabs = qobject_cast<QTabWidget *>(workspaces_.value(route)))
            tabs->setCurrentWidget(reports_);
        if (!id.isEmpty()) reports_->focusRun(id);
    } else if (route == "Roadmap" && !id.isEmpty()) {
        if (auto *workspace = workspaces_.value(route)) {
            auto *planning = workspace->findChild<QWidget *>("planningWorkspace");
            if (planning) focusPlanningRecord(planning, id);
        }
    }
}

bool Dashboard::queueNotification(const QString &message, const QString &route, const QString &detail)
{
    if (message.isEmpty()) return false;
    if (!detail.isEmpty() && route == "Evidence") {
        for (const auto &notice : std::as_const(notifications_))
            if (notice.route == route && notice.detail == detail) return false;
    } else if (!notifications_.isEmpty() && notifications_.constFirst().message == message
               && notifications_.constFirst().route == route && notifications_.constFirst().detail == detail) {
        return false;
    }
    notifications_.prepend({message, route, detail, QDateTime::currentDateTime().toString("HH:mm")});
    if (notifications_.size() > 40) notifications_.removeLast();
    unreadNotifications_ = qMin(40, unreadNotifications_ + 1);
    notificationButton_->setText(QString::number(unreadNotifications_) + "  •");
    return true;
}

void Dashboard::observeRuns(const QJsonObject &observation)
{
    auto observed = observation.value("runs").toArray();
    for (const auto &completed : observation.value("recentCompletions").toArray()) observed.append(completed);
    for (const auto &item : observed) {
        const auto run = item.toObject();
        const auto id = run.value("runId").toString();
        const auto state = run.value("state").toString();
        if (id.isEmpty()) continue;
        if (state == "Running" || state == "Cancelling") {
            if (activeRuns_.size() < 128) activeRuns_.insert(id, run.value("checkId").toString());
        } else if (activeRuns_.contains(id)) {
            const auto workload = activeRuns_.take(id);
            const auto status = run.value("status").toString();
            const auto kind = status == "PASS" ? NoticeKind::Success : status == "FAIL" ? NoticeKind::Error
                : status == "BLOCKED" || state == "Interrupted" ? NoticeKind::Warning : NoticeKind::Information;
            showNotice(workload + "  ·  " + (state == "Interrupted"
                ? label("Interrupted", "Gián đoạn") : status), kind, "Evidence", id);
        }
    }
}

void Dashboard::openNotifications()
{
    QMenu menu(this);
    menu.setObjectName("workspaceNotificationMenu");
    unreadNotifications_ = 0;
    notificationButton_->setText(label("Notices", "Thông báo"));
    if (notifications_.isEmpty()) {
        menu.addAction(dashboardMenuIcon(DashboardGlyph::Information, menu), label("No new workspace notifications", "Chưa có thông báo trong không gian làm việc"))->setEnabled(false);
    } else {
        for (const auto &notice : std::as_const(notifications_)) {
            auto *entry = menu.addAction(dashboardMenuIcon(DashboardGlyph::Bell, menu), notice.time + "  ·  " + notice.message.simplified().left(110).replace('&', "&&"));
            entry->setToolTip(notice.message);
            connect(entry, &QAction::triggered, this, [this, notice] { openSearchResult(notice.route, notice.detail); });
        }
        menu.addSeparator();
        connect(menu.addAction(dashboardMenuIcon(DashboardGlyph::Trash, menu), label("Clear notifications", "Xóa thông báo")), &QAction::triggered,
                this, [this] { notifications_.clear(); });
    }
    menu.exec(notificationButton_->mapToGlobal(QPoint(0, notificationButton_->height())));
}

void Dashboard::installColumnMenu(QTableView *table, const QString &preference)
{
    auto *header = table->horizontalHeader();
    header->setSectionsMovable(true);
    const auto saved = preferences_.value(preference).toByteArray();
    if (!saved.isEmpty() && header->restoreState(saved)) table->showColumn(0);
    if (auto *columns = table->findChild<DashboardColumns *>())
        columns->useHostMenu();
    else
        new DashboardColumns(table, preferences_, preference + "Widths", {265, 135, 100, 190}, false);
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    const auto save = [this, header, preference] { preferences_.setValue(preference, header->saveState()); };
    connect(header, &QHeaderView::sectionMoved, this, save);
    connect(header, &QHeaderView::sortIndicatorChanged, this, save);
    connect(header, &QHeaderView::customContextMenuRequested, table, [this, table, header, preference](const auto &at) {
        showColumnMenu(table, preference, header->mapToGlobal(at));
    });
    auto *columns = new QShortcut(QKeySequence("Alt+C"), table);
    columns->setContext(Qt::WidgetWithChildrenShortcut);
    connect(columns, &QShortcut::activated, table, [this, table, header, preference] {
        showColumnMenu(table, preference, header->mapToGlobal(QPoint(0, header->height())));
    });
    table->setToolTip(label("Use Alt+C or right-click the header to choose columns.",
                            "Dùng Alt+C hoặc nhấp phải lên tiêu đề để chọn cột."));
}

void Dashboard::showColumnMenu(QTableView *table, const QString &preference, const QPoint &at)
{
    QMenu menu(this);
    menu.setObjectName("workspaceColumnMenu");
    auto *model = table->model();
    for (int index = 0; index < model->columnCount(); ++index) {
        auto *entry = menu.addAction(model->headerData(index, Qt::Horizontal).toString().replace('&', "&&"));
        entry->setCheckable(true);
        entry->setChecked(!table->isColumnHidden(index));
        entry->setEnabled(index != 0);
        connect(entry, &QAction::toggled, table, [this, table, index, preference](bool visible) {
            if (!visible && table->currentIndex().column() == index)
                table->setCurrentIndex(table->model()->index(table->currentIndex().row(), 0));
            table->setColumnHidden(index, !visible);
            preferences_.setValue(preference, table->horizontalHeader()->saveState());
        });
    }
    menu.addSeparator();
    if (auto *columns = table->findChild<DashboardColumns *>())
        columns->addSizingActions(menu);
    menu.exec(at);
}

bool Dashboard::hasActiveVerification() const
{
    for (const auto &key : {QStringLiteral("Quality"), QStringLiteral("Benchmark")})
        if (auto *page = workspaces_.value(key); page && static_cast<VerificationWorkspace *>(page)->isRunning()) return true;
    return false;
}

void Dashboard::setStorageConfigurationHandler(const QString &script, std::function<bool(const QStringList &)> handler)
{
    settings_->storageScript = script;
    settings_->storageConfigurationHandler = std::move(handler);
}

void Dashboard::showSettingsWarning(const QString &message)
{
    if (!message.isEmpty()) showNotice(message, NoticeKind::Warning);
}

void Dashboard::applyConnection(const DashboardConnection &connection)
{
    client_.cancel();
    detailClient_.cancel();
    if (backgroundHistory_) {
        backgroundHistory_->cancel();
        backgroundHistory_->deleteLater();
        backgroundHistory_.clear();
    }
    activeQuery_.clear();
    requests_.clear();
    foregroundRequests_.clear();
    responses_.clear();
    observations_.clear();
    queryErrors_.clear();
    activeRuns_.clear();
    checkpointDetailPending_ = false;
    ++workspaceGeneration_;
    backgroundTimer_.stop();
    backgroundReads_.clear();
    backgroundReadPending_ = false;
    discoveryCache_.clear();
    discoveryPending_.clear();
    overviewDiscoveryQueue_.clear();
    overviewDiscoveryKey_.clear();
    overviewDiscovery_.clear();
    overviewRefreshStarted_ = {};
    if (archiveTabs_ && archiveTabs_->isAncestorOf(recordsPage_)) surface_->addWidget(recordsPage_);
    archiveTabs_ = nullptr;
    archiveReaders_.clear();
    for (auto *page : std::as_const(workspaces_)) {
        surface_->removeWidget(page);
        delete page;
    }
    workspaces_.clear();
    snapshotPages_.clear();
    renderedSnapshots_.clear();
    renderedSnapshotLanguage_.clear();
    repositories_ = nullptr;
    tools_ = nullptr;
    activity_ = reports_ = overviewActivity_ = nullptr;
    overviewPage_ = nullptr;
    renderedOverview_.reset();
    const QSignalBlocker scopeSignals(overviewRepository_);
    overviewRepository_->clear();
    connection_ = connection;
    target_ = {connection.repository, connection.revision, {}};
    updateSearchContext();
    if (!connection_.fixture) {
        workspacePreferences_.setValue("repository", connection_.repository);
        workspacePreferences_.setValue("revision", connection_.revision);
        workspacePreferences_.setValue("engine", connection_.engine);
        workspacePreferences_.setValue("pwsh", connection_.shell);
        workspacePreferences_.setValue("profile", connection_.profile);
        workspacePreferences_.sync();
        workspaceFor("Repositories");
        const auto saved = repositories_->selection();
        if (!saved.path.isEmpty()) selectRepository(saved);
    }
    renderPage();
    refresh(false);
    startBackgroundRefresh();
}

void Dashboard::applyPreferences(bool vietnamese, bool automatic)
{
    const bool languageChanged = vietnamese_ != vietnamese;
    vietnamese_ = vietnamese;
    preferences_.setValue("vietnamese", vietnamese_);
    if (&workspacePreferences_ != &preferences_) workspacePreferences_.setValue("vietnamese", vietnamese_);
    preferences_.setValue("autoRefresh", automatic);
    preferences_.sync();
    if (automatic && !refreshTimer_.isActive()) {
        refreshTimer_.start();
        startBackgroundRefresh();
    } else if (!automatic) {
        refreshTimer_.stop();
        backgroundTimer_.stop();
        backgroundReads_.clear();
        if (backgroundHistory_) {
            backgroundHistory_->cancel();
            backgroundHistory_->deleteLater();
            backgroundHistory_.clear();
            backgroundReadPending_ = false;
        }
        requests_.removeIf([this](const auto &query) { return !foregroundRequests_.contains(query); });
        if (!activeQuery_.isEmpty() && !foregroundRequests_.contains(activeQuery_)) {
            client_.cancel();
            activeQuery_.clear();
        }
        requestNext();
    }
    if (!languageChanged) return;
    if (repositories_) repositories_->retranslate(vietnamese_);
    if (tools_) tools_->retranslate(vietnamese_);
    if (overviewActivity_) overviewActivity_->retranslate(vietnamese_);
    if (activity_) activity_->retranslate(vietnamese_);
    if (reports_) reports_->retranslate(vietnamese_);
    if (showsCurrentDevelopment()) syncOverviewScope();
    if (auto *tabs = qobject_cast<QTabWidget *>(workspaces_.value("Evidence"))) {
        tabs->setTabText(0, label("Run reports", "Báo cáo lượt chạy"));
        tabs->setTabText(1, label("Quality evidence", "Bằng chứng chất lượng"));
        tabs->setTabText(2, label("Run monitoring", "Theo dõi lượt chạy"));
    }
    if (auto *progress = workspaces_.value("Progress"))
        retranslateProgressView(progress, vietnamese_);
    for (const auto &key : {QStringLiteral("Quality"), QStringLiteral("Benchmark")})
        if (auto *page = workspaces_.value(key)) static_cast<VerificationWorkspace *>(page)->retranslate(vietnamese_);
    if (auto *planning = workspaces_.value("Roadmap")) retranslatePlanningWorkspace(planning, vietnamese_);
    if (archiveTabs_) {
        retranslatePlanningWorkspace(archiveTabs_, vietnamese_);
        retranslateArchiveTabs();
    }
    settings_->retranslate(vietnamese_);
    adaptLayout();
    renderPage();
}

QString Dashboard::visibleQuery() const
{
    const auto key = pageKey();
    if (showsCurrentDevelopment()) return "WorkingPlans";
    if (activity_ && visibleActivity() == activity_) return "WorkingPlans";
    if (visibleActivity() || key == "Settings" || key == "Progress" || key == "Repositories"
        || key == "Tools" || key == "ArchivePlanning" || (key == "Roadmap" && !connection_.fixture) || key == "Quality" || key == "Benchmark") return {};
    return key;
}

QStringList Dashboard::visibleQueryGroup() const
{
    const auto query = visibleQuery();
    if (query.isEmpty()) return {};
    if (query == "WorkingPlans" && showsCurrentDevelopment()) {
        QStringList group{query};
        const auto repository = overviewRepository_->currentData().toString();
        if (repository.isEmpty() || QDir::cleanPath(repository) == QDir::cleanPath(connection_.repository))
            group.append("Continuity");
        // A committed quality report needs an explicit quality profile; share the report cache with Reports & Evidence.
        if (!connection_.profile.isEmpty()) group.append("Evidence");
        return group;
    }
    if (query == "Evidence" && !connection_.fixture) return {query, "WorkingPlans"};
    return {query};
}

bool Dashboard::refreshingVisibleQuery() const
{
    for (const auto &query : visibleQueryGroup())
        if (foregroundRequests_.contains(query)) return true;
    return false;
}

void Dashboard::demoteSnapshotRefresh()
{
    foregroundRequests_.clear();
    client_.setLoading(DashboardLoad::Background);
}

void Dashboard::enqueueQuery(const QString &query, bool force, DashboardLoad loading)
{
    if (query.isEmpty() || !hasConnection() || (query == "Continuity" && checkpointDetailPending_)) return;
    const bool foreground = loading == DashboardLoad::Foreground;
    if (activeQuery_ == query) {
        if (foreground && (force || !responses_.contains(query))) {
            foregroundRequests_.insert(query);
            client_.setLoading(loading);
        }
        return;
    }
    // These sections are derived from the pinned commit and connection only.
    if (!force && !connection_.fixture && responses_.contains(query) && !queryErrors_.contains(query)
        && (query == "Tasks" || query == "Roadmap" || query == "Rules" || query == "Archive")) return;
    if (!force && QDateTime::currentMSecsSinceEpoch() - observations_.value(query) < 60000) return;
    if (foreground) {
        foregroundRequests_.insert(query);
        requests_.removeAll(query);
        requests_.prepend(query);
    } else if (!requests_.contains(query)) {
        requests_.append(query);
    }
}

void Dashboard::refresh(bool force, DashboardLoad loading)
{
    if (showsCurrentDevelopment()) {
        overviewRefreshStarted_ = QDateTime::currentDateTimeUtc();
        syncOverviewScope();
        refreshOverviewCapabilities(force);
    }
    if (auto *view = showsCurrentDevelopment() ? overviewActivity_ : visibleActivity())
        refreshActivity(view, force, loading);
    if (pageKey() == "Progress")
        if (auto *page = workspaces_.value("Progress")) refreshProgressView(page, loading, force);
    auto queries = visibleQueryGroup();
    if (!queries.isEmpty()) {
        const auto query = queries.takeFirst();
        for (const auto &support : queries)
            enqueueQuery(support, force, force ? loading : DashboardLoad::Background);
        enqueueQuery(query, force, loading);
    }
    requestNext();
    if (showsCurrentDevelopment()) renderPage();
}

void Dashboard::stopRefresh()
{
    if (!refreshingVisibleQuery()) return;
    if (showsCurrentDevelopment()) {
        overviewDiscoveryQueue_.clear();
        cancelOverviewDiscovery(true);
    }
    for (const auto &query : visibleQueryGroup()) {
        if (!foregroundRequests_.remove(query)) continue;
        requests_.removeAll(query);
        if (activeQuery_ == query) {
            client_.cancel();
            activeQuery_.clear();
        }
    }
    requestNext();
    if (showsCurrentDevelopment()) renderPage();
}

void Dashboard::requestNext()
{
    if (!activeQuery_.isEmpty()) {
        if (requests_.isEmpty() || !foregroundRequests_.contains(requests_.first())
            || foregroundRequests_.contains(activeQuery_)) {
            updateChrome();
            updateTaskLoading();
            return;
        }
        // An obsolete speculative read must not block an interactive read.
        client_.cancel();
        activeQuery_.clear();
    }
    if (requests_.isEmpty()) {
        updateChrome();
        updateTaskLoading();
        return;
    }
    activeQuery_ = requests_.takeFirst();
    const auto loading = foregroundRequests_.contains(activeQuery_) ? DashboardLoad::Foreground : DashboardLoad::Background;
    updateChrome();
    updateTaskLoading();
    client_.request(connection_, activeQuery_, {}, loading,
                    !connection_.fixture && activeQuery_ == "Evidence");
}

void Dashboard::receivePage(const QJsonObject &response, const QString &error)
{
    const auto query = std::exchange(activeQuery_, QString{});
    if (query.isEmpty()) return;
    const bool foreground = foregroundRequests_.remove(query);
    const auto previous = responses_.value(query);
    const bool support = showsCurrentDevelopment() && (query == "Continuity" || query == "Evidence");
    const auto beforeFailure = queryErrors_.value(query);
    observations_.insert(query, QDateTime::currentMSecsSinceEpoch());
    const auto &observation = response;
    if (error.isEmpty()) {
        queryErrors_.remove(query);
        responses_.insert(query, observation);
    } else {
        queryErrors_.insert(query, error);
        if (foreground && query == visibleQuery() && error != beforeFailure) showNotice(error, NoticeKind::Warning);
    }
    const bool changed = error.isEmpty() && (previous.isEmpty() || previous.value("sections") != observation.value("sections"));
    if (changed) search_->observeCatalog(query, observation);
    if (query == "WorkingPlans" && (changed || beforeFailure != error)) {
        QJsonObject plans;
        if (error.isEmpty())
            for (const auto &item : observation.value("sections").toArray())
                if (item.toObject().value("id") == "Working plans") { plans = item.toObject(); break; }
        search_->observePlans(plans);
        const auto basis = plans.value("data").toObject().value("basis").toString();
        if (!basis.isEmpty()) {
            if (auto *roadmap = workspaces_.value("Roadmap"))
                reloadPlanningWorkspace(roadmap->findChild<QWidget *>("planningWorkspace"), basis);
            synchronizeProgressView(workspaces_.value("Progress"), basis);
        }
    }
    if ((query == "WorkingPlans" && pageKey() == "Evidence" && !visibleActivity() && (changed || beforeFailure != error))
        || (showsCurrentDevelopment() && query == visibleQuery()) || support
        || (query == visibleQuery() && (changed || beforeFailure != error)))
        renderPage();
    requestNext();
}

void Dashboard::startBackgroundRefresh()
{
    if (!refreshTimer_.isActive() || !isVisible() || isMinimized() || !hasConnection() || connection_.fixture ||
        backgroundReadPending_ || !backgroundReads_.isEmpty()) return;
    backgroundReads_ = {"History", "Quality", "Benchmark", "Reports", "Progress", "Planning", "Continuity"};
    backgroundTimer_.start();
}

void Dashboard::cacheCapabilities(const QString &key, const QJsonObject &reply, const QString &error)
{
    discoveryPending_.remove(key);
    if (key.isEmpty() || (reply.isEmpty() && error.isEmpty())) return;
    if (!discoveryCache_.contains(key) && discoveryCache_.size() >= 128) {
        auto oldest = std::min_element(discoveryCache_.begin(), discoveryCache_.end(), [](const auto &left, const auto &right) {
            return left.attemptedAt < right.attemptedAt;
        });
        discoveryCache_.erase(oldest);
    }
    auto &entry = discoveryCache_[key];
    entry.attemptedAt = QDateTime::currentMSecsSinceEpoch();
    if (reply.value("status") == "PASS" && error.isEmpty()) {
        entry.reply = reply;
        entry.observedAt = entry.attemptedAt;
        entry.error.clear();
    } else {
        entry.error = error.isEmpty() ? reply.value("reason").toString(reply.value("status").toString()) : error;
    }
    if (showsCurrentDevelopment()) renderPage();
}

void Dashboard::nextBackgroundRead()
{
    if (!refreshTimer_.isActive() || !isVisible() || isMinimized()) {
        backgroundReads_.clear();
        return;
    }
    if (backgroundReads_.isEmpty() || backgroundReadPending_) return;
    if ((activeQuery_ == "WorkingPlans" && !responses_.contains(activeQuery_))
        || (overviewActivity_ && overviewActivity_->loadingObservation() && showsCurrentDevelopment())) {
        backgroundTimer_.start();
        return;
    }
    // Reads share a single background lane, separate from explicit verification operations.
    const auto next = backgroundReads_.takeFirst();
    if (next == "History") {
        auto *testing = static_cast<VerificationWorkspace *>(workspaceFor("Quality"));
        auto *benchmark = static_cast<VerificationWorkspace *>(workspaceFor("Benchmark"));
        auto selectedScope = connection_;
        selectedScope.repository = target_.path;
        selectedScope.revision = target_.revision;
        backgroundReadPending_ = true;
        const auto generation = workspaceGeneration_;
        const auto repository = QDir::cleanPath(QDir::fromNativeSeparators(selectedScope.repository));
        const auto testHistory = testing->historyGeneration();
        const auto benchmarkHistory = benchmark->historyGeneration();
        backgroundHistory_ = requestVerification(this, connection_, selectedScope, vietnamese_, "History", {},
            [this, testing, benchmark, repository, revision = selectedScope.revision, generation, testHistory, benchmarkHistory]
            (const auto &reply, const auto &) {
                if (generation != workspaceGeneration_) return;
                backgroundHistory_.clear();
                backgroundReadPending_ = false;
                if (refreshTimer_.isActive() && revision == target_.revision && reply.value("status") == "PASS") {
                    const auto runs = reply.value("result").toObject().value("runs").toArray();
                    testing->applyCachedHistory(repository, testHistory, runs);
                    benchmark->applyCachedHistory(repository, benchmarkHistory, runs);
                }
                if (refreshTimer_.isActive() && !backgroundReads_.isEmpty()) backgroundTimer_.start();
            }, DashboardLoad::Background);
        return;
    }
    if (next == "Quality" || next == "Benchmark") {
        auto *workspace = static_cast<VerificationWorkspace *>(workspaceFor(next));
        if (workspace->resolvingDiscoveryCompiler()) {
            backgroundReads_.prepend(next);
            backgroundTimer_.start();
            return;
        }
        const auto key = workspace->discoveryKey();
        const auto cached = discoveryCache_.value(key);
        if (!key.isEmpty() && QDateTime::currentMSecsSinceEpoch() - cached.attemptedAt < 60000) {
            workspace->applyCachedCapabilities(key, cached.reply, cached.error);
        } else if (!discoveryPending_.contains(key)) {
            backgroundReadPending_ = true;
            const auto generation = workspaceGeneration_;
            if (workspace->preloadCapabilities([this, workspace, key, generation](const auto &reply, const auto &error) {
                    if (generation != workspaceGeneration_) return;
                    backgroundReadPending_ = false;
                    cacheCapabilities(key, reply, error);
                    if (refreshTimer_.isActive() && (!reply.isEmpty() || !error.isEmpty()))
                        workspace->applyCachedCapabilities(key, reply, error);
                    nextOverviewDiscovery();
                    if (refreshTimer_.isActive() && !backgroundReads_.isEmpty()) backgroundTimer_.start();
                })) {
                discoveryPending_.insert(key);
                if (showsCurrentDevelopment()) renderPage();
                return;
            }
            backgroundReadPending_ = false;
        }
    } else if (next == "Reports") {
        workspaceFor("Evidence");
        refreshActivity(reports_, false, DashboardLoad::Background);
    } else if (next == "Progress") {
        if (auto *page = workspaces_.value("Progress")) refreshProgressView(page, DashboardLoad::Background);
        else workspaceFor("Progress");
    } else if (next == "Planning") {
        workspaceFor("Roadmap");
    } else {
        enqueueQuery("Continuity");
        requestNext();
    }
    if (!backgroundReads_.isEmpty()) backgroundTimer_.start();
}

bool Dashboard::showsCurrentDevelopment() const
{
    return pageKey() == "Overview" && overviewPage_;
}

void Dashboard::syncOverviewScope()
{
    if (!overviewActivity_) return;
    auto bindings = repositories_ ? repositories_->registeredRepositories() : QList<WorkspaceRepository>{};
    const auto samePath = [](const WorkspaceRepository &binding, const QString &path) {
#ifdef Q_OS_WIN
        return QDir::cleanPath(binding.path).compare(QDir::cleanPath(path), Qt::CaseInsensitive) == 0;
#else
        return QDir::cleanPath(binding.path) == QDir::cleanPath(path);
#endif
    };
    const auto selectedBinding = std::find_if(bindings.cbegin(), bindings.cend(), [&](const auto &binding) {
        return samePath(binding, target_.path);
    });
    if (selectedBinding == bindings.cend() && !target_.path.isEmpty() && !samePath(target_, connection_.repository)) {
        auto manual = target_;
        manual.inDiscoveryRoot = false;
        bindings.append(manual);
    }
    if (std::none_of(bindings.cbegin(), bindings.cend(), [&](const auto &binding) {
            return samePath(binding, connection_.repository);
        })) bindings.append({connection_.repository, connection_.revision, {}});
    const auto prior = overviewRepository_->currentData().toString();
    const auto displayName = [&](const WorkspaceRepository &binding) {
        return QFileInfo(binding.path).fileName()
            + (binding.inDiscoveryRoot ? QString{} : label(" · Outside root", " · Ngoài thư mục dò"));
    };
    {
        const QSignalBlocker scopeSignals(overviewRepository_);
        const auto all = label("All repositories", "Mọi kho mã");
        bool sameItems = overviewRepository_->count() == bindings.size() + 1 && overviewRepository_->itemText(0) == all;
        for (int i = 0; sameItems && i < bindings.size(); ++i) {
            const auto &binding = bindings.at(i);
            sameItems = overviewRepository_->itemData(i + 1) == binding.path
                && overviewRepository_->itemText(i + 1) == displayName(binding)
                && overviewRepository_->itemData(i + 1, Qt::UserRole + 1) == binding.identity
                && overviewRepository_->itemData(i + 1, Qt::ToolTipRole) == binding.path + '\n' + binding.revision;
        }
        if (!sameItems) {
            overviewRepository_->clear();
            overviewRepository_->addItem(all, QString{});
            for (const auto &binding : bindings) {
                overviewRepository_->addItem(displayName(binding), binding.path);
                overviewRepository_->setItemData(overviewRepository_->count() - 1, binding.identity, Qt::UserRole + 1);
                overviewRepository_->setItemData(overviewRepository_->count() - 1,
                                                 binding.path + '\n' + binding.revision, Qt::ToolTipRole);
            }
            overviewRepository_->setCurrentIndex(qMax(0, overviewRepository_->findData(prior)));
        }
        overviewRepository_->setAccessibleName(label("Repository scope", "Phạm vi kho mã"));
    }

    const auto selected = overviewRepository_->currentData().toString();
    overviewBindings_.clear();
    overviewRevisions_ = {};
    WorkspaceRepository anchor;
    overviewScopeComplete_ = true;
    for (const auto &binding : bindings) {
        if (!selected.isEmpty() && !samePath(binding, selected)) continue;
        if (selected.isEmpty() && !binding.inDiscoveryRoot && !samePath(binding, connection_.repository)) continue;
        overviewBindings_.append(binding);
        if (binding.revision.isEmpty()) {
            overviewScopeComplete_ = false;
            continue;
        }
        const auto path = QDir::cleanPath(binding.path);
        overviewRevisions_.insert(path, binding.revision);
        if (anchor.path.isEmpty() || samePath(binding, target_.path)) anchor = binding;
    }
    overviewScopeComplete_ &= !overviewBindings_.isEmpty();
    overviewMultipleRepositories_ = overviewBindings_.size() > 1;
    overviewActivity_->setOverviewScope(anchor.path, anchor.revision,
        overviewRevisions_.size() > 1 ? overviewRevisions_ : QJsonObject{});
}

void Dashboard::refreshOverviewCapabilities(bool force)
{
    auto *testing = static_cast<VerificationWorkspace *>(workspaceFor("Quality"));
    QSet<QString> scope, queue;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    for (const auto &binding : std::as_const(overviewBindings_)) {
        const auto key = testing->discoveryKey(binding);
        if (key.isEmpty()) continue;
        scope.insert(key);
        if (!discoveryPending_.contains(key) &&
            (force || overviewDiscoveryQueue_.contains(key) || now - discoveryCache_.value(key).attemptedAt >= 60000))
            queue.insert(key);
    }
    overviewDiscoveryQueue_ = std::move(queue);
    if (!scope.contains(overviewDiscoveryKey_)) cancelOverviewDiscovery(true);
    nextOverviewDiscovery();
}

void Dashboard::cancelOverviewDiscovery(bool includeShared)
{
    if (overviewDiscoveryKey_.isEmpty()) return;
    if (overviewDiscovery_) {
        overviewDiscovery_->cancel();
        overviewDiscovery_->deleteLater();
        overviewDiscovery_.clear();
    } else {
        // A preload promoted by Testing must keep serving its interactive caller.
        auto *testing = static_cast<VerificationWorkspace *>(workspaces_.value("Quality"));
        if (!includeShared || !testing || !testing->cancelPreloadCapabilities()) return;
    }
    discoveryPending_.remove(overviewDiscoveryKey_);
    overviewDiscoveryKey_.clear();
}

void Dashboard::nextOverviewDiscovery()
{
    if (!showsCurrentDevelopment() || !overviewDiscoveryKey_.isEmpty() || overviewDiscoveryQueue_.isEmpty()) return;
    auto *testing = static_cast<VerificationWorkspace *>(workspaces_.value("Quality"));
    if (!testing || testing->resolvingDiscoveryCompiler()) return;
    for (const auto &binding : std::as_const(overviewBindings_)) {
        const auto key = testing->discoveryKey(binding);
        if (!overviewDiscoveryQueue_.remove(key) || discoveryPending_.contains(key)) continue;
        const auto generation = workspaceGeneration_;
        const auto reply = [this, testing, generation, key](const QJsonObject &response, const QString &error) {
            if (generation != workspaceGeneration_ || overviewDiscoveryKey_ != key) return;
            overviewDiscovery_.clear();
            overviewDiscoveryKey_.clear();
            cacheCapabilities(key, response, error);
            if (!response.isEmpty() || !error.isEmpty()) testing->applyCachedCapabilities(key, response, error);
            QTimer::singleShot(0, this, &Dashboard::nextOverviewDiscovery);
        };
        overviewDiscoveryKey_ = key;
        discoveryPending_.insert(key);
        if (key == testing->discoveryKey()) {
            if (testing->preloadCapabilities(reply)) return;
        } else {
            overviewDiscovery_ = testing->inspectCapabilities(binding, reply);
            if (overviewDiscovery_) return;
        }
        discoveryPending_.remove(key);
        overviewDiscoveryKey_.clear();
    }
}

void Dashboard::openOverviewLink(const OverviewLink &link)
{
    if (link.route == "ArchiveHub") {
        navigate(connection_.fixture ? QStringLiteral("Archive") : link.route);
    } else if (link.route == "CommittedEvidence") {
        navigate("Evidence");
        if (auto *tabs = qobject_cast<QTabWidget *>(workspaces_.value("Evidence"))) tabs->setCurrentIndex(1);
    } else if (link.route == "Continuity" && !link.record.isEmpty()) {
        navigate(link.route);
        focusCheckpoint(workspaces_.value("Continuity"), link.record);
    } else if (link.route == "Evidence" && !link.record.isEmpty()) {
        openSearchResult(link.route, {});
        if (reports_) reports_->focusRun(link.record, link.repository);
    } else if (link.route == "Progress") {
        navigate(link.route);
        if (auto *page = workspaces_.value(link.route))
            if (auto *search = page->findChild<QLineEdit *>("progressSearch")) search->setText(link.record);
    } else if (link.route == "Quality" || link.route == "Benchmark") {
        const auto open = [this, link](const QString &error) {
            if (!showsCurrentDevelopment()) return;
            if (!error.isEmpty()) {
                showNotice(error, NoticeKind::Warning);
                return;
            }
            navigate(link.route);
            auto *page = workspaces_.value(link.route);
            if (!page) return;
            const auto tabId = link.route == "Quality" ? "testingWorkspaceTabs" : "benchmarkWorkspaceTabs";
            if (auto *tabs = page->findChild<QTabWidget *>(tabId)) tabs->setCurrentIndex(0);
            if (!link.record.isEmpty())
                static_cast<VerificationWorkspace *>(page)->focusWorkload(target_, link.record);
        };
        const auto path = !link.repository.isEmpty() ? link.repository
            : repositories_ ? repositories_->selection().path : QString{};
        if (repositories_ && !path.isEmpty()) repositories_->focusRepository(path, link.revision, open);
        else open({});
    } else {
        openSearchResult(link.route, link.record);
    }
}

DashboardActivity *Dashboard::visibleActivity() const
{
    if (pageKey() != "Evidence") return nullptr;
    const auto *tabs = qobject_cast<QTabWidget *>(workspaces_.value("Evidence"));
    if (!tabs) return nullptr;
    for (auto *view : {reports_, activity_})
        if (view && tabs->currentWidget() == view) return view;
    return nullptr;
}

void Dashboard::refreshActivity(DashboardActivity *view, bool force, DashboardLoad loading)
{
    if (!force) {
        for (auto *source : {overviewActivity_, activity_, reports_}) {
            if (!source || source == view) continue;
            if (view->reuseObservation(*source) || (source->loadingObservation() && view->sharesObservation(*source))) return;
        }
        view->refreshIfStale(30, loading);
    } else {
        view->refresh(loading);
    }
}

QWidget *Dashboard::workspaceFor(const QString &key)
{
    if (workspaces_.contains(key)) return workspaces_.value(key);
    QWidget *page = nullptr;
    if (key == "Repositories") {
        repositories_ = new RepositoryWorkspace(connection_, workspacePreferences_, vietnamese_, surface_);
        repositories_->setFont(font());
        repositories_->setInk(appearance_.effectiveForeground());
        connect(repositories_, &RepositoryWorkspace::selectionChanged, this, [this](const WorkspaceRepository &binding) {
            if (target_.path != binding.path || target_.revision != binding.revision || target_.profile != binding.profile)
                discoveryCache_.clear();
            selectRepository(binding);
        });
        connect(repositories_, &RepositoryWorkspace::repositoriesChanged, this, [this] {
            const auto paths = repositories_->registeredPaths();
            for (auto *view : {activity_, reports_})
                if (view) view->setRepositoryChoices(paths);
            if (auto *roadmap = workspaces_.value("Roadmap"))
                setPlanningRepositories(roadmap->findChild<QWidget *>("planningWorkspace"), repositories_->registeredRepositories());
            if (archiveTabs_)
                setPlanningRepositories(archiveTabs_->findChild<QWidget *>("planningRecovery"), repositories_->registeredRepositories());
            if (showsCurrentDevelopment()) overviewScopeTimer_.start();
        });
        connect(repositories_, &RepositoryWorkspace::discoveryChanged, this, [this] {
            if (!showsCurrentDevelopment()) return;
            syncOverviewScope();
            renderPage();
        });
        connect(repositories_, &RepositoryWorkspace::persistenceFailed, this, [this](const QString &message) {
            if (pageKey() != "Repositories") showNotice(message, NoticeKind::Error, "Repositories");
        });
        connect(repositories_, &RepositoryWorkspace::discoverySettingsRequested, this, [this] {
            navigate("Settings");
            if (auto *storage = settings_->findChild<QPushButton *>("manageStorage")) storage->click();
        });
        page = repositories_;
    } else if (key == "Tools") {
        tools_ = new ToolsWorkspace(connection_, workspacePreferences_, vietnamese_, surface_);
        tools_->setFont(font());
        for (auto *widget : tools_->findChildren<QWidget *>())
            widget->setFont(font());
        connect(tools_, &ToolsWorkspace::destinationRequested, this, [this](const QString &key) { navigate(key); });
        connect(tools_, &ToolsWorkspace::productEditorRequested, this, [this] {
            navigate("Quality");
            auto *testing = workspaceFor("Quality")->findChild<QTabWidget *>("testingWorkspaceTabs");
            testing->setCurrentWidget(testing->findChild<QWidget *>("testingProductProfiles"));
        });
        tools_->setRepository(target_);
        connect(tools_, &ToolsWorkspace::profileSaved, this, [this](const QString &repository, const QString &profile) {
            if (repositories_) {
                const auto result = repositories_->setProfile(repository, profile);
                if (result == RepositoryWorkspace::ProfileUpdate::SaveFailed ||
                    (result == RepositoryWorkspace::ProfileUpdate::Saved && !repositories_->selection().path.isEmpty()))
                    return;
            }
            if (target_.path == repository) {
                discoveryCache_.clear();
                selectRepository({repository, target_.revision, profile});
                startBackgroundRefresh();
            }
        });
        page = tools_;
    } else if (hasConnection() && !connection_.fixture) {
        if (key == "Overview") {
            overviewPage_ = scrollingPage();
            overviewPage_->setObjectName("developmentOverviewScroll");
            overviewActivity_ = new DashboardActivity(connection_, workspacePreferences_, vietnamese_,
                                                       DashboardActivity::Mode::Overview, overviewPage_);
            syncOverviewScope();
            overviewActivity_->runObservation = [this](const QJsonObject &result) {
                observeRuns(result);
                if (reports_) reports_->reuseObservation(*overviewActivity_);
                if (activity_) activity_->reuseObservation(*overviewActivity_);
            };
            overviewActivity_->observationChanged = [this] {
                if (showsCurrentDevelopment()) renderPage();
            };
            page = overviewPage_;
        } else if (key == "Roadmap" || key == "ArchivePlanning") {
            const bool recovery = key == "ArchivePlanning";
            auto *planningChanged = recovery ? "Roadmap" : "ArchivePlanning";
            const auto synchronizeSnapshot = [this] {
                for (const auto *query : {"WorkingPlans", "Evidence"}) observations_.remove(query);
                if (activeQuery_ == "WorkingPlans" || activeQuery_ == "Evidence") {
                    foregroundRequests_.remove(activeQuery_);
                    activeQuery_.clear();
                    client_.cancel();
                }
                enqueueQuery("WorkingPlans");
                requestNext();
            };
            const auto changed = [this, planningChanged, synchronizeSnapshot] {
                synchronizeSnapshot();
                if (auto *target = workspaces_.value(planningChanged))
                    reloadPlanningWorkspace(target->findChild<QWidget *>(
                        archiveTabs_ == target ? "planningRecovery" : "planningWorkspace"));
            };
            QWidget *container = nullptr;
            if (recovery) {
                auto *tabs = new DashboardTabWidget(surface_);
                archiveTabs_ = tabs;
                tabs->setObjectName("archiveTabs");
                constexpr std::array glyphs{DashboardGlyph::Archive, DashboardGlyph::Trash, DashboardGlyph::History, DashboardGlyph::Evidence};
                for (int i = ArchivedRecords; i <= ImportedDocuments; ++i) {
                    auto *tab = new QWidget;
                    auto *layout = new QVBoxLayout(tab);
                    layout->setContentsMargins(0, 11, 0, 0);
                    tabs->addNavigationTab(tab, QString{}, glyphs[i]);
                }
                retranslateArchiveTabs();
                page = archiveTabs_;
                container = archiveTabs_->widget(ArchivedRecords);
            } else {
                page = container = new QWidget(surface_);
                auto *layout = new QVBoxLayout(container);
                layout->setContentsMargins(0, 0, 0, 0);
            }
            const auto openProgress = [this](const QString &plan) {
                navigate("Progress");
                focusProgressPlan(workspaceFor("Progress"), plan);
            };
            const auto openActive = [this](const QString &id) { openSearchResult("Roadmap", id); };
            auto *planning = makePlanningWorkspace(connection_, vietnamese_, preferences_, container, changed,
                                                    recovery, synchronizeSnapshot, openProgress, openActive);
            if (repositories_) setPlanningRepositories(planning, repositories_->registeredRepositories());
            container->layout()->addWidget(planning);
            if (recovery)
                connect(archiveTabs_, &QTabWidget::currentChanged, this, [this, planning](int tab) {
                    if (tab <= Trash) {
                        archiveTabs_->widget(tab)->layout()->addWidget(planning);
                        showPlanningRecovery(planning, tab == Trash);
                        planning->show();
                    }
                    const int row = navigation_->currentRow();
                    if (row >= 0 && QByteArrayView(pages.at(row).query) == "Archive") showPage(row);
                });
        } else if (key == "Quality" || key == "Benchmark") {
            auto *verification = makeVerificationWorkspace(connection_, vietnamese_, key == "Benchmark", workspacePreferences_, surface_);
            if (key == "Quality") verification->discoveryCompilerResolved = [this] {
                if (showsCurrentDevelopment()) refreshOverviewCapabilities(false);
            };
            if (key == "Quality") {
                auto *testing = verification->findChild<DashboardTabWidget *>("testingWorkspaceTabs");
                auto *host = new QWidget;
                host->setObjectName("testingProductProfiles");
                auto *layout = new QVBoxLayout(host);
                layout->setContentsMargins(0, 0, 0, 0);
                testing->addNavigationTab(host, vietnamese_ ? "Hồ sơ sản phẩm" : "Product Profiles", DashboardGlyph::Edit);
                connect(testing, &QTabWidget::currentChanged, this, [this, testing, host, layout] {
                    if (testing->currentWidget() != host || layout->count()) return;
                    workspaceFor("Tools");
                    layout->addWidget(tools_->productEditor());
                    tools_->productEditor()->show();
                });
            }
            verification->recoveryRequested = [this](const QString &route) {
                if (route == "Profile") {
                    workspaceFor("Tools");
                    tools_->showProfiles();
                } else navigate(route == "Repositories" ? "Repositories" : "Tools");
            };
            verification->runFinished = [this](const QString &status, const QString &workload, const QString &id) {
                activeRuns_.remove(id);
                const auto kind = status == "PASS" ? NoticeKind::Success : status == "FAIL" ? NoticeKind::Error
                    : status == "BLOCKED" ? NoticeKind::Warning : NoticeKind::Information;
                showNotice(workload + "  ·  " + status, kind, "Evidence", id);
                if (overviewActivity_) {
                    overviewActivity_->expireObservation();
                    if (showsCurrentDevelopment()) refreshActivity(overviewActivity_, false, DashboardLoad::Background);
                }
                if (activity_) activity_->expireObservation();
                if (reports_) reports_->expireObservation();
                if (refreshTimer_.isActive()) {
                    startBackgroundRefresh();
                    if (!backgroundReads_.contains("History")) backgroundReads_.prepend("History");
                    if (!backgroundReadPending_) backgroundTimer_.start();
                }
                QTimer::singleShot(0, settings_, &DashboardSettings::retryPendingConnection);
            };
            if (target_.path != connection_.repository || target_.revision != connection_.revision || !target_.profile.isEmpty())
                verification->selectRepository(target_.path, target_.revision, target_.profile);
            page = verification;
        } else if (key == "Evidence") {
            auto *tabs = new DashboardTabWidget(surface_);
            tabs->setObjectName("reportTabs");
            reports_ = new DashboardActivity(connection_, workspacePreferences_, vietnamese_, DashboardActivity::Mode::Reports, tabs);
            reports_->returnToDashboard = [this] {
                qobject_cast<QTabWidget *>(workspaces_.value("Evidence"))->setCurrentWidget(activity_);
            };
            reports_->runObservation = [this](const QJsonObject &result) {
                observeRuns(result);
                if (activity_) activity_->reuseObservation(*reports_);
                if (overviewActivity_) overviewActivity_->reuseObservation(*reports_);
            };
            reports_->setRepository(target_.path, target_.revision);
            auto paths = repositories_ ? repositories_->registeredPaths() : QStringList{target_.path};
            if (!paths.contains(connection_.repository)) paths.append(connection_.repository);
            reports_->setRepositoryChoices(paths);
            activity_ = new DashboardActivity(connection_, workspacePreferences_, vietnamese_, DashboardActivity::Mode::Monitor, tabs);
            activity_->runActivated = [this](const QJsonObject &run) {
                openSearchResult("Evidence", {});
                if (reports_) {
                    reports_->focusRun(run.value("runId").toString(), run.value("repository").toString());
                    reports_->setReturnToDashboard(true);
                }
            };
            activity_->runObservation = [this](const QJsonObject &result) {
                observeRuns(result);
                if (reports_) reports_->reuseObservation(*activity_);
                if (overviewActivity_) overviewActivity_->reuseObservation(*activity_);
            };
            activity_->setRepository(target_.path, target_.revision);
            activity_->setRepositoryChoices(repositories_ ? repositories_->registeredPaths() : QStringList{target_.path});
            auto *snapshot = scrollingPage();
            snapshotPages_.insert(key, snapshot);
            tabs->addNavigationTab(reports_, label("Run reports", "Báo cáo lượt chạy"), DashboardGlyph::Evidence);
            tabs->addNavigationTab(snapshot, label("Quality evidence", "Bằng chứng chất lượng"), DashboardGlyph::Shield);
            tabs->addNavigationTab(activity_, label("Run monitoring", "Theo dõi lượt chạy"), DashboardGlyph::Pulse);
            if (!connection_.profile.isEmpty()) tabs->setCurrentIndex(1);
            page = tabs;
        } else if (key == "Rules") {
            page = new ReferenceLibrary(connection_, workspacePreferences_, vietnamese_, surface_, [this] { refresh(true); });
        } else if (key == "Continuity") {
            page = makeCheckpointWorkspace(connection_.repository, workspacePreferences_, surface_,
                [this] { refresh(true); },
                [this](const QString &identity) { requestDetail("Continuity", identity, true); },
                [this] { navigate("Settings"); });
        } else if (key == "Progress") {
            page = makeProgressView(connection_, vietnamese_, preferences_, surface_, [this] {
                enqueueQuery("WorkingPlans", true, DashboardLoad::Background);
                requestNext();
            }, [this](const QString &plan) { openSearchResult("Roadmap", plan, {}); });
        }
    }
    if (page) {
        workspaces_.insert(key, page);
        surface_->addWidget(page);
        if (key == "Evidence") {
            connect(qobject_cast<QTabWidget *>(page), &QTabWidget::currentChanged, this, [this, key] {
                if (pageKey() != key) return;
                demoteSnapshotRefresh();
                renderPage();
                refresh(false);
            });
        }
        if (key == "Repositories" || key == "Tools")
            for (auto *table : page->findChildren<QTableView *>())
                installColumnMenu(table, key == "Repositories" ? "workspace/repositoryColumns" : "workspace/toolColumns");
    }
    return page;
}

void Dashboard::selectRepository(const WorkspaceRepository &repository)
{
    const auto previous = target_;
    target_ = repository.path.isEmpty()
        ? WorkspaceRepository{connection_.repository, connection_.revision, {}}
        : repository;
    updateSearchContext();
    if (tools_) tools_->setRepository(target_);
    auto paths = repositories_ ? repositories_->registeredPaths() : QStringList{target_.path};
    if (!paths.contains(connection_.repository)) paths.append(connection_.repository);
    for (auto *panel : {activity_, reports_}) {
        if (!panel) continue;
        panel->setRepositoryChoices(paths);
        panel->setRepository(target_.path, target_.revision);
    }
    for (const auto &key : {QStringLiteral("Quality"), QStringLiteral("Benchmark")})
        if (auto *page = workspaces_.value(key))
            static_cast<VerificationWorkspace *>(page)->selectRepository(target_.path, target_.revision, target_.profile);
    if (refreshTimer_.isActive() && isVisible() && !connection_.fixture && (previous.path != target_.path || previous.revision != target_.revision
                                                || previous.profile != target_.profile)) {
        startBackgroundRefresh();
        if (!backgroundReads_.contains("History")) backgroundReads_.prepend("History");
    }
    if (showsCurrentDevelopment() && (previous.path != target_.path || previous.revision != target_.revision
                                      || previous.profile != target_.profile)) {
        overviewScopeTimer_.start();
    }
    updateChrome();
}

void Dashboard::closeEvent(QCloseEvent *event)
{
    for (const auto &key : {QStringLiteral("Quality"), QStringLiteral("Benchmark")}) {
        auto *workspace = static_cast<VerificationWorkspace *>(workspaces_.value(key));
        if (workspace && workspace->isRunning()) {
            event->ignore();
            showNotice(label("Finish or cancel the active verification before closing.",
                             "Hãy hoàn tất hoặc hủy lượt kiểm chứng đang chạy trước khi đóng."), NoticeKind::Warning);
            return;
        }
    }
    if (usesRecords()) {
        const auto prefix = "workspace/recordFilters/" + pageKey();
        workspacePreferences_.setValue(prefix + "/text", filter_->text());
        workspacePreferences_.setValue(prefix + "/state", stateFilter_->currentData());
    }
    preferences_.sync();
    QMainWindow::closeEvent(event);
}

void Dashboard::renderPage()
{
    updateChrome();
    const auto key = pageKey();
    const int nav = navigation_->currentRow();
    if (nav >= 0 && QByteArrayView(pages.at(nav).query) == "Archive" && !connection_.fixture && hasConnection()) {
        auto *archive = workspaceFor("ArchivePlanning");
        surface_->setCurrentWidget(archive);
        if (usesRecords()) {
            auto *tab = archiveTabs_->currentWidget();
            if (recordsPage_->parentWidget() != tab) tab->layout()->addWidget(recordsPage_);
            recordsPage_->show();
            readRecords();
        }
        return;
    }
    if (key == "Settings") {
        surface_->setCurrentWidget(settings_);
        return;
    }
    if (auto *workspace = workspaceFor(key)) {
        if (key == "Continuity")
            updateCheckpointWorkspace(workspace, responses_.value(key), queryErrors_.value(key),
                                      activeQuery_ == key || requests_.contains(key), vietnamese_);
        if (key == "Rules")
            static_cast<ReferenceLibrary *>(workspace)->updateCatalog(responses_.value(key), queryErrors_.value(key),
                activeQuery_ == key || requests_.contains(key), vietnamese_);
        surface_->setCurrentWidget(workspace);
        if (key != "Overview" && (!snapshotPages_.contains(key) || visibleActivity())) return;
    }
    if (usesRecords() && hasConnection()) {
        if (surface_->indexOf(recordsPage_) < 0) surface_->addWidget(recordsPage_);
        surface_->setCurrentWidget(recordsPage_);
        readRecords();
        return;
    }

    const bool current = showsCurrentDevelopment();
    auto *scroller = current ? overviewPage_ : snapshotPages_.value(key, dataPage_);
    const int previousScroll = scroller->verticalScrollBar()->value();
    const auto *focused = QApplication::focusWidget();
    const bool restoreAction = current && focused && scroller->isAncestorOf(focused)
        && focused->objectName() == "overviewAction";
    const auto focusRoute = restoreAction ? focused->property("route") : QVariant{};
    const auto focusRecord = restoreAction ? focused->property("record") : QVariant{};
    const auto focusName = restoreAction ? focused->accessibleName() : QString{};
    QWidget *content = nullptr;
    if (hasConnection()) {
        const bool sameLanguage = renderedSnapshotLanguage_.value(scroller) == vietnamese_;
        if (current) {
            const auto find = [this](const QString &query, const QString &id, OverviewObservation &read) {
                const auto response = responses_.value(query);
                const bool busy = activeQuery_ == query || requests_.contains(query);
                auto sections = response.value("sections").toArray();
                QJsonObject source;
                for (const auto &value : sections) {
                    const auto section = value.toObject();
                    if (section.value("id") == id || (sections.size() == 1 && section.value("status") == "BLOCKED")) {
                        source = section;
                        break;
                    }
                }
                const bool available = source.value("status") == "PASS";
                read.observedAt = response.value("observedUtc").toString();
                read.reason = queryErrors_.value(query, source.value("reason").toString());
                read.state = busy ? (available ? OverviewReadState::Refreshing : OverviewReadState::Loading)
                    : queryErrors_.contains(query) && available ? OverviewReadState::Stale
                    : available ? OverviewReadState::Ready : OverviewReadState::Unavailable;
                return source;
            };
            OverviewSources sources;
            sources.repository = overviewRepository_->currentData().toString();
            sources.repositoryIdentity = overviewRepository_->currentData(Qt::UserRole + 1).toString();
            sources.workspace = connection_.repository;
            sources.capabilityRepository = target_.path;
            sources.verificationScopeComplete = overviewScopeComplete_;
            if (repositories_ && sources.repository.isEmpty()) {
                const auto discovery = repositories_->discoveryObservation();
                auto state = OverviewReadState::Unavailable;
                switch (discovery.state) {
                case RepositoryDiscovery::State::Loading: state = OverviewReadState::Loading; break;
                case RepositoryDiscovery::State::Refreshing: state = OverviewReadState::Refreshing; break;
                case RepositoryDiscovery::State::Ready: state = OverviewReadState::Ready; break;
                case RepositoryDiscovery::State::Incomplete: state = OverviewReadState::Incomplete; break;
                case RepositoryDiscovery::State::Unavailable: break;
                }
                sources.registryRead = OverviewObservation{state, discovery.observedAt.toString(Qt::ISODateWithMs),
                                                          discovery.reason, discovery.root};
            }
            sources.plans = find("WorkingPlans", "Working plans", sources.planRead);
            sources.checkpoints = find("Continuity", "Task Continuity", sources.checkpointRead);
            sources.checkpointRead.repository = connection_.repository;
            sources.activity = overviewActivity_->lastObservation();
            const bool hasRuns = !sources.activity.isEmpty();
            sources.verificationRead.observedAt = sources.activity.value("observedAt").toString();
            sources.verificationRead.reason = overviewActivity_->observationError();
            sources.verificationRead.state = overviewActivity_->loadingObservation()
                ? hasRuns ? OverviewReadState::Refreshing : OverviewReadState::Loading
                : !hasRuns ? OverviewReadState::Unavailable
                : overviewActivity_->observationStale() ? OverviewReadState::Stale
                : sources.activity.value("total").toInt(-1) == 0 ? OverviewReadState::Empty : OverviewReadState::Ready;
            sources.verificationRead.repository = sources.repository;
            sources.revisions = overviewRevisions_;
            sources.multipleRepositories = overviewMultipleRepositories_;
            if (const auto *testing = static_cast<VerificationWorkspace *>(workspaces_.value("Quality"))) {
                qint64 latest = 0;
                bool pending = false;
                for (const auto &binding : std::as_const(overviewBindings_)) {
                    const auto key = testing->discoveryKey(binding);
                    const bool scheduled = discoveryPending_.contains(key) || overviewDiscoveryQueue_.contains(key);
                    pending |= scheduled;
                    const auto cache = discoveryCache_.value(key);
                    OverviewObservation reading{OverviewReadState::Unavailable, {},
                        binding.verificationProblem.isEmpty() ? cache.error : binding.verificationProblem, binding.path};
                    if (cache.observedAt > 0) {
                        latest = qMax(latest, cache.observedAt);
                        reading.observedAt = QDateTime::fromMSecsSinceEpoch(cache.observedAt).toUTC().toString(Qt::ISODateWithMs);
                        reading.state = OverviewReadState::Stale;
                    }
                    if (cache.error.isEmpty() && cache.observedAt > 0 &&
                        QDateTime::currentMSecsSinceEpoch() - cache.observedAt < 60000) {
                        auto result = cache.reply.value("result").toObject();
                        const auto observedRepo = result.value("repository").toString();
                        const auto observedRevision = result.value("revision").toString();
                        if (result.value("capabilities").isArray()
                            && (observedRepo.isEmpty() || QDir::cleanPath(observedRepo) == QDir::cleanPath(binding.path))
                            && (observedRevision.isEmpty() || observedRevision == binding.revision)) {
                            result.insert("repository", binding.path);
                            result.insert("revision", binding.revision);
                            sources.scopedCapabilities.append(QJsonObject{{"result", result}});
                            reading.state = OverviewReadState::Ready;
                        } else {
                            reading.state = OverviewReadState::Unavailable;
                        }
                    }
                    if (scheduled) reading.state = cache.observedAt ? OverviewReadState::Refreshing : OverviewReadState::Loading;
                    sources.capabilityBindings.append(reading);
                }
                if (sources.capabilityBindings.size() == 1)
                    sources.capabilityRead.reason = sources.capabilityBindings.first().reason;
                if (latest > 0) sources.capabilityRead.observedAt = QDateTime::fromMSecsSinceEpoch(latest).toUTC().toString(Qt::ISODateWithMs);
                if (pending) sources.capabilityRead.state = latest ? OverviewReadState::Refreshing : OverviewReadState::Loading;
                else if (!sources.scopedCapabilities.isEmpty()) {
                    sources.capabilityRead.state = sources.scopedCapabilities.size() == overviewBindings_.size()
                        ? OverviewReadState::Ready : OverviewReadState::Incomplete;
                } else if (latest > 0) sources.capabilityRead.state = OverviewReadState::Stale;
            }
            sources.acceptance = find("Evidence", "Evidence report", sources.acceptanceRead);
            if (connection_.profile.isEmpty()) sources.acceptanceRead.state = OverviewReadState::NotConfigured;
            auto view = projectDevelopmentOverview(sources);
            overviewCoverage_->setText(view.incomplete ? label("Partial coverage", "Phạm vi một phần")
                : view.checkpointsLimitedScope ? label("Limited scope", "Phạm vi giới hạn")
                                               : label("Source coverage", "Phạm vi nguồn"));
            overviewUpdated_->setText(overviewRefreshTime(overviewRefreshStarted_, vietnamese_));
            overviewDetails_->setText(overviewCoverageLines(view, vietnamese_).join(QChar(10)));
            if (sameLanguage && renderedOverview_ == view) return;
            renderedOverview_ = view;
            const auto *more = scroller->widget() ? scroller->widget()->findChild<QToolButton *>("overviewMoreIssues") : nullptr;
            content = makeDevelopmentOverview(view, vietnamese_, appearance_.effectiveForeground(), appearance_.effectiveAccent(),
                appearance_.effectiveBackground().lightness() >= 128, more && more->isChecked(),
                [this](const OverviewLink &link) { openOverviewLink(link); });
        } else {
            auto snapshot = responses_.value(key);
            if (key == "Evidence" && !connection_.fixture && responses_.contains("WorkingPlans")) {
                auto sections = snapshot.value("sections").toArray();
                for (auto i = sections.size(); i > 0; --i)
                    if (sections.at(i - 1).toObject().value("id") == "Working plans") sections.removeAt(i - 1);
                if (queryErrors_.contains("WorkingPlans")) {
                    sections.append(QJsonObject{{"id", "Working plans"}, {"status", "BLOCKED"},
                        {"reason", queryErrors_.value("WorkingPlans")}});
                } else {
                    for (const auto &item : responses_.value("WorkingPlans").value("sections").toArray())
                        if (item.toObject().value("id") == "Working plans") sections.append(item);
                }
                snapshot.insert("sections", sections);
            }
            const QHash<QString, QJsonObject> observations{{key, snapshot}};
            if (sameLanguage && renderedSnapshots_.contains(scroller) && renderedSnapshots_.value(scroller) == observations) {
                if (scroller == dataPage_) surface_->setCurrentWidget(dataPage_);
                return;
            }
            renderedSnapshots_.insert(scroller, observations);
            content = makeDashboardPage(key, observations, vietnamese_,
                [this, key](const QString &target) {
                    navigate(target);
                    if (key == "Evidence" && target == "Settings") {
                        if (auto *profile = settings_->findChild<QLineEdit *>("workspaceProfile")) {
                            profile->setFocus();
                            if (auto *area = settings_->findChild<QScrollArea *>("settingsScroll"))
                                area->ensureWidgetVisible(profile);
                        }
                    }
                },
                [this](const QString &query, const QString &record) { requestDetail(query, record, true); },
                [this](const QString &plan, const QString &progress) {
                    navigate("Progress");
                    focusProgressPlan(workspaceFor("Progress"), plan, progress);
                });
        }
        renderedSnapshotLanguage_.insert(scroller, vietnamese_);
    } else {
        renderedSnapshots_.remove(scroller);
        renderedSnapshotLanguage_.remove(scroller);
        content = new QWidget;
        auto *rail = new QVBoxLayout(content);
        rail->setContentsMargins(0, 0, 0, 0);
        auto *setup = new QFrame;
        setup->setObjectName("panel");
        auto *body = new QVBoxLayout(setup);
        body->setContentsMargins(22, 20, 22, 20);
        auto *title = plainLabel("panelTitle");
        title->setText(label("Connect a workspace", "Kết nối không gian làm việc"));
        auto *description = plainLabel("meta");
        description->setText(label("Choose a Rules checkout and trusted local tools to load project data.",
                                   "Chọn checkout Rules và công cụ cục bộ đáng tin cậy để tải dữ liệu dự án."));
        description->setWordWrap(true);
        auto *configure = new QPushButton(label("Open workspace settings", "Mở cài đặt workspace"));
        configure->setObjectName("configureWorkspace");
        configure->setProperty("primary", true);
        body->addWidget(title);
        body->addWidget(description);
        body->addWidget(configure, 0, Qt::AlignLeft);
        connect(configure, &QPushButton::clicked, this, [this] { navigate("Settings"); });
        rail->addWidget(setup);
        rail->addStretch(1);
    }
    const bool evidencePage = key == "Evidence" && scroller == snapshotPages_.value(key);
    if (auto *previous = scroller->takeWidget()) {
        if (evidencePage) restoreQualityEvidenceSelection(previous, content);
        previous->hide();
        previous->deleteLater();
    }
    if (evidencePage) {
        auto *header = new DashboardControlRow;
        auto *provenance = new QWidget;
        auto *metadata = new QVBoxLayout(provenance);
        metadata->setContentsMargins(0, 6, 0, 2);
        metadata->setSpacing(3);
        auto *source = plainLabel("meta");
        source->setObjectName("qualityEvidenceSource");
        source->setWordWrap(true);
        source->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        metadata->addWidget(source);
        auto *status = plainLabel("meta");
        status->setObjectName("qualityEvidenceStatus");
        status->setWordWrap(true);
        metadata->addWidget(status);
        auto *refresh = new QPushButton;
        refresh->setObjectName("qualityEvidenceRefresh");
        refresh->setIcon(dashboardMenuIcon(DashboardGlyph::Refresh, *refresh));
        connect(refresh, &QPushButton::clicked, refresh_, &QPushButton::click);
        header->addWidget(provenance, 1);
        header->addWidget(refresh);
        static_cast<QVBoxLayout *>(content->layout())->insertLayout(0, header);
        updateQualityEvidenceHeader(content);
    }
    content->setObjectName("dashboardContent");
    content->setAttribute(Qt::WA_StyledBackground);
    if (key == "Overview") content->setFont(font());
    scroller->setWidget(content);
    if (scroller == dataPage_) surface_->setCurrentWidget(dataPage_);
    scroller->verticalScrollBar()->setValue(previousScroll);
    if (restoreAction) {
        for (auto *button : content->findChildren<QPushButton *>("overviewAction")) {
            if (button->property("route") != focusRoute || button->property("record") != focusRecord
                || button->accessibleName() != focusName) continue;
            button->setFocus();
            break;
        }
    }
}

void Dashboard::updateQualityEvidenceHeader(QWidget *content)
{
    if (!content) return;
    if (auto *source = content->findChild<QLabel *>("qualityEvidenceSource")) {
        source->setText(source_->text());
        source->setToolTip(source_->toolTip());
    }
    if (auto *status = content->findChild<QLabel *>("qualityEvidenceStatus")) status->setText(status_->text());
    if (auto *refresh = content->findChild<QPushButton *>("qualityEvidenceRefresh")) {
        refresh->setText(refresh_->text());
        refresh->setToolTip(refresh_->toolTip());
    }
}

void Dashboard::retranslateArchiveTabs()
{
    const QStringList labels{label("Archived records", "Hồ sơ đã lưu trữ"), label("Trash", "Thùng rác"),
        label("Historical tasks", "Nhiệm vụ lịch sử"), label("Imported documents", "Tài liệu đã nhập")};
    for (int i = ArchivedRecords; i <= ImportedDocuments; ++i)
        archiveTabs_->setTabText(i, labels.at(i));
}

bool Dashboard::pinnedArchiveReader() const
{
    const auto key = pageKey();
    return archiveTabs_ && !connection_.fixture && (key == "Tasks" || key == "Archive");
}

void Dashboard::readRecords()
{
    const auto key = pageKey();
    const bool tasks = key == "Tasks";
    recordLists_->setCurrentWidget(tasks ? static_cast<QWidget *>(table_) : documents_);
    const bool pinned = pinnedArchiveReader();
    stateFilter_->setVisible(tasks || pinned);
    recordColumns_->setVisible(tasks);
    filter_->setMaximumWidth(pinned ? 280 : QWIDGETSIZE_MAX);
    archivePin_->setVisible(pinned);
    documentSort_->setVisible(pinned && !tasks);
    documentSort_->setItemText(0, label("Path order", "Theo đường dẫn"));
    documentSort_->setItemText(1, label("Title A to Z", "Tiêu đề A đến Z"));
    documentSort_->setAccessibleName(label("Sort documents", "Sắp xếp tài liệu"));
    filter_->setPlaceholderText(tasks ? label("Search tasks", "Tìm nhiệm vụ")
                                      : label("Search documents", "Tìm tài liệu"));
    filter_->setAccessibleName(filter_->placeholderText());

    records_.clear();
    recordsUnavailable_.clear();
    const auto sections = responses_.value(key).value("sections").toArray();
    const QString sectionId = tasks ? "Tasks" : "Imported records";
    QStringList statuses;
    for (const auto &entry : sections) {
        const auto section = entry.toObject();
        const auto id = section.value("id").toString();
        if (id != sectionId && id != key)
            continue;
        if (section.value("status") != "PASS") {
            recordsUnavailable_ = section.value("reason").toString(section.value("status").toString());
            continue;
        }
        const auto value = payload(section);
        const auto items = value.isArray() ? value.toArray() : QJsonArray{value};
        const auto revision = section.value("data").toObject().value("revision").toString();
        for (const auto &item : items) {
            const auto data = item.toObject();
            const auto path = data.value("path").toString();
            auto id = data.value("id").toString();
            if (id.isEmpty())
                id = path;
            if (id.isEmpty())
                continue;
            const auto state = pinned && !tasks ? path.section('/', 0, 0) : data.value("state").toString();
            if (!state.isEmpty() && !statuses.contains(state))
                statuses.append(state);
            auto title = data.value("title").toString();
            if (title.isEmpty())
                title = path.isEmpty() ? id : path;
            const auto source = data.value("revision").toString(revision.isEmpty() ? connection_.revision : revision);
            records_.append({id, title, state, source, data});
        }
    }
    const auto archiveRevision = records_.isEmpty() ? connection_.revision : records_.first().revision;
    archivePin_->setText(label("Pinned · %1", "Đã ghim · %1").arg(shortened(archiveRevision)));
    archivePin_->setToolTip(archiveRevision);
    {
        const QSignalBlocker blocker(stateFilter_);
        const auto state = stateFilter_->currentData().toString();
        stateFilter_->clear();
        stateFilter_->addItem(tasks ? label("All task states", "Mọi trạng thái") : label("All document types", "Mọi loại tài liệu"), QString{});
        stateFilter_->setAccessibleName(tasks ? label("Task state", "Trạng thái nhiệm vụ") : label("Document type", "Loại tài liệu"));
        statuses.sort();
        for (const auto &status : statuses) {
            const auto caption = tasks ? historicalReadiness(status, vietnamese_)
                : status == "archive" ? label("Archived documents", "Tài liệu đã lưu trữ")
                : status == "decisions" ? label("Decisions", "Quyết định")
                : status == "known-issues" ? label("Known issues", "Vấn đề đã biết")
                : status == "reports" ? label("Reports", "Báo cáo") : status;
            stateFilter_->addItem(caption, status);
        }
        stateFilter_->setCurrentIndex(qMax(0, stateFilter_->findData(state)));
    }
    if (pendingRecordRoute_ == key && !pendingRecordId_.isEmpty()) {
        const auto match = std::find_if(records_.cbegin(), records_.cend(), [this](const auto &record) { return record.id == pendingRecordId_; });
        if (match != records_.cend()) {
            const auto expected = pendingRecordId_;
            selectedId_ = expected;
            pendingRecordRoute_.clear();
            pendingRecordId_.clear();
            const auto highlight = std::exchange(pendingHighlight_, QString{});
            const QSignalBlocker filterSignals(filter_);
            const QSignalBlocker stateSignals(stateFilter_);
            if (!filter_->text().isEmpty() && !(match->id + " " + match->title + " " + match->state).contains(filter_->text().trimmed(), Qt::CaseInsensitive))
                filter_->clear();
            if (stateFilter_->currentIndex() > 0 && stateFilter_->currentData().toString() != match->state)
                stateFilter_->setCurrentIndex(0);
            fillRecords();
            if (const auto *record = selectedRecord(); record && record->id == expected)
                openRecord(highlight);
            return;
        }
    }
    fillRecords();
    if (pinned && responses_.contains(key) && archiveReaders_.contains(key)) {
        auto &location = archiveReaders_[key];
        if (location.listScroll >= 0)
            (tasks ? table_->verticalScrollBar() : documents_->verticalScrollBar())->setValue(std::exchange(location.listScroll, -1));
    }
}

Dashboard::FilteredTasks Dashboard::filterTasks(const QVector<Record> &records, const QString &text,
                                                const QString &state, bool vietnamese)
{
    FilteredTasks matches;
    for (int index = 0; index < records.size(); ++index) {
        const auto &record = records.at(index);
        if (!state.isEmpty() && record.state != state) continue;
        const auto readiness = historicalReadiness(record.state, vietnamese);
        if (!text.isEmpty()
            && !(record.id + ' ' + record.title + ' ' + record.state + ' ' + readiness).contains(text, Qt::CaseInsensitive))
            continue;
        matches.indexes.append(index);
        matches.rows.append({record.title, readiness, record.id, record.revision});
    }
    return matches;
}

void Dashboard::queueRecordFilter()
{
    if (pageKey() != "Tasks" || records_.size() < 512) {
        fillRecords();
        return;
    }
    ++taskFilterGeneration_;
    taskFiltering_ = true;
    updateTaskLoading();
    taskFilterTimer_.start();
}

void Dashboard::filterTasksInBackground()
{
    if (pageKey() != "Tasks" || taskFilterRunning_) return;
    taskFilterRunning_ = true;
    const auto generation = taskFilterGeneration_;
    auto *watcher = new QFutureWatcher<FilteredTasks>(this);
    connect(watcher, &QFutureWatcher<FilteredTasks>::finished, this, [this, watcher, generation] {
        watcher->deleteLater();
        taskFilterRunning_ = false;
        if (pageKey() != "Tasks" || !taskFiltering_) return;
        if (generation != taskFilterGeneration_) {
            if (!taskFilterTimer_.isActive()) filterTasksInBackground();
            return;
        }
        taskFiltering_ = false;
        auto matches = watcher->result();
        displayRecords(std::move(matches.indexes), std::move(matches.rows));
    });
    const auto text = filter_->text().trimmed();
    const auto state = stateFilter_->currentData().toString();
    watcher->setFuture(QtConcurrent::run([records = records_, text, state, vi = vietnamese_] {
        return filterTasks(records, text, state, vi);
    }));
}

void Dashboard::fillRecords()
{
    taskFilterTimer_.stop();
    ++taskFilterGeneration_;
    taskFiltering_ = false;
    const auto text = filter_->text().trimmed();
    if (pageKey() == "Tasks") {
        auto matches = filterTasks(records_, text, stateFilter_->currentData().toString(), vietnamese_);
        displayRecords(std::move(matches.indexes), std::move(matches.rows));
        return;
    }
    QList<int> visible;
    const bool pinned = pinnedArchiveReader();
    const auto type = stateFilter_->currentData().toString();
    for (int index = 0; index < records_.size(); ++index) {
        const auto &record = records_.at(index);
        if (pinned && !type.isEmpty() && record.state != type) continue;
        if (text.isEmpty() || (record.id + ' ' + record.title + ' ' + record.state).contains(text, Qt::CaseInsensitive))
            visible.append(index);
    }
    if (pinned) {
        const bool byTitle = documentSort_->currentData() == "title";
        std::sort(visible.begin(), visible.end(), [this, byTitle](int left, int right) {
            const auto &a = records_.at(left).id;
            const auto &b = records_.at(right).id;
            if (byTitle) {
                const int title = QString::localeAwareCompare(QFileInfo(a).completeBaseName(), QFileInfo(b).completeBaseName());
                if (title != 0) return title < 0;
            }
            return a < b;
        });
    }
    displayRecords(std::move(visible));
}

void Dashboard::displayRecords(QList<int> visible, QList<QStringList> rows)
{
    const bool tasks = pageKey() == "Tasks";
    const QSignalBlocker blockedTable(table_->selectionModel());
    const QSignalBlocker blockedDocuments(documents_);
    const int documentScroll = documents_->verticalScrollBar()->value();
    if (!tasks) documents_->clear();
    visibleRecords_ = std::move(visible);
    int active = -1;
    for (int row = 0; row < visibleRecords_.size(); ++row) {
        const auto &record = records_.at(visibleRecords_.at(row));
        if (!tasks) {
            auto *entry = new QListWidgetItem(navigationIcon(8, light_ ? QColor("#2867b8") : QColor("#88c6ff")),
                                               record.title, documents_);
            entry->setToolTip(record.title);
        }
        if (record.id == selectedId_)
            active = row;
    }
    if (active < 0 && !visibleRecords_.isEmpty())
        active = 0;
    if (tasks) {
        recordModel_->replace(std::move(rows), {label("Task", "Nhiệm vụ"), label("Readiness", "Mức sẵn sàng"),
            "ID", label("Revision", "Revision")});
        const auto index = recordProxy_->mapFromSource(recordModel_->index(active, 0));
        if (table_->currentIndex().siblingAtColumn(0) != index) {
            table_->setCurrentIndex(index);
            if (index.isValid()) table_->scrollTo(index, QAbstractItemView::EnsureVisible);
        }
    } else {
        documents_->setCurrentRow(active);
        documents_->verticalScrollBar()->setValue(documentScroll);
    }
    recordCount_->setText(QStringLiteral("%1 / %2").arg(visibleRecords_.size()).arg(records_.size()));
    recordCount_->setToolTip(label("Visible records / total records", "Hồ sơ đang hiển thị / tổng hồ sơ"));
    selectRecord(active);
    updateTaskLoading();
}

void Dashboard::updateTaskLoading()
{
    if (!taskStatus_) return;
    using State = DashboardStatus::State;
    if (pageKey() != "Tasks" && !pinnedArchiveReader()) {
        taskFiltering_ = false;
        taskStatus_->setStatus(State::Idle, {});
        taskStatus_->hide();
        return;
    }
    const auto key = pageKey();
    const bool tasks = key == "Tasks";
    const bool pending = activeQuery_ == key || requests_.contains(key);
    const bool empty = tasks ? !recordModel_->rowCount() : !documents_->count();
    if (pending || taskFiltering_) {
        taskStatus_->setStatus(State::Loading,
            taskFiltering_ ? label("Filtering tasks…", "Đang lọc nhiệm vụ…")
            : !responses_.contains(key) ? label("Loading pinned records…", "Đang tải hồ sơ đã ghim…")
                    : label("Refreshing pinned records…", "Đang làm mới hồ sơ đã ghim…"), empty && !responses_.contains(key));
    } else if (queryErrors_.contains(key) || !recordsUnavailable_.isEmpty()) {
        taskStatus_->setStatus(State::Error, queryErrors_.value(key, recordsUnavailable_));
    } else if (empty && responses_.contains(key)) {
        taskStatus_->setStatus(State::Empty, records_.isEmpty()
            ? (tasks ? label("No historical tasks.", "Chưa có nhiệm vụ lịch sử.") : label("No imported documents.", "Chưa có tài liệu đã nhập."))
            : label("No records match these filters.", "Không có hồ sơ khớp bộ lọc."));
    } else {
        taskStatus_->setStatus(responses_.contains(key) ? State::Success : State::Idle, {});
    }
    taskStatus_->setVisible(!taskStatus_->text().isEmpty());
}

const Dashboard::Record *Dashboard::selectedRecord() const
{
    const int row = pageKey() == "Tasks" ? recordProxy_->mapToSource(table_->currentIndex()).row() : documents_->currentRow();
    return row < 0 || row >= visibleRecords_.size() ? nullptr : &records_.at(visibleRecords_.at(row));
}

void Dashboard::selectRecord(int row)
{
    if (row >= 0 && row < visibleRecords_.size()) {
        const auto &record = records_.at(visibleRecords_.at(row));
        if (record.id == inspectedId_ && record.revision == inspectedRevision_ && record.data == inspectedData_)
            return;
    }
    detailClient_.cancel();
    related_->hide();
    taskOperations_->hide();
    recordMeta_->clear();
    recordHeading_->show();
    inspectedId_.clear();
    if (row < 0 || row >= visibleRecords_.size()) {
        recordHeading_->setText(label("No selection", "Chưa chọn hồ sơ"));
        if (!records_.isEmpty())
            detail_->setPlainText(label("No records match the current filters.", "Không có hồ sơ khớp bộ lọc."));
        else if (!recordsUnavailable_.isEmpty())
            detail_->setPlainText(recordsUnavailable_);
        else if (!queryErrors_.value(pageKey()).isEmpty() && !responses_.contains(pageKey()))
            detail_->setPlainText(queryErrors_.value(pageKey()));
        else if (responses_.contains(pageKey()))
            detail_->setPlainText(label("No records are available for this source.", "Nguồn này chưa có hồ sơ khả dụng."));
        else
            detail_->clear();
        return;
    }
    const auto &record = records_.at(visibleRecords_.at(row));
    selectedId_ = record.id;
    inspectedId_ = record.id;
    inspectedRevision_ = record.revision;
    inspectedData_ = record.data;
    recordHeading_->setText(record.title);
    recordMeta_->setText(record.id + "  ·  " + shortened(record.revision));
    recordMeta_->setToolTip(record.revision);
    related_->setVisible(true);
    const bool tasks = pageKey() == "Tasks";
    related_->setText(tasks ? label("Open task source", "Mở hồ sơ nguồn")
                            : label("Read document", "Đọc tài liệu"));
    if (pinnedArchiveReader()) {
        const auto location = archiveReaders_.value(pageKey());
        if (location.id == record.id && !location.response.isEmpty()) {
            detailModal_ = false;
            detailHighlight_.clear();
            receiveDetail(location.response, {});
            detail_->verticalScrollBar()->setValue(location.scroll);
            return;
        }
    }
    if (!tasks) {
        detail_->setPlainText(label("Read the selected document from the pinned source.",
                                   "Đọc tài liệu đã chọn từ nguồn được ghim."));
        return;
    }

    const auto data = record.data;
    QStringList content;
    const auto line = [&](const QString &name, const QJsonValue &value) {
        const auto text = textValue(value);
        if (!text.isEmpty())
            content << name + "  ·  " + text;
    };
    line(label("Recorded status", "Trạng thái hồ sơ"), data.value("status"));
    line(label("Readiness", "Mức sẵn sàng"), record.state);
    if (data.value("accepted").isBool())
        content << (data.value("accepted").toBool() ? label("Owner acceptance recorded", "Đã ghi nghiệm thu")
                                                   : label("Owner acceptance unavailable in this snapshot", "Snapshot chưa có bằng chứng nghiệm thu"));
    const auto dependency = data.value("dependencies").toArray();
    if (!dependency.isEmpty()) {
        QStringList values;
        for (const auto &item : dependency) values << textValue(item);
        content << QString{} << label("Dependencies", "Phụ thuộc") << values;
    }
    const auto blockers = data.value("blockers").toArray();
    if (!blockers.isEmpty()) {
        content << QString{} << label("Outstanding blockers", "Vướng mắc");
        for (const auto &item : blockers) content << "• " + textValue(item);
    }
    const auto source = data.value("source").toObject();
    if (source.contains("path")) {
        content << QString{} << label("Source record", "Hồ sơ nguồn") << source.value("path").toString();
        line("SHA-256", source.value("sha256"));
    }
    detail_->setPlainText(content.join('\n'));
    taskOperations_->setVisible(!connection_.fixture && data.value("executionSha256").isString());
}

void Dashboard::openRecord(const QString &highlight)
{
    const auto *record = selectedRecord();
    if (!record)
        return;
    if (inspectorHidden_) {
        inspectorHidden_ = false;
        inspector_->show();
        updateChrome();
    }
    const auto key = pageKey();
    const auto identity = key == "Tasks" && connection_.fixture
        ? record->id + "@" + record->revision : record->id;
    requestDetail(key == "Tasks" ? QStringLiteral("Task") : QStringLiteral("Document"), identity, false, highlight);
}

void Dashboard::previewTaskOperation(const QString &query)
{
    const auto *record = selectedRecord();
    if (!record || connection_.fixture || pageKey() != "Tasks")
        return;
    const auto digest = record->data.value("executionSha256").toString();
    if (!digest.isEmpty())
        requestDetail(query, record->id + "@" + digest);
}

void Dashboard::requestDetail(const QString &query, const QString &record, bool modal, const QString &highlight)
{
    if (query == "Continuity" && !connection_.fixture) {
        if (pageKey() != "Continuity" || !beginCheckpointInspection(workspaces_.value("Continuity"), record)) return;
        checkpointDetailPending_ = true;
        detailClient_.request(connection_, query, record);
        return;
    }
    detailHighlight_ = highlight;
    checkpointDetailPending_ = false;
    detailModal_ = modal;
    if (query == "TaskVerification") {
        recordHeading_->show();
        recordMeta_->setText(inspectedId_ + "  ·  " + shortened(inspectedRevision_));
        recordMeta_->setToolTip(inspectedRevision_);
    }
    const auto message = label("Loading source details…", "Đang tải chi tiết nguồn…");
    if (modal) {
        showNotice(message, NoticeKind::Information, {}, {}, false);
    } else {
        detail_->setPlainText(message);
    }
    detailClient_.request(connection_, query, record);
}

void Dashboard::receiveDetail(const QJsonObject &response, const QString &error)
{
    if (std::exchange(checkpointDetailPending_, false)) {
        finishCheckpointInspection(workspaces_.value("Continuity"), response, error);
        return;
    }
    if (!error.isEmpty()) {
        if (!detailModal_)
            detail_->setPlainText(error);
        showNotice(error, NoticeKind::Error);
        return;
    }
    auto *browser = static_cast<DocumentBrowser *>(detail_);
    QDialog *dialog = nullptr;
    if (detailModal_) {
        dialog = new QDialog(this);
        dialog->setObjectName("sourceDetailsDialog");
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(label("Source details", "Chi tiết nguồn"));
        dialog->resize(qMin(760, width() - 70), qMin(630, height() - 70));
        auto *stack = new QVBoxLayout(dialog);
        browser = new DocumentBrowser;
        browser->setObjectName("detail");
        stack->addWidget(browser, 1);
        auto *dialogButtons = new QDialogButtonBox(QDialogButtonBox::Close);
        dialogButtons->button(QDialogButtonBox::Close)->setText(label("Close", "Đóng"));
        connect(dialogButtons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
        stack->addWidget(dialogButtons);
    }

    QStringList lines;
    QString document;
    QStringList documentMeta;
    const auto field = [&lines](const QString &name, const QJsonValue &value) {
        const auto text = value.toString();
        if (!text.isEmpty())
            lines << name + "  ·  " + text;
    };
    const auto query = response.value("query").toString();
    for (const auto &entry : response.value("sections").toArray()) {
        const auto section = entry.toObject();
        const auto value = payload(section);
        const auto body = value.toObject();
        if (body.value("text").isString() && body.value("sha256").isString()) {
            document = body.value("text").toString();
            documentMeta << body.value("path").toString() << "SHA-256 " + body.value("sha256").toString();
        } else if (body.value("text").isString()) {
            lines << body.value("text").toString();
        } else if (section.value("status") != "PASS") {
            lines << section.value("status").toString() << section.value("reason").toString();
        } else if (query == "Task" && section.value("id") == "Task context") {
            const auto task = body.value("task").toObject();
            field(label("Task", "Nhiệm vụ"), task.value("id"));
            field(label("Readiness", "Mức sẵn sàng"), task.value("state"));
            field(label("Objective", "Mục tiêu"), body.value("objective"));
            field(label("Stop condition", "Điều kiện dừng"), body.value("stopCondition"));
        } else if (query == "TaskVerification") {
            const auto taskEnvelope = body.value("task").toObject();
            const auto task = taskEnvelope.value("result").toObject().value("task").toObject();
            const auto acceptance = body.value("acceptance").toObject();
            const auto technical = body.value("technical").toObject();
            lines << label("Selected task verification", "Kiểm chứng nhiệm vụ đang chọn");
            field(label("Task", "Nhiệm vụ"), task.value("id"));
            field(label("Execution requirements SHA-256", "SHA-256 yêu cầu thực thi"), task.value("executionSha256"));
            field(label("Management revision", "Revision quản lý"), taskEnvelope.value("revision"));
            field(label("Technical verdict", "Kết luận kỹ thuật"), technical.value("technicalVerdict"));
            field(label("Owner acceptance", "Nghiệm thu của chủ dự án"), acceptance.value("state"));
            field(label("Comparison baseline", "Baseline đối chiếu"), body.value("baseline"));
            field(label("Comparison candidate", "Candidate đối chiếu"), body.value("candidate"));
            for (const auto &check : body.value("checks").toArray()) {
                const auto row = check.toObject();
                lines << QString{} << row.value("id").toString() + "  ·  " + row.value("originalVerdict").toString();
                field(label("Applicability", "Mức áp dụng"), row.value("applicability"));
                field(label("Review status", "Trạng thái review"), row.value("reviewStatus"));
                field(label("Reason", "Lý do"), row.value("reason"));
            }
        } else {
            lines << section.value("id").toString() << textValue(value);
        }
    }
    if (query == "TaskVerification") {
        lines << QString{};
        field(label("Preview observed at (UTC)", "Thời điểm đọc bản xem trước (UTC)"), response.value("observedUtc"));
    }
    if (!document.isEmpty()) {
        browser->markdown(document);
        if (!detailHighlight_.isEmpty()) browser->find(detailHighlight_);
        if (!detailModal_) {
            recordHeading_->setVisible(!document.startsWith("# "));
            if (pinnedArchiveReader()) {
                documentMeta.prepend(label("Pinned revision · %1", "Revision đã ghim · %1").arg(inspectedRevision_));
                auto &location = archiveReaders_[pageKey()];
                if (location.id != inspectedId_) location.scroll = 0;
                location.id = inspectedId_;
                location.response = response;
            }
            recordMeta_->setText(documentMeta.join(QChar(10)));
            recordMeta_->setToolTip(documentMeta.join(QChar(10)));
        } else if (dialog && !documentMeta.isEmpty()) {
            auto *metadata = plainLabel("meta");
            metadata->setText(documentMeta.join('\n'));
            metadata->setWordWrap(true);
            metadata->setTextInteractionFlags(Qt::TextSelectableByMouse);
            static_cast<QVBoxLayout *>(dialog->layout())->insertWidget(0, metadata);
        }
    } else {
        browser->setPlainText(lines.join('\n'));
    }
    if (dialog)
        dialog->open();
}

void Dashboard::updateChrome()
{
    const bool collapsed = rail_->width() < 70;
    brand_->setVisible(!collapsed);
    const auto collapseHint = collapsed ? label("Expand navigation", "Mở rộng điều hướng")
                                        : label("Collapse navigation", "Thu gọn điều hướng");
    if (collapse_->toolTip() != collapseHint)
        collapse_->setIcon(navigationIcon(collapsed ? 15 : 14, QColor("#e1edff")));
    collapse_->setToolTip(collapseHint);
    collapse_->setAccessibleName(collapse_->toolTip());
    for (int index = 0; index < navigation_->count(); ++index) {
        const auto &page = pages.at(index);
        auto *item = navigation_->item(index);
        const auto title = label(page.english, page.vietnamese);
        if (item->icon().isNull()) {
            const int glyph = index == 3 ? int(DashboardGlyph::History)
                : index == 4 ? int(DashboardGlyph::Progress)
                : index == 5 ? int(DashboardGlyph::Checkpoint) : index;
            item->setIcon(navigationIcon(glyph, QColor("#f0f6ff")));
        }
        item->setText(collapsed ? QString{} : title);
        item->setToolTip(title);
        item->setData(Qt::AccessibleTextRole, title);
    }

    const int index = qMax(0, navigation_->currentRow());
    const auto &page = pages.at(index);
    heading_->setText(label(page.english, page.vietnamese));
    const auto key = pageKey();
    searchButton_->setText(label("Search", "Tìm kiếm"));
    searchButton_->setToolTip(label("Search the workspace (Ctrl+K)", "Tìm trong không gian làm việc (Ctrl+K)"));
    notificationButton_->setText(unreadNotifications_ ? QString::number(unreadNotifications_) + "  •"
                                                    : label("Notices", "Thông báo"));
    notificationButton_->setAccessibleName(label("Notifications", "Thông báo"));
    recordColumns_->setText(label("Columns", "Cột"));
    QList<QPair<QString, QString>> searchPages;
    for (const auto &page : pages) {
        const auto route = QString::fromLatin1(page.query);
        if (route == "Tasks" && !connection_.fixture) continue;
        searchPages.append({route == "Archive" && !connection_.fixture ? "ArchiveHub" : route, label(page.english, page.vietnamese)});
    }
    if (auto *historical = navigation_->item(3)) historical->setHidden(!connection_.fixture);
    search_->setPages(searchPages, vietnamese_);
    const bool scopedWorkspace = key == "Repositories" || key == "Tools" || key == "Roadmap" ||
                                 key == "Quality" || key == "Benchmark" || key == "ArchivePlanning"
                                 || ((key == "Continuity" || key == "Rules") && !connection_.fixture);
    const bool reports = key == "Evidence" && workspaces_.contains(key);
    const bool showCore = key != "Settings" && hasConnection() && !scopedWorkspace && !reports;
    const bool showWorking = showsCurrentDevelopment();
    if (key == "Overview") heading_->setText(label("Development Overview", "Tổng quan phát triển"));
    const bool archive = key == "ArchivePlanning" || pinnedArchiveReader();
    refresh_->setVisible(archive || (showCore && key != "Progress"));
    source_->setVisible(!archive && showCore && key != "Progress" && !showWorking);
    status_->setVisible(!archive && showCore && key != "Progress" && !showWorking);
    overviewToolbar_->setVisible(showWorking);
    overviewSource_->setText(label("Working state", "Trạng thái hiện hành"));
    overviewHistory_->setText(label("History", "Lịch sử"));
    auto *history = overviewHistory_->menu();
    history->findChild<QAction *>("CommittedEvidence")->setText(label("Committed evidence", "Bằng chứng đã commit"));
    history->findChild<QAction *>("ArchiveHub")->setText(label("Archive", "Lưu trữ"));
    inspectorToggle_->setText(inspectorHidden_ ? label("Show details", "Hiện chi tiết") : label("Hide details", "Ẩn chi tiết"));
    taskOperations_->setText(label("Verification", "Kiểm chứng"));
    taskOperations_->setAccessibleName(label("Verification and evidence", "Kiểm chứng và bằng chứng"));
    const auto query = visibleQuery();
    const bool loading = refreshingVisibleQuery();
    if (key == "Continuity" && !connection_.fixture)
        updateCheckpointWorkspace(workspaces_.value(key), responses_.value(key), queryErrors_.value(key),
                                  activeQuery_ == key || requests_.contains(key), vietnamese_);
    if (key == "Rules" && !connection_.fixture)
        if (auto *workspace = workspaces_.value(key))
            static_cast<ReferenceLibrary *>(workspace)->updateCatalog(responses_.value(key), queryErrors_.value(key),
                activeQuery_ == key || requests_.contains(key), vietnamese_);
    refresh_->setText(loading ? label("Cancel refresh", "Hủy làm mới") : label("Refresh", "Làm mới"));
    refresh_->setToolTip(loading ? label("Cancel the current refresh (F5)", "Hủy lượt làm mới hiện tại (F5)")
                                 : label("Refresh the current view (F5)", "Làm mới màn hình hiện tại (F5)"));

    const auto reply = responses_.value(showWorking ? QStringLiteral("WorkingPlans") : key);
    const auto sections = reply.value("sections").toArray();
    QString revision = connection_.revision;
    if (connection_.fixture) {
        revision.clear();
        for (const auto &entry : sections) {
            const auto data = entry.toObject().value("data").toObject();
            revision = data.value("revision").toString(data.value("managementRevision").toString());
            if (!revision.isEmpty())
                break;
        }
    }
    const auto source = connection_.fixture ? label("ISOLATED FIXTURE", "FIXTURE CÔ LẬP")
                                            : label("Historical snapshot · read-only", "Snapshot lịch sử · chỉ đọc");
    if (key == "Continuity" && !connection_.fixture)
        source_->setText(label("Local checkpoint discovery", "Tìm checkpoint cục bộ"));
    else
        source_->setText(source + "   /   " + (revision.isEmpty() ? QStringLiteral("—") : revision));
    source_->setToolTip(connection_.repository + '\n' + revision);
    const auto date = QDateTime::fromString(reply.value("observedUtc").toString(), Qt::ISODateWithMs).toLocalTime();
    const auto time = date.isValid() ? date.toString("yyyy-MM-dd HH:mm:ss t") : reply.value("observedUtc").toString();
    QString message;
    const auto failure = queryErrors_.value(query);
    if (!failure.isEmpty() && !loading) {
        message = reply.isEmpty() ? failure : label("Stale observation", "Quan sát đã cũ") + "  ·  " + time + "  ·  " + failure;
    } else if (reply.isEmpty()) {
        const bool pending = !query.isEmpty() && (activeQuery_ == query || requests_.contains(query));
        message = pending ? label("Loading pinned sources…", "Đang tải nguồn đã ghim…")
                          : label("No observation available.", "Chưa có dữ liệu quan sát.");
    } else {
        message = label("Observed ", "Đã quan sát ") + time;
        if (loading) {
            message += label("  ·  Refreshing evidence", "  ·  Đang làm mới bằng chứng");
        } else if (sections.isEmpty()) {
            message += label("  ·  No records available", "  ·  Chưa có hồ sơ");
        } else {
            bool available = true;
            for (const auto &entry : sections) {
                const auto item = entry.toObject();
                if (key == "Evidence" && item.value("id") == "Evidence report" && item.value("availability") == "not-configured")
                    continue;
                available &= item.value("status") == "PASS";
            }
            if (!available)
                message += label("  ·  Some data is unavailable", "  ·  Một số dữ liệu chưa khả dụng");
        }
    }
    status_->setText(message);
    if (reports && !visibleActivity()) {
        if (auto *page = snapshotPages_.value(key)) updateQualityEvidenceHeader(page->widget());
    }
    if (showWorking) {
        QStringList provenance{label("Working plan ledger", "Sổ kế hoạch đang làm") + " · " + message};
        const auto runTime = overviewActivity_->observation().value("observedAt").toString();
        if (!runTime.isEmpty()) provenance.append(label("Local verification observed", "Đã quan sát kiểm chứng cục bộ") + " · " + runTime);
        provenance.append(label("Checkpoint discovery is scoped to the Testing workspace.",
                                "Checkpoint được tìm trong không gian làm việc Testing."));
        overviewSource_->setToolTip(provenance.join('\n'));
    }
}

void Dashboard::adaptLayout()
{
    int railWidth = width() < 960 ? 190 : 225;
    const auto metrics = navigation_->fontMetrics();
    const int chrome = navigation_->iconSize().width() + style()->pixelMetric(QStyle::PM_ScrollBarExtent) + 48;
    for (const auto &page : pages)
        railWidth = qMax(railWidth, metrics.horizontalAdvance(label(page.english, page.vietnamese)) + chrome);
    rail_->setFixedWidth(compact_ ? 66 : qMin(railWidth, width() / 3));
    const auto direction = width() - rail_->width() < 816 ? Qt::Vertical : Qt::Horizontal;
    if (recordsSplit_->orientation() != direction) {
        recordsSplit_->setOrientation(direction);
        recordsSplit_->setSizes(direction == Qt::Vertical ? QList<int>{230, 300} : QList<int>{590, 500});
    }
    recordCount_->setVisible(width() - rail_->width() >= 650);
    updateChrome();
}

void Dashboard::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (toast_ && toast_->isVisible()) positionToast();
    if (recordsSplit_)
        adaptLayout();
}

void Dashboard::showNotice(const QString &message, NoticeKind kind, const QString &route,
                           const QString &detail, bool record)
{
    if (message.isEmpty()) return;
    if (record && !queueNotification(message, route.isEmpty() ? pageKey() : route, detail)) return;
    const char *state = "information";
    auto title = label("Information", "Thông tin");
    switch (kind) {
    case NoticeKind::Information: break;
    case NoticeKind::Success: state = "success"; title = label("Success", "Thành công"); break;
    case NoticeKind::Warning: state = "warning"; title = label("Warning", "Cảnh báo"); break;
    case NoticeKind::Error: state = "error"; title = label("Error", "Lỗi"); break;
    }
    toast_->setProperty("severity", state);
    toast_->style()->unpolish(toast_);
    toast_->style()->polish(toast_);
    toastTitle_->setText(title);
    toastMessage_->setText(message.simplified().left(220));
    toastMessage_->setToolTip(message);
    toastClose_->setAccessibleName(label("Dismiss notification", "Đóng thông báo"));
    toastClose_->setToolTip(toastClose_->accessibleName());
    positionToast();
    toast_->show();
    toast_->raise();
    noticeTimer_.start(6000);
}

void Dashboard::positionToast()
{
    auto *parent = toast_->parentWidget();
    const int width = qBound(240, parent->width() - 36, 360);
    const int height = toast_->layout()->totalHeightForWidth(width);
    toast_->resize(width, height > 0 ? height : toast_->sizeHint().height());
    toast_->move(parent->width() - width - 18, heading_->geometry().bottom() + 14);
}

void Dashboard::applyAppearance()
{
    QFont font(appearance_.fontFamily.isEmpty() ? QStringLiteral("Segoe UI") : appearance_.fontFamily);
    font.setPointSize(fontSize_);
    setFont(font);
    if (overviewPage_) overviewPage_->setFont(font);
    if (tools_) {
        tools_->setFont(font);
        for (auto *widget : tools_->findChildren<QWidget *>())
            widget->setFont(font);
    }
    if (repositories_) {
        repositories_->setFont(font);
        repositories_->setInk(appearance_.effectiveForeground());
    }

    QHash<QString,QString> theme{
        {"canvas", light_ ? "#eef3f9" : "#101925"},
        {"panel", light_ ? "#ffffff" : "#182535"},
        {"soft", light_ ? "#f5f8fc" : "#1e2e41"},
        {"line", light_ ? "#d7e1ed" : "#34485d"},
        {"ink", light_ ? "#17263a" : "#e6eef9"},
        {"muted", light_ ? "#52657d" : "#acbed6"},
        {"accent", light_ ? "#135ec0" : "#76b8ff"},
        {"focus", light_ ? "#165abb" : "#92c9ff"},
        {"selection", light_ ? "#dcecff" : "#274765"},
        {"primary", light_ ? "#155cbc" : "#183f6c"},
        {"primaryHover", light_ ? "#124fa2" : "#23558b"},
        {"primaryPressed", light_ ? "#0e4189" : "#143758"},
        {"good", light_ ? "#166555" : "#80dac2"},
        {"warn", light_ ? "#855100" : "#ffd391"},
        {"bad", light_ ? "#a9313f" : "#ff9da8"},
    };
    if (appearance_.background.isValid()) {
        const auto base = appearance_.effectiveBackground();
        const auto ink = appearance_.effectiveForeground();
        const auto blend = [base](const QColor &toward, double fraction) {
            return QColor::fromRgbF(base.redF() * (1 - fraction) + toward.redF() * fraction,
                base.greenF() * (1 - fraction) + toward.greenF() * fraction,
                base.blueF() * (1 - fraction) + toward.blueF() * fraction);
        };
        theme["canvas"] = base.name();
        theme["panel"] = blend(ink, 0.04).name();
        theme["soft"] = blend(ink, 0.08).name();
        theme["line"] = blend(ink, 0.23).name();
        theme["selection"] = blend(appearance_.effectiveAccent(), 0.15).name();
        theme["muted"] = ink.name();
    }
    theme["ink"] = appearance_.effectiveForeground().name();
    theme["accent"] = appearance_.effectiveAccent().name();
    theme["focus"] = theme["accent"];
    // Chart paint colors must not inherit the softer selection fill from item views.
    setProperty("dashboardChartAccent", QColor(theme["accent"]));
    const QColor selection(theme["selection"]), ink(theme["ink"]);
    theme["selectionInk"] = DashboardColorContrast::contrastRatio(selection, ink) >= 4.5
        ? ink.name() : DashboardColorContrast::contrastingText(selection).name();
    setProperty("planningSelection", selection);
    setProperty("planningSelectionInk", QColor(theme["selectionInk"]));
    setProperty("planningPanel", QColor(theme["panel"]));
    setProperty("planningSoft", QColor(theme["soft"]));
    setProperty("planningDivider", QColor(theme["line"]));
    setProperty("planningMuted", QColor(theme["muted"]));
    setProperty("planningGood", QColor(theme["good"]));
    setProperty("planningWarn", QColor(theme["warn"]));
    setProperty("planningBad", QColor(theme["bad"]));
    theme["chevron"] = appearance_.effectiveBackground().lightness() >= 120 ? "light" : "dark";
    searchButton_->setIcon(navigationIcon(13, QColor(theme["ink"])));
    notificationButton_->setIcon(dashboardOutlineIcon(DashboardGlyph::Bell, QColor(theme["ink"])));
    refresh_->setIcon(dashboardOutlineIcon(DashboardGlyph::Refresh, QColor(theme["ink"])));
    overviewHistory_->setIcon(dashboardOutlineIcon(DashboardGlyph::Clock, QColor(theme["accent"])));
    const auto density = appearance_.density;
    theme["navigationTabHeight"] = density == DashboardAppearance::Density::Compact ? "38"
        : density == DashboardAppearance::Density::Comfortable ? "46" : "42";
    theme["controlPadding"] = density == DashboardAppearance::Density::Compact ? "3px 7px"
        : density == DashboardAppearance::Density::Comfortable ? "9px 12px" : "6px 9px";
    const auto relativeText = [this](double scale) {
        return QString::number(fontSize_ * scale, 'f', 2) + "pt";
    };
    theme["interfaceSize"] = relativeText(1.0);
    theme["secondaryActionSize"] = relativeText(0.9);
    const QFontMetrics interfaceMetrics(font);
    table_->verticalHeader()->setDefaultSectionSize(interfaceMetrics.lineSpacing() * 2 + 12);
    const auto rowLine = interfaceMetrics.height();
    theme["searchTitleSize"] = relativeText(1.2);
    theme["planRecordTitleSize"] = relativeText(1.6);
    theme["panelTitleSize"] = relativeText(1.275);
    theme["brandSize"] = relativeText(1.65);
    theme["headingSize"] = relativeText(2.175);
    theme["detailSize"] = QString::number(appearance_.detailSize) + "pt";
    theme["codeSize"] = QString::number(appearance_.codeSize) + "pt";
    QPalette colors = palette();
    colors.setColor(QPalette::Window, QColor(theme.value("canvas")));
    colors.setColor(QPalette::WindowText, QColor(theme.value("ink")));
    colors.setColor(QPalette::Base, QColor(theme.value("panel")));
    colors.setColor(QPalette::AlternateBase, QColor(theme.value("soft")));
    colors.setColor(QPalette::Text, QColor(theme.value("ink")));
    colors.setColor(QPalette::ButtonText, QColor(theme.value("ink")));
    colors.setColor(QPalette::Highlight, QColor(theme.value("accent")));
    colors.setColor(QPalette::HighlightedText, DashboardColorContrast::contrastingText(QColor(theme.value("accent"))));
    colors.setColor(QPalette::Button, QColor(theme.value("panel")));
    colors.setColor(QPalette::ToolTipBase, QColor(theme.value("panel")));
    colors.setColor(QPalette::ToolTipText, QColor(theme.value("ink")));
    colors.setColor(QPalette::Mid, QColor(theme.value("line")));
    setPalette(colors);

    QString style = QString::fromLatin1(R"(
        QMainWindow, QWidget#canvas, QScrollArea, QWidget#dashboardViewport, QWidget#dashboardContent,
        QWidget#dashboardSettings, QWidget#progressView,
        QWidget#referenceLibrary { background: @canvas@; }
        QWidget { color: @ink@; font-size: @interfaceSize@; }
        QAbstractItemView { outline: 0; }
        QAbstractItemView::item { border: 1px solid transparent; }
        QListView::item:focus { border-color: @focus@; }
        QFrame#rail { background: #0c203a; }
        QWidget#workspaceSearchPanel { background: @panel@; border: 1px solid @line@; border-radius: 12px; }
        QWidget#planningScrollSurface, QScrollArea#benchmarkMeasurementsScroll,
        QWidget#benchmarkMeasurementsViewport { background: @panel@; }
        QFrame#benchmarkMetric {
            background: @soft@; border: 1px solid @line@; border-radius: 8px;
        }
        QDialog#planGitDialog { background: @canvas@; }
        QFrame#planningSyncCard {
            background: @panel@; border: 1px solid @line@; border-radius: 8px;
        }
        QLabel#planningSyncStatus, QLabel#planningSyncCount { font-weight: 650; color: @ink@; }
        QLabel#planningSyncBlockers { background: @soft@; color: @warn@; padding: 8px; border-radius: 8px; }
        QWidget#planDetailView QToolButton {
            background: @panel@; color: @ink@; border: 1px solid @line@; border-radius: 6px;
            padding: @controlPadding@;
        }
        QWidget#planDetailView QToolButton:hover { background: @selection@; }
        QWidget#planDetailView QToolButton:checked { background: @soft@; }
        QWidget#planDetailView QToolButton:focus { border-color: @focus@; }

        QTreeWidget#planGroupedList {
            background: @panel@; border: 1px solid @line@; border-radius: 6px;
            selection-background-color: @selection@; selection-color: @selectionInk@; show-decoration-selected: 1;
        }
        QTreeWidget#planGroupedList::item { border: 0; border-bottom: 1px solid @line@; }
        QTreeWidget#planGroupedList::item:selected { background: @selection@; color: @selectionInk@; }
        QListWidget#checkpointList, QScrollArea#checkpointDetail {
            background: @panel@; color: @ink@; border: 1px solid @line@; border-radius: 8px;
        }
        QWidget#checkpointDetailSurface { background: @panel@; }
        QListWidget#checkpointList::item { padding: 8px 6px; border: 0; border-bottom: 1px solid @line@; }
        QListWidget#checkpointList::item:hover { background: @soft@; }
        QListWidget#checkpointList::item:selected { background: @selection@; color: @selectionInk@; }
        QTreeWidget#referenceTree, QFrame#referenceReaderPanel, QWidget[dashboardSurface="true"] {
            background: @panel@; color: @ink@; border: 1px solid @line@; border-radius: 8px;
        }
        QTreeWidget#referenceTree::item { padding: 5px 4px; border: 0; }
        QTreeWidget#referenceTree::item:hover { background: @soft@; }
        QTreeWidget#referenceTree::item:selected { background: @selection@; color: @selectionInk@; }
        QTextBrowser#referenceMarkdown { background: @panel@; color: @ink@; border: 0; }
        QLabel#referenceCatalogStatus, QLabel#referenceReaderStatus { color: @muted@; }
        QLabel#referenceDocumentTitle { color: @ink@; font-size: @panelTitleSize@; font-weight: 650; }
        QPushButton#referenceEnglish:checked, QPushButton#referenceVietnamese:checked {
            background: @selection@; color: @selectionInk@; border-color: @accent@;
        }
        QFrame#progressDetails, QListWidget#progressUpdates {
            background: @panel@; border: 1px solid @line@; border-radius: 8px;
        }
        QWidget#progressDetailSurface, QScrollArea#progressDetailScroll { background: @panel@; }
        QFrame#progressDivider { background: @line@; border: 0; }
        QLabel#progressReportedStatus {
            background: @selection@; color: @selectionInk@; border-radius: 6px; padding: 3px 7px;
        }
        QLabel#progressCurrentStatus { color: @muted@; }
        QWidget#progressEvidenceContent { background: @soft@; border: 1px solid @line@; border-radius: 6px; }
        QToolButton#progressEvidenceToggle:hover { color: @accent@; }
        QPushButton#planBack {
            qproperty-icon: url(:/cirnet/icons/chevron-left-@chevron@.svg);
            qproperty-iconSize: 18px 18px;
        }
        QLabel#progressSection, QLabel#progressFieldLabel { color: @ink@; font-weight: 650; }
        QListWidget#progressUpdates { color: @ink@; }
        QToolButton#progressEvidenceToggle, QToolButton#progressTechnical, QToolButton#checkpointTechnical,
        QToolButton#qualityEvidenceTechnical,
        QToolButton#referenceTechnical {
            background: @soft@; border: 1px solid @line@; border-radius: 6px; padding: 5px 8px;
        }
        QToolButton#progressEvidenceToggle:focus, QToolButton#progressTechnical:focus,
        QToolButton#checkpointTechnical:focus, QToolButton#referenceTechnical:focus,
        QToolButton#qualityEvidenceTechnical:focus { border-color: @focus@; }
        QWidget#planDetailView { background: @panel@; border: 1px solid @line@; border-radius: 9px; }
        QWidget#planDetailView QLabel#planRecordTitle { font-size: @planRecordTitleSize@; font-weight: 720; }
        QWidget#planDetailView QLabel#planRecordSectionTitle { font-size: @panelTitleSize@; font-weight: 660; }
        QWidget#planDetailView QFrame#planRecordSection {
            background: @panel@; border: 1px solid @line@; border-radius: 8px;
        }
        QWidget#planDetailView QLabel#planChildTitle { font-weight: 650; }
        QWidget#planDetailView QLabel#planChildRepository { color: @muted@; }
        QWidget#planDetailView QLabel#planRecordBadge {
            background: @soft@; border-radius: 8px; padding: 2px 8px; font-size: @secondaryActionSize@;
        }
        QWidget#planDetailView QLabel#planRecordBadge[tone="good"] { color: @good@; }
        QWidget#planDetailView QLabel#planRecordBadge[tone="warning"] { color: @warn@; }
        QWidget#planDetailView QLabel#planRecordBadge[tone="bad"] { color: @bad@; }
        QWidget#planDetailView QLabel#planRecordBadge[tone="active"] { color: @accent@; }
        QWidget#planDetailView QPushButton#planBack, QWidget#planDetailView QPushButton#planBackToList,
        QWidget#planDetailView QPushButton#planBreadcrumbAncestor, QWidget#planDetailView QPushButton#planRelatedRecord,
        QWidget#planDetailView QPushButton#planProgressLink, QWidget#planDetailView QPushButton#planViewAllChildren {
            color: @accent@; background: transparent; border: 1px solid transparent; padding: 4px 6px;
        }
        QWidget#planDetailView QPushButton#planRelatedRecord { text-align: left; color: @ink@; font-weight: 650; }
        QWidget#planDetailView QPushButton:hover { background: @soft@; }
        QWidget#planDetailView QPushButton:focus { border-color: @focus@; }
        QWidget#planDetailView QPushButton#planRelatedRecord[childRow="true"] { border-bottom: 1px solid @line@; }
        QWidget#planDetailView QPushButton#planRelatedRecord[childRow="true"]:focus { border-color: @focus@; }
        QTabWidget#planDetailTabs::pane { border: 0; border-top: 1px solid @line@; }
        QLabel#planDetailLabel { font-weight: 650; }
        QPushButton[planTypeCard="true"] { min-height: 38px; }
        QPushButton[planTypeCard="true"]:checked { background: @selection@; border-color: @focus@; }
        QLabel#planDetailValue { padding-bottom: 7px; }
        QLabel#workspaceSearchTitle { font-weight: 700; font-size: @searchTitleSize@; }
        QLineEdit#workspaceSearchInput { background: @soft@; min-height: 23px; padding: 6px 12px; }
        QPushButton#workspaceSearchClose { color: @muted@; background: @soft@; }
        QListWidget#workspaceSearchResults { background: @panel@; outline: 0; border: 0;
            selection-background-color: @selection@; selection-color: @ink@; }
        QListWidget#workspaceSearchResults::item { border-radius: 6px; }
        QListWidget#workspaceSearchResults::item:hover { background: @soft@; }
        QListWidget#workspaceSearchResults::item:selected { background: @selection@; }
        /* Search results draw their focus ring in the item delegate. */
        QListWidget#workspaceSearchResults::item:focus { border-color: transparent; }
        QLabel#workspaceSearchFeedback { color: @muted@; padding: 4px 1px; }
        QPushButton#workspaceSearch { padding-left: 11px; padding-right: 12px; }
        QLabel#brand { color: #48e5f5; font-size: @brandSize@; font-weight: 800; padding-left: 7px; }
        QListWidget#navigation { background: #0c203a; border: 0; outline: 0; }
        QListWidget#navigation::item {
            color: #e6f0fc; min-height: 35px; padding: 3px 6px; border: 1px solid transparent; border-radius: 7px;
        }
        QListWidget#navigation::item:hover { background: #1e3b61; }
        QListWidget#navigation::item:selected { background: #135ec0; color: #ffffff; }
        QListWidget#navigation::item:focus { border-color: #8fe6f8; }
        QPushButton#collapse { background: #1b3859; color: #e6f0fc; border: 1px solid #355579; }
        QPushButton#collapse:hover { background: #245589; }
        QLabel#heading { font-size: @headingSize@; font-weight: 760; }
        QLabel#source, QLabel#availability, QLabel#meta, QLabel#statLabel, QLabel[muted="true"] { color: @muted@; }
        QLabel#notice { background: @soft@; border: 1px solid @line@; border-radius: 6px; padding: 6px 9px; }
        QFrame#workspaceToast { background: @panel@; border: 1px solid @line@; border-left: 4px solid @accent@; border-radius: 9px; }
        QFrame#workspaceToast[severity="success"] { border-left-color: #188673; }
        QFrame#workspaceToast[severity="warning"] { border-left-color: #bb7a25; }
        QFrame#workspaceToast[severity="error"] { border-left-color: #d15668; }
        QLabel#workspaceToastTitle { font-weight: 700; }
        QPushButton#workspaceToastClose { border: 0; padding: 0 6px; min-height: 22px; font-size: @panelTitleSize@; }
        QLabel#panelTitle { font-size: @panelTitleSize@; font-weight: 710; }
        QLabel#metric { font-size: @headingSize@; font-weight: 760; }
        QFrame#panel { background: @panel@; border: 1px solid @line@; border-radius: 11px; }
        QLabel#overviewPanelTitle { color: @ink@; font-size: @panelTitleSize@; font-weight: 750; }
        QLabel#overviewActionTitle { color: @ink@; font-weight: 670; }
        QLabel#overviewKpiTitle { color: @muted@; font-weight: 650; }
        QPushButton#overviewQualityAction { font-weight: 650; }
        QLabel#overviewLink { color: @accent@; font-weight: 650; }
        QLabel#overviewUpdated, QLabel#overviewSourceDetails { color: @muted@; }
        QToolButton#overviewCoverage { background: @soft@; color: @accent@; border: 1px solid @line@;
            border-radius: 7px; padding: 4px 8px; }
        QToolButton#overviewCoverage:focus { border-color: @focus@; }
        QLabel#overviewWorkingState { background: @panel@; color: @muted@; border: 1px solid @line@;
            border-radius: 7px; padding: 5px 9px; }
)") + QString::fromLatin1(R"(        QLabel#overviewMetric, QLabel#overviewProgressMetric { font-size: @headingSize@; font-weight: 760; }
        QLabel#overviewProgressMetric { color: @accent@; }
        QFrame#overviewRule { background: @line@; border: 0; }
        QLabel#overviewStatusBadge { background: @soft@; padding: 4px 9px; border-radius: 7px; }
        QLabel#overviewStatusBadge[severity="positive"] { color: @good@; }
        QLabel#overviewStatusBadge[severity="warning"] { color: @warn@; }
        QLabel#overviewStatusBadge[severity="critical"] { color: @bad@; }
        QWidget#toolsWorkspace QLabel[toolsHeading="true"] {
            color: @accent@; font-weight: 650; padding: 6px 0;
        }
        QWidget#toolsWorkspace QLabel#toolName { color: @ink@; font-size: @panelTitleSize@; }
        QWidget#toolsWorkspace QLabel#profileReview { padding: 10px; }
        QWidget#toolsWorkspace QLabel#environmentSummary { background: @soft@; border-radius: 8px; }
        QWidget#toolsWorkspace QLabel#toolState, QWidget#toolsWorkspace QLabel#productProfileStatus {
            background: @soft@; border-radius: 7px; padding: 10px;
        }
        QWidget#toolsWorkspace QLabel#toolScanStatus {
            color: @muted@; padding: 2px 6px;
        }
        QScrollArea[dashboardSurface="true"] > QWidget > QWidget { background: @panel@; }
        QToolButton[dashboardDisclosure="true"] {
            text-align: left; color: @ink@; background: @soft@;
            border: 1px solid @line@; border-radius: 7px; padding: @controlPadding@;
        }
        QToolButton[dashboardDisclosure="true"]:hover, QToolButton[dashboardDisclosure="true"]:checked {
            background: @selection@;
        }
        QToolButton[dashboardDisclosure="true"]:focus { border-color: @focus@; }
        QLabel[statusChip] {
            background: @panel@; border: 1px solid @line@; border-radius: 8px;
            font-weight: 650; padding: 5px 10px;
        }
        QLabel[statusChip="positive"] { color: @good@; }
        QLabel[statusChip="warning"] { color: @warn@; }
        QLabel#badge { color: @muted@; background: @soft@; border-radius: 6px; padding: 3px 7px; }
        QLabel#badge[severity="positive"] { color: @good@; }
        QLabel#badge[severity="warning"] { color: @warn@; }
        QLabel#badge[severity="critical"] { color: @bad@; }
        QListWidget#qualityComparisonList,
        QScrollArea#qualityEvidenceDetail, QWidget#qualityEvidenceSurface {
            background: @panel@; border: 0;
        }
        QFrame#qualityEvidenceApplicability { background: @soft@; border: 1px solid @line@; border-radius: 7px; }
        QListWidget#qualityComparisonList::item {
            border: 0; border-left: 3px solid transparent; border-bottom: 1px solid @line@;
        }
        QListWidget#qualityComparisonList::item:hover { background: @soft@; }
        QListWidget#qualityComparisonList::item:selected {
            background: @selection@; border-left-color: @accent@;
        }
        QSplitter::handle { background: transparent; }
        QRubberBand { background: @selection@; border: 1px solid @accent@; }
        QLineEdit, QComboBox, QPushButton, QToolButton#settingsAdvanced, QToolButton#planningGitDetails,
        QToolButton#verificationConfiguration, QToolButton#benchmarkTechnicalDetails, QMenu {
            background: @panel@; border: 1px solid @line@; border-radius: 7px; padding: @controlPadding@;
        }
        QComboBox { padding-right: 30px; min-height: 18px; combobox-popup: 0; }
        QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right;
            width: 27px; border: 0; background: transparent; }
        QComboBox::down-arrow, QHeaderView::down-arrow {
            image: url(:/cirnet/icons/chevron-@chevron@.svg); width: 12px; height: 8px;
        }
        QHeaderView::up-arrow, QHeaderView::down-arrow {
            subcontrol-origin: border; subcontrol-position: center right; right: 9px;
            width: 12px; height: 8px;
        }
        QHeaderView::up-arrow { image: url(:/cirnet/icons/chevron-up-@chevron@.svg); }
        QMenu { icon-size: 16px; }
        QMenu::item { padding: 6px 26px 6px 25px; border-radius: 5px; }
        QMenu::right-arrow { image: url(:/cirnet/icons/chevron-right-@chevron@.svg); width: 8px; height: 12px; }
        QMenu::left-arrow { image: url(:/cirnet/icons/chevron-left-@chevron@.svg); width: 8px; height: 12px; }
        QComboBox QAbstractItemView {
            background-color: @panel@; color: @ink@; border: 1px solid @line@;
            selection-background-color: @selection@; selection-color: @selectionInk@;
        }
        QComboBox QAbstractItemView::item { padding: 4px 7px; min-height: 18px; }
        QComboBox QAbstractItemView::item:hover, QComboBox QAbstractItemView::item:selected {
            background-color: @selection@; color: @selectionInk@; border-color: @selection@;
        }
        QMenu::item:selected { background-color: @selection@; color: @selectionInk@; }
        QFrame#revisionPickerPopup, QFrame#revisionPickerPopup QListView {
            background: @panel@; color: @ink@; border: 1px solid @line@; border-radius: 7px;
        }
        QToolButton[revisionPickerControl="true"] {
            background: @panel@; color: @ink@; border: 1px solid @line@; border-radius: 7px;
            padding: @controlPadding@;
        }
        QToolButton[revisionPickerControl="true"]:hover { background: @selection@; }
        QToolButton[revisionPickerControl="true"]:focus { border-color: @focus@; }
        QFrame#revisionPickerPopup QListView::item { padding: 5px 7px; }
        QFrame#revisionPickerPopup QListView::item:hover, QFrame#revisionPickerPopup QListView::item:selected {
            background: @selection@; color: @selectionInk@;
        }
        QToolTip { background-color: @panel@; color: @ink@; border: 1px solid @line@; padding: 5px; }
        QFrame#panelDivider { color: @line@; }
        QPushButton#settingsColorDefault {
            color: @muted@; background: transparent; border: 1px solid transparent;
            border-radius: 8px; padding: 5px 8px; font-size: @secondaryActionSize@;
        }
        QPushButton#settingsColorDefault:hover { color: @ink@; background: @soft@; }
        QPushButton#settingsColorDefault:pressed { color: @ink@; background: @selection@; }
        QPushButton#settingsColorDefault:focus { border-color: @focus@; }
        QLineEdit { min-height: 19px; }
        QPushButton { min-height: 17px; }
        QWidget#benchmarkWorkspace QToolButton#verificationConfiguration,
        QToolButton#benchmarkTechnicalDetails { min-height: 17px; }
        QWidget#benchmarkWorkspace QToolButton#verificationConfiguration:hover,
        QToolButton#benchmarkTechnicalDetails:hover { background: @selection@; }
        QWidget#benchmarkWorkspace QToolButton#verificationConfiguration:checked,
        QToolButton#benchmarkTechnicalDetails:checked { background: @soft@; }
        QWidget#benchmarkWorkspace QToolButton#verificationConfiguration:focus,
        QToolButton#benchmarkTechnicalDetails:focus { border-color: @focus@; }
        QWidget#benchmarkWorkspace QPushButton[primary="true"]:enabled:hover { background: @primaryHover@; }
        QWidget#benchmarkWorkspace QPushButton[primary="true"]:enabled:pressed { background: @primaryPressed@; }
        QPushButton:hover, QToolButton#settingsAdvanced:hover, QToolButton#planningGitDetails:hover, QMenu::item:selected { background: @selection@; }
        QPushButton[primary="true"] { background: @primary@; color: #ffffff; border-color: @primary@; font-weight: 650; }
        QPushButton[primary="true"]:hover { background: #286fc2; }
        QPushButton#textAction, QPushButton[textAction="true"] { color: @accent@; background: transparent; border-color: transparent; padding: 3px 5px; }
        QPushButton#textAction:hover, QPushButton[textAction="true"]:hover { background: @selection@; }
        QPushButton:checked { border-color: @focus@; background: @selection@; }
        QPushButton:disabled, QPushButton[primary="true"]:disabled, QComboBox:disabled {
            color: @muted@; background: @soft@; border-color: @line@;
        }
        QLineEdit:focus, QComboBox:focus, QPushButton:focus, QToolButton#settingsAdvanced:focus, QToolButton#planningGitDetails:focus { border: 1px solid @focus@; }
)") + QString::fromLatin1(R"(        QTableView, QTreeWidget#roadmapTree, QListWidget#documents, QListWidget#planningPendingRecords {
            background: @panel@; border: 1px solid @line@; border-radius: 9px;
            selection-background-color: @selection@; selection-color: @ink@;
        }
        QListWidget#documents { show-decoration-selected: 1; }
        QListWidget#testingCheckList, QTableWidget#testingReportsTable, QTreeWidget#verificationResultTree,
        QTreeWidget#benchmarkCommandPreview, QTableView#repositoryTable {
            background: @panel@; alternate-background-color: @soft@; color: @ink@;
            border: 1px solid @line@; border-radius: 7px;
            selection-background-color: @selection@; selection-color: @ink@;
        }
        QListWidget#testingCheckList::item:selected { background: @selection@; color: @ink@; }
        QListWidget#testingCheckList::item:focus { border: 1px solid @focus@; }
        QListWidget#documents::item { min-height: 37px; padding: 2px 9px; }
        QListWidget#documents::item:focus, QListWidget#planningPendingRecords::item:focus {
            border: 1px solid @focus@;
        }
        QListWidget#planningPendingRecords::item { min-height: 28px; padding: 2px 7px; }
        QTreeWidget#benchmarkCommandPreview::item { padding: 4px 8px; }
        QTreeWidget#benchmarkCommandPreview::item:selected { background: @selection@; color: @ink@; }
        QTableView::item { padding-left: 7px; border-bottom: 1px solid @line@; }
        QTableView::item:hover:!selected { background: @soft@; }
        QHeaderView::section:horizontal:hover { background: @selection@; }
        QTableView::item:selected, QTreeWidget#roadmapTree::item:selected, QListWidget#documents::item:selected {
            background: @selection@; color: @ink@;
        }
        QHeaderView::section { background: @soft@; border: 0; padding: 8px; font-weight: 650; }
        QHeaderView { background: @soft@; }
        QHeaderView::section:horizontal { border-right: 1px solid @line@; border-bottom: 1px solid @line@; }
        QHeaderView::section:horizontal:checked { padding-right: 28px; }
        QWidget#dashboardColumnGuide { background-color: @accent@; }
        QTextBrowser { background: @panel@; border: 0; selection-background-color: @selection@; selection-color: @ink@; }
        QDialog { background: @panel@; }
        QDialog#progressDateRange QLabel#progressDateLabel { color: @ink@; font-weight: 650; }
        QDialog#progressDateRange QLabel#progressDateError { color: @bad@; }
        QLabel#activityDateRangeError { color: @bad@; }
        QDateEdit[dashboardRangeDate="true"] {
            background: @soft@; color: @ink@; border: 1px solid @line@; border-radius: 7px;
            padding: 6px 33px 6px 10px; min-height: 20px;
            selection-background-color: @selection@; selection-color: @selectionInk@;
        }
        QDateEdit[dashboardRangeDate="true"]:focus { border-color: @focus@; }
        QDateEdit[dashboardRangeDate="true"]::drop-down {
            subcontrol-origin: padding; subcontrol-position: top right; width: 31px; border: 0;
        }
        QDateEdit[dashboardRangeDate="true"]::down-arrow {
            image: url(:/cirnet/icons/chevron-@chevron@.svg); width: 12px; height: 8px;
        }
        QCalendarWidget[dashboardRangeCalendar="true"] { background: @panel@; }
        QCalendarWidget[dashboardRangeCalendar="true"] QWidget#qt_calendar_navigationbar { background: @soft@; }
        QCalendarWidget[dashboardRangeCalendar="true"] QToolButton {
            color: @ink@; background: transparent; border: 1px solid transparent;
            border-radius: 5px; padding: 4px; font-weight: 650;
        }
        QCalendarWidget[dashboardRangeCalendar="true"] QToolButton:hover { background: @selection@; }
        QCalendarWidget[dashboardRangeCalendar="true"] QToolButton:focus { border-color: @focus@; }
        QCalendarWidget[dashboardRangeCalendar="true"] QToolButton#qt_calendar_prevmonth {
            qproperty-icon: url(:/cirnet/icons/chevron-left-@chevron@.svg);
        }
        QCalendarWidget[dashboardRangeCalendar="true"] QToolButton#qt_calendar_nextmonth {
            qproperty-icon: url(:/cirnet/icons/chevron-right-@chevron@.svg);
        }
        QCalendarWidget[dashboardRangeCalendar="true"] QAbstractItemView {
            background: @panel@; alternate-background-color: @soft@; color: @ink@;
            selection-background-color: @selection@; selection-color: @selectionInk@; border: 0;
        }
        QDialog#settingsColorPicker QLabel[colorPickerLabel="true"] { font-weight: 600; }
        QLineEdit#settingsColorHex, QPushButton#settingsColorApply, QPushButton#settingsColorCancel {
            border-radius: 8px; padding: 6px 10px; font-weight: 600;
        }
        QLineEdit#settingsColorHex, QPushButton#settingsColorCancel { background: @soft@; }
        QLineEdit#settingsColorHex:hover, QPushButton#settingsColorCancel:hover { background: @selection@; }
        QPushButton#settingsColorCancel:pressed { background: @selection@; border-color: @focus@; }
        QLineEdit#settingsColorHex:focus { background: @panel@; border-color: @focus@; }
        QPushButton#settingsColorApply:enabled:hover { background: @primaryHover@; border-color: @primaryHover@; }
        QPushButton#settingsColorApply:enabled:pressed { background: @primaryPressed@; border-color: @primaryPressed@; }
        QPushButton#settingsColorApply:enabled:focus { border-color: @focus@; }
        QPushButton#settingsColorApply:disabled { background: @soft@; color: @muted@; border-color: @line@; }
        QPlainTextEdit, QTabWidget::pane { background: @panel@; border: 1px solid @line@; border-radius: 7px; }
        DashboardTabWidget::pane { background: @canvas@; border: 0; }
        QMessageBox QPushButton[destructive="true"]:enabled { color: @bad@; border-color: @bad@; }
        QProgressBar { background: @soft@; border: 1px solid @line@; border-radius: 5px;
            text-align: center; min-height: 18px; }
        QProgressBar::chunk { background: @selection@; border-radius: 4px; }
        QTextBrowser { font-size: @detailSize@; }
        QPlainTextEdit[dashboardCode="true"] { font-size: @codeSize@; }
        QPlainTextEdit { padding: 6px; selection-background-color: @selection@; selection-color: @ink@; }
        QTabBar::tab { color: @muted@; background: transparent; border: 0;
            border-bottom: 2px solid transparent; padding: 7px 13px; }
        QTabBar::tab:hover { color: @ink@; background: @soft@; }
        QTabBar::tab:selected { color: @ink@; border-bottom-color: @accent@; font-weight: 650; }
        QTabBar::tab:focus { background: @selection@; }
        DashboardTabBar {
            qproperty-densityHeight: @navigationTabHeight@;
            qproperty-surfaceFill: @soft@;
            qproperty-dividerInk: @line@;
            qproperty-accentInk: @accent@;
            qproperty-mutedInk: @muted@;
            qproperty-hoverFill: @selection@;
        }
        DashboardTabBar QToolButton { background: transparent; border: 1px solid transparent; }
        DashboardTabBar QToolButton:hover:enabled { background: @selection@; border-radius: 5px; }
        DashboardTabBar QToolButton:focus { border-color: @focus@; }
        QTabBar QToolButton::left-arrow {
            image: url(:/cirnet/icons/chevron-left-@chevron@.svg); width: 12px; height: 12px;
        }
        QTabBar QToolButton::right-arrow {
            image: url(:/cirnet/icons/chevron-right-@chevron@.svg); width: 12px; height: 12px;
        }
        QWidget#activityReportViewer QLabel#activityReportTitle { font-size: @planRecordTitleSize@; font-weight: 720; }
        QScrollBar:horizontal { height: 10px; background: transparent; margin: 0; }
        QScrollBar::handle:horizontal { background: @line@; min-width: 30px; border-radius: 5px; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }
        QScrollBar:vertical { width: 13px; background: transparent; margin: 0; }
        QScrollBar::handle:vertical {
            background: @muted@; min-height: 24px; border-radius: 2px; margin: 0 4px;
        }
        QScrollBar::handle:vertical:hover, QScrollBar::handle:vertical:pressed {
            background: @muted@; border-radius: 4px; margin: 0 2px;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
    )");
    for (auto it = theme.cbegin(); it != theme.cend(); ++it)
        style.replace("@" + it.key() + "@", it.value());
    setStyleSheet(style);
    for (auto *control : QList<QWidget *>{rail_, navigation_, brand_, heading_, overviewToolbar_, overviewRepository_,
                                        overviewSource_, overviewHistory_, overviewCoverage_, overviewUpdated_, overviewDetails_,
                                        searchButton_, notificationButton_, refresh_})
        control->setFont(font);
    adaptLayout();
    renderedOverview_.reset();
    if (showsCurrentDevelopment()) renderPage();
}
