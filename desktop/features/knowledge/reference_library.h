#pragma once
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

namespace {
inline QJsonValue payload(const QJsonObject &section)
{
    const auto data = section.value("data");
    const auto object = data.toObject();
    return object.contains("schemaVersion") && object.contains("result") ? object.value("result") : data;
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

}
