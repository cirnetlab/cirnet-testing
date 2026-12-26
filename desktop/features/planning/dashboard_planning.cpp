#include "workflow_controls.h"

namespace {
class PlanScopeEditor final : public QWidget {
public:
    PlanScopeEditor(const Copy &copy, QSettings &preferences, QWidget *parent) : QWidget(parent)
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *scopeSection = disclosure(layout, copy("Scope && requirements", "Phạm vi và yêu cầu"), "planScopeDisclosure");
        auto *criteriaSection = disclosure(layout, copy("Acceptance criteria", "Tiêu chí nghiệm thu"), "planCriteriaDisclosure");
        advanced_ = disclosure(layout, copy("Advanced options", "Tùy chọn nâng cao"), "planAdvancedDisclosure");
        auto *form = new QFormLayout;
        auto *extra = new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        extra->setRowWrapPolicy(QFormLayout::WrapLongRows);
        scope_ = new DashboardComboBox;
        scope_->setObjectName("planScope");
        scope_->addItem(copy("Organization", "Tổ chức"), "organization");
        scope_->addItem(copy("Repository", "Kho mã"), "repository");
        form->addRow(copy("Scope", "Phạm vi"), scope_);
        connect(scope_, &QComboBox::currentIndexChanged, this, [this] { notify(); });
        const Fields fields{{"repository", copy("Repository name", "Tên kho mã")},
            {"revision", copy("Exact revision", "Revision đầy đủ")}, {"priority", copy("Priority", "Ưu tiên")},
            {"checkpointKey", copy("Checkpoint key", "Khóa checkpoint")},
            {"specificationPath", copy("Specification path", "Đường dẫn đặc tả")}};
        for (const auto &[key, title] : fields) {
            auto *field = new QLineEdit;
            field->setObjectName("planField-" + key);
            auto *target = key == "repository" || key == "revision" ? form : extra;
            target->addRow(title, field);
            if (target == form) repositoryFields_.append({field, form->labelForField(field)});
            lines_.insert(key, field);
            connect(field, &QLineEdit::textChanged, this, [this] { notify(); });
        }
        const Fields lists{{"paths", copy("Implementation paths", "Đường dẫn triển khai")},
            {"dependencies", copy("Dependency IDs", "ID phụ thuộc")}, {"references", copy("Reference files", "Tệp tham chiếu")},
            {"specification", copy("Specification", "Đặc tả")}};
        for (const auto &[key, title] : lists) {
            auto *field = textArea(false, "", key == "specification");
            field->setObjectName("planField-" + key);
            field->setMaximumHeight(86);
            if (key != "specification")
                field->setPlaceholderText(copy("One per line", "Mỗi mục một dòng"));
            areas_.insert(key, field);
            auto *target = key == "paths" ? form : extra;
            target->addRow(title, field);
            if (target == form) repositoryFields_.append({field, form->labelForField(field)});
            connect(field, &QPlainTextEdit::textChanged, this, [this] { notify(); });
        }
        scopeSection->addLayout(form);
        advanced_->addLayout(extra);
        const auto updateScope = [this] {
            const bool repository = scope_->currentData() == "repository";
            for (auto *field : std::as_const(repositoryFields_)) field->setVisible(repository);
        };
        connect(scope_, &QComboBox::currentIndexChanged, this, updateScope);
        updateScope();
        const auto makeTable = [this, &copy, &preferences](QVBoxLayout *layout, const QString &name, const QString &title, const QStringList &headers) {
            layout->addWidget(caption(title, "panelTitle"));
            auto *table = new QTableWidget(0, headers.size());
            enableDashboardOverlayScrollBar(table);
            table->setObjectName(name);
            table->setAccessibleName(title);
            table->setMinimumHeight(130);
            layout->addWidget(table);
            table->setHorizontalHeaderLabels(headers);
            auto *header = table->horizontalHeader();
            header->setSectionsClickable(true);
            for (int column = 0; column < headers.size(); ++column)
                table->horizontalHeaderItem(column)->setToolTip(headers.at(column));
            new DashboardColumns(table, preferences, "workspace/columns/" + name, {45, 300, 175});
            auto *actions = new DashboardControlRow;
            auto *add = button(actions, copy("Add row", "Thêm dòng"), "");
            auto *remove = button(actions, copy("Remove selected row", "Xóa dòng đã chọn"), "");
            actions->addStretch();
            layout->addLayout(actions);
            connect(add, &QPushButton::clicked, table, [this, table] {
                const auto row = table->rowCount();
                table->insertRow(row);
                auto *item = new QTableWidgetItem;
                table->setItem(row, 0, item);
                table->editItem(item);
                notify();
            });
            connect(remove, &QPushButton::clicked, table, [this, table] {
                if (const int row = table->currentRow(); row >= 0) {
                    table->removeRow(row);
                    notify();
                }
            });
            connect(table, &QTableWidget::itemChanged, this, [this] { notify(); });
            return table;
        };
        requirements_ = makeTable(scopeSection, "planRequirements", copy("Requirements", "Yêu cầu"),
                                  {"ID", copy("Requirement", "Nội dung yêu cầu")});
        criteriaSection->addWidget(caption(copy("Blank references inherit the plan references. Enter [] if this criterion uses none.",
            "Để trống để dùng tham chiếu chung của kế hoạch. Nhập [] nếu tiêu chí không dùng tệp tham chiếu.")));
        criteria_ = makeTable(criteriaSection, "planCriteria", copy("Acceptance criteria", "Tiêu chí nghiệm thu"),
                             {"ID", copy("Criterion", "Nội dung tiêu chí"), copy("Requirement IDs (comma separated)", "ID yêu cầu (phân cách bằng dấu phẩy)"),
                              copy("Evidence references (JSON array)", "Tham chiếu bằng chứng (mảng JSON)")});
    }

    void load(const QJsonObject &record)
    {
        scope_->setCurrentIndex(qMax(0, scope_->findData(record.value("scope").toString())));
        for (auto i = lines_.cbegin(); i != lines_.cend(); ++i) i.value()->setText(record.value(i.key()).toString());
        for (auto i = areas_.cbegin(); i != areas_.cend(); ++i) {
            const auto value = record.value(i.key());
            QStringList items;
            for (const auto &entry : value.toArray()) items << entry.toString();
            i.value()->setPlainText(value.isArray() ? items.join('\n') : value.toString());
        }
        loadRows(requirements_, record.value("requirements").toArray());
        loadRows(criteria_, record.value("acceptanceCriteria").toArray());
    }

    QJsonObject value() const
    {
        QJsonObject result{{"scope", scope_->currentData().toString()}};
        for (auto i = lines_.cbegin(); i != lines_.cend(); ++i)
            if (!i.value()->text().trimmed().isEmpty()) result.insert(i.key(), i.value()->text().trimmed());
        for (auto i = areas_.cbegin(); i != areas_.cend(); ++i) {
            const auto value = i.value()->toPlainText();
            if (i.key() == "specification") result.insert(i.key(), value);
            else result.insert(i.key(), items(value, '\n'));
        }
        result.insert("requirements", rows(requirements_));
        result.insert("acceptanceCriteria", rows(criteria_));
        if (scope_->currentData() == "organization") {
            result.remove("repository");
            result.remove("revision");
            result.remove("paths");
        }
        return result;
    }

    QVBoxLayout *advancedOptions() const { return advanced_; }
    std::function<void()> changed;

private:
    void notify() { if (changed) changed(); }

    static QJsonArray items(const QString &value, QChar separator)
    {
        QJsonArray result;
        for (const auto &entry : value.split(separator))
            if (!entry.trimmed().isEmpty()) result.append(entry.trimmed());
        return result;
    }

    static void loadRows(QTableWidget *table, const QJsonArray &entries)
    {
        table->clearContents();
        table->setRowCount(entries.size());
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto entry = entries.at(row).toObject();
            table->setItem(row, 0, new QTableWidgetItem(entry.value("id").toString()));
            table->setItem(row, 1, new QTableWidgetItem(entry.value("text").toString()));
            if (table->columnCount() == 4) {
                QStringList links;
                for (const auto &id : entry.value("requirementIds").toArray()) links << id.toString();
                table->setItem(row, 2, new QTableWidgetItem(links.join(", ")));
                const auto references = entry.value("referencePaths");
                table->setItem(row, 3, new QTableWidgetItem(references.isArray()
                    ? QString::fromUtf8(QJsonDocument(references.toArray()).toJson(QJsonDocument::Compact)) : QString{}));
            }
        }
    }

    static QJsonArray rows(const QTableWidget *table)
    {
        QJsonArray result;
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto cell = [table, row](int column) {
                const auto *item = table->item(row, column);
                return item ? item->text() : QString{};
            };
            const auto id = cell(0).trimmed();
            const auto description = cell(1);
            const auto links = table->columnCount() == 4 ? items(cell(2), ',') : QJsonArray{};
            const auto references = cell(3).trimmed();
            if (id.isEmpty() && description.trimmed().isEmpty() && links.isEmpty() && references.isEmpty()) continue;
            QJsonObject entry{{"id", id}, {"text", description}};
            if (table->columnCount() == 4) {
                entry.insert("requirementIds", links);
                if (!references.isEmpty()) {
                    const auto parsed = QJsonDocument::fromJson(references.toUtf8());
                    entry.insert("referencePaths", parsed.isArray() ? QJsonValue(parsed.array()) : QJsonValue(references));
                }
            }
            result.append(entry);
        }
        return result;
    }

    QComboBox *scope_;
    QVBoxLayout *advanced_ = nullptr;
    QHash<QString, QLineEdit *> lines_;
    QHash<QString, QPlainTextEdit *> areas_;
    QTableWidget *requirements_;
    QTableWidget *criteria_;
    QList<QWidget *> repositoryFields_;
};

enum PlanningColumn { RecordColumn, RepositoryColumn, DevelopmentColumn, ActionColumn };
enum PlanningRole { RecordIdRole = Qt::UserRole, MetadataRole, RankRole, DevelopmentRole, PlanningIconRole };

class PlanningItem final : public QTreeWidgetItem {
public:
    bool operator<(const QTreeWidgetItem &other) const override {
        return data(RecordColumn, RankRole).toInt() < other.data(RecordColumn, RankRole).toInt();
    }
};

enum PlanningIcon { RoadmapIcon, MilestoneIcon, PlanIcon, ActionsIcon };

void paintPlanningIcon(QPainter *painter, const QRect &area, PlanningIcon icon, const QColor &ink)
{
    // Use a shared stroke and view box in both the filter bar and the tree.
    static constexpr std::array paths{
        "M2 4l5-2 6 2 5-2v14l-5 2-6-2-5 2z M7 2v14 M13 4v14",
        "M4 18V2 M4 4c5-5 8 4 13 0v9c-5 4-8-5-13 0",
        "M6 4H4v14h12V4h-2 M7 2h6v4H7z M7 10h6 M7 14h6",
        "M4 10h.1 M10 10h.1 M16 10h.1"
    };
    const auto dpr = painter->device()->devicePixelRatioF();
    // A square raster target keeps stroke width and alignment consistent at fractional DPI.
    const int pixels = qMax(1, qRound(qMin(area.width(), area.height()) * dpr));
    const auto color = ink.name();
    const auto key = QStringLiteral("planning-svg/%1/%2/%3").arg(icon).arg(pixels).arg(color);
    QPixmap pixmap;
    if (!QPixmapCache::find(key, &pixmap)) {
        const auto svg = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' width='%1' height='%1' "
            "viewBox='0 0 20 20'><path d='%2' fill='none' stroke='%3' stroke-width='%4' "
            "stroke-linecap='round' stroke-linejoin='round'/></svg>")
            .arg(pixels).arg(QString::fromLatin1(paths[icon]), color, icon == ActionsIcon ? "2.6" : "1.7");
        if (pixmap.loadFromData(svg.toUtf8(), "SVG")) QPixmapCache::insert(key, pixmap);
    }
    if (!pixmap.isNull()) {
        painter->drawPixmap(area, pixmap);
    } else {
        // The minimal Qt installation may omit the SVG image plugin.
        static constexpr std::array fallback{DashboardGlyph::Book, DashboardGlyph::Calendar, DashboardGlyph::Evidence};
        if (icon != ActionsIcon) dashboardOutlineIcon(fallback[icon], ink).paint(painter, area);
        else {
            painter->save();
            painter->setPen(Qt::NoPen);
            painter->setBrush(ink);
            for (int offset : {-5, 0, 5}) painter->drawEllipse(area.center() + QPoint(offset, 0), 1, 1);
            painter->restore();
        }
    }
}

class PlanningDetailActionsButton final : public QPushButton {
protected:
    void paintEvent(QPaintEvent *) override {
        QStyleOptionButton option;
        initStyleOption(&option);
        QStylePainter painter(this);
        painter.drawControl(QStyle::CE_PushButton, option);

        const int size = qMin(20, qMin(width(), height()));
        const QRect icon((width() - size) / 2, (height() - size) / 2, size, size);
        paintPlanningIcon(&painter, icon, ActionsIcon, option.palette.color(QPalette::ButtonText));
    }
};


QColor planningInk(const QWidget *widget, const char *name, const QColor &surface, const QColor &fallback)
{
    const auto ink = widget->window()->property(name).value<QColor>();
    return ink.isValid() && DashboardColorContrast::contrastRatio(surface, ink) >= 4.5 ? ink : fallback;
}

class PlanningChevron final : public QWidget {
public:
    PlanningChevron() {
        setFixedSize(16, 16);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(palette().color(QPalette::WindowText), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.translate(8, 8);
        if (layoutDirection() == Qt::RightToLeft) painter.scale(-1, 1);
        painter.drawPolyline(QPolygonF{{-2, -4.5}, {2.5, 0}, {-2, 4.5}});
    }
};

class PlanningRelatedButton final : public QPushButton {
public:
    QSize sizeHint() const override {
        return layout() ? layout()->sizeHint() : QPushButton::sizeHint();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QStyleOptionButton option;
        initStyleOption(&option);
        if (layout()) {
            option.text.clear();
        } else {
            const auto area = style()->subElementRect(QStyle::SE_PushButtonContents, &option, this);
            option.text = fontMetrics().elidedText(option.text, Qt::ElideRight, area.width() - iconSize().width());
        }
        QStylePainter painter(this);
        painter.drawControl(QStyle::CE_PushButton, option);
    }

    QSize minimumSizeHint() const override {
        auto size = layout() ? layout()->minimumSize() : QPushButton::minimumSizeHint();
        size.setWidth(qMin(100, size.width()));
        return size;
    }
};

class PlanningDetailIcon final : public QWidget {
public:
    explicit PlanningDetailIcon(int size = 38) {
        setFixedSize(size, size);
    }

    void setKind(const QString &kind) {
        icon_ = kind == "roadmap" ? RoadmapIcon : kind == "milestone" ? MilestoneIcon : PlanIcon;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        const auto fill = window()->property("planningSoft").value<QColor>();
        const auto ink = planningInk(this, icon_ == MilestoneIcon ? "planningGood" : "dashboardChartAccent",
                                    fill, palette().color(QPalette::WindowText));
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(rect(), 8, 8);
        const int size = width() * 3 / 5;
        paintPlanningIcon(&painter, QRect((width() - size) / 2, (height() - size) / 2, size, size), icon_, ink);
    }

private:
    PlanningIcon icon_ = PlanIcon;
};

QFont planningBadgeFont(QFont font)
{
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() * 0.90);
    else if (font.pixelSize() > 0) font.setPixelSize(qMax(1, qRound(font.pixelSize() * 0.90)));
    return font;
}

QRect planningActionRect(const QRect &cell, const QFontMetrics &metrics)
{
    const int size = qMin(qMin(cell.width() - 4, cell.height() - 4), qMax(28, metrics.height() + 8));
    return {cell.x() + (cell.width() - size) / 2, cell.y() + (cell.height() - size) / 2, size, size};
}

class PlanningTree final : public QTreeWidget {
public:
    explicit PlanningTree(bool refine) : refine_(refine) {
        if (refine_) setExpandsOnDoubleClick(false);
    }

    std::function<void(const QString &, const QPoint &)> showActions;
    std::function<void(const QString &)> openRecord;
    bool handlingPointerClick() const { return handlingPointerClick_; }
    bool rowHovered(const QModelIndex &index) const { return hoveredRecord_ == index.siblingAtColumn(RecordColumn); }
    bool actionOpen(const QModelIndex &index) const { return openAction_ == index; }
    bool actionPressed(const QModelIndex &index) const { return pressedAction_ == index; }
    bool actionHovered(const QModelIndex &index) const { return hoveredAction_ == index; }

    void openActions(const QModelIndex &index) {
        if (!index.isValid() || openAction_.isValid()) return;
        const auto action = index.siblingAtColumn(ActionColumn);
        const auto anchor = planningActionRect(visualRect(action), fontMetrics());
        openAction_ = action;
        viewport()->update(visualRect(action));
        showActions(index.siblingAtColumn(RecordColumn).data(RecordIdRole).toString(),
                    viewport()->mapToGlobal(anchor.bottomLeft() + QPoint(0, 2)));
        openAction_ = QPersistentModelIndex{};
        viewport()->update();
    }

protected:
    void drawBranches(QPainter *painter, const QRect &rect, const QModelIndex &index) const override {
        if (!refine_) {
            QTreeWidget::drawBranches(painter, rect, index);
            return;
        }
        const auto hasFollowingSibling = [this](const QModelIndex &item) {
            const int count = model()->rowCount(item.parent());
            for (int row = item.row() + 1; row < count; ++row)
                if (!isRowHidden(row, item.parent())) return true;
            return false;
        };
        const bool rtl = layoutDirection() == Qt::RightToLeft;
        const int step = rtl ? -indentation() : indentation();
        const int edge = rtl ? rect.left() : rect.right() + 1;
        const int middle = rect.center().y();
        const auto target = disclosureRect(edge, rect);
        const int branch = target.x() + target.width() / 2;
        const bool group = hasVisibleChildren(index);
        const bool expanded = isExpanded(index);
        const bool selected = selectionModel()->isSelected(index);
        const bool hovered = hoveredRecord_ == index;
        const auto colors = palette();
        const auto surface = selected ? window()->property("planningSelection").value<QColor>()
            : window()->property(hovered ? "planningSoft" : "planningPanel").value<QColor>();
        painter->fillRect(rect, surface);
        painter->save();
        painter->setPen(window()->property("planningDivider").value<QColor>());
        painter->drawLine(rect.left(), rect.bottom(), rect.right(), rect.bottom());
        auto stroke = colors.color(QPalette::Text);
        stroke.setAlphaF(0.28);
        painter->setPen(stroke);
        if (index.parent().isValid()) {
            int x = branch - step;
            painter->drawLine(x, rect.top(), x, hasFollowingSibling(index) ? rect.bottom() : middle);
            painter->drawLine(x, middle, group ? branch - (rtl ? -1 : 1) * chevronRadius(target) - (rtl ? -2 : 2) : edge - (rtl ? -2 : 2), middle);
            for (auto parent = index.parent(); parent.parent().isValid(); parent = parent.parent()) {
                x -= step;
                if (hasFollowingSibling(parent)) painter->drawLine(x, rect.top(), x, rect.bottom());
            }
        }
        if (group) {
            const qreal radius = chevronRadius(target);
            if (expanded) painter->drawLine(branch, middle + int(std::ceil(radius)) + 3, branch, rect.bottom());
            const auto ink = planningInk(this, "dashboardChartAccent", surface, colors.color(QPalette::Text));
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(QPen(ink, qMax(1.4, radius / 3.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPolygonF chevron = expanded
                ? QPolygonF{{-radius, -radius / 2}, {0, radius / 2}, {radius, -radius / 2}}
                : QPolygonF{{-radius / 2, -radius}, {radius / 2, 0}, {-radius / 2, radius}};
            painter->translate(branch, middle);
            if (rtl && !expanded) painter->scale(-1, 1);
            painter->drawPolyline(chevron);
        }
        painter->restore();
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        if (refine_) {
            const auto record = indexAt(event->position().toPoint()).siblingAtColumn(RecordColumn);
            const auto action = actionAt(event->position().toPoint());
            if (hoveredRecord_ != record || hoveredAction_ != action) {
                hoveredRecord_ = record;
                hoveredAction_ = action;
                viewport()->update();
            }
        }
        QTreeWidget::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent *event) override {
        hoveredRecord_ = hoveredAction_ = QPersistentModelIndex{};
        viewport()->update();
        QTreeWidget::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override {
        const auto position = event->position().toPoint();
        if (refine_ && event->button() == Qt::LeftButton && inBranchMargin(position)) {
            branchPressed_ = true;
            pressedBranch_ = disclosureAt(position);
            return;
        }
        const auto action = actionAt(position);
        if (refine_ && event->button() == Qt::LeftButton && action.isValid()) {
            pressedAction_ = action;
            setFocus(Qt::MouseFocusReason);
            setCurrentIndex(action);
            viewport()->update(visualRect(action));
            return;
        }
        if (refine_ && event->button() == Qt::LeftButton &&
            (selectionMode() != ExtendedSelection || event->modifiers() == Qt::NoModifier))
            pressedRecord_ = recordContentAt(position);
        QTreeWidget::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        if (branchPressed_ && event->button() == Qt::LeftButton) {
            branchPressed_ = false;
            const auto branch = std::exchange(pressedBranch_, QPersistentModelIndex{});
            if (branch.isValid() && branch == disclosureAt(event->position().toPoint()))
                setExpanded(branch, !isExpanded(branch));
            return;
        }
        if (pressedAction_.isValid() && event->button() == Qt::LeftButton) {
            const auto action = pressedAction_;
            pressedAction_ = QPersistentModelIndex{};
            viewport()->update(visualRect(action));
            if (action == actionAt(event->position().toPoint())) openActions(action);
            return;
        }
        const auto record = std::exchange(pressedRecord_, QPersistentModelIndex{});
        const bool open = refine_ && event->button() == Qt::LeftButton && record.isValid()
            && record == recordContentAt(event->position().toPoint());
        const QScopedValueRollback pointer(handlingPointerClick_, refine_);
        QTreeWidget::mouseReleaseEvent(event);
        if (open && record.isValid()) openRecord(record.data(RecordIdRole).toString());
    }

    void keyPressEvent(QKeyEvent *event) override {
        if (refine_ && event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier) {
            if (currentItem()) emit itemActivated(currentItem(), currentColumn());
            return;
        }
        if (refine_ && (event->key() == Qt::Key_Menu
            || (event->key() == Qt::Key_F10 && event->modifiers() == Qt::ShiftModifier))) {
            openActions(currentIndex());
            return;
        }
        QTreeWidget::keyPressEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (refine_ && event->button() == Qt::LeftButton) return;
        QTreeWidget::mouseDoubleClickEvent(event);
    }

private:
    QRect disclosureRect(int edge, const QRect &row) const {
        const int width = indentation();
        const int left = layoutDirection() == Qt::RightToLeft ? edge : edge - width;
        return {left, row.top(), width, row.height()};
    }

    qreal chevronRadius(const QRect &target) const {
        return qBound(3.5, fontMetrics().height() * 0.26, qMax(3.5, qMin(target.width(), target.height()) / 3.0));
    }

    bool hasVisibleChildren(const QModelIndex &index) const {
        for (int row = 0; row < model()->rowCount(index); ++row)
            if (!isRowHidden(row, index)) return true;
        return false;
    }

    bool inBranchMargin(const QPoint &position) const {
        const auto index = indexAt(position);
        return index.column() == RecordColumn && !visualRect(index).contains(position);
    }

    QModelIndex disclosureAt(const QPoint &position) const {
        const auto index = indexAt(position);
        if (index.column() != RecordColumn || !hasVisibleChildren(index)) return {};
        const auto row = visualRect(index);
        const int edge = layoutDirection() == Qt::RightToLeft ? row.right() + 1 : row.left();
        return disclosureRect(edge, row).contains(position) ? index : QModelIndex{};
    }

    QModelIndex recordContentAt(const QPoint &position) const {
        const auto index = indexAt(position);
        if (index.column() != RecordColumn) return {};
        const auto area = visualRect(index).adjusted(10, 0, -8, 0);
        auto heading = font();
        heading.setWeight(QFont::DemiBold);
        const auto titleWidth = QFontMetrics(heading).horizontalAdvance(index.data().toString());
        const auto metadataWidth = fontMetrics().horizontalAdvance(index.data(MetadataRole).toString());
        const int width = qMin(area.width(), 26 + qMax(titleWidth, metadataWidth) + 6);
        return QRect(area.topLeft(), QSize(width, area.height())).contains(position) ? index : QModelIndex{};
    }

    QModelIndex actionAt(const QPoint &position) const {
        const auto index = indexAt(position);
        return index.column() == ActionColumn && planningActionRect(visualRect(index), fontMetrics()).contains(position)
            ? index : QModelIndex{};
    }

    bool refine_;
    bool branchPressed_ = false, handlingPointerClick_ = false;
    QPersistentModelIndex hoveredRecord_, hoveredAction_, pressedAction_, openAction_, pressedBranch_, pressedRecord_;
};

class PlanningRows final : public QStyledItemDelegate {
public:
    PlanningRows(PlanningTree *tree, bool refine) : QStyledItemDelegate(tree), tree_(tree), refine_(refine) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        auto size = QStyledItemDelegate::sizeHint(option, index);
        if (refine_ && index.column() == ActionColumn) size.setWidth(option.fontMetrics.height() + 18);
        size.setHeight(option.fontMetrics.lineSpacing() * 2 + 10);
        return size;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        if (!refine_ && index.column() == RepositoryColumn) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        QStyleOptionViewItem cell(option);
        initStyleOption(&cell, index);
        const auto title = cell.text;
        const auto *style = cell.widget ? cell.widget->style() : QApplication::style();
        auto area = style->subElementRect(QStyle::SE_ItemViewItemText, &cell, cell.widget).adjusted(4, 0, -5, 0);
        cell.text.clear();
        const bool selected = cell.state & QStyle::State_Selected;
        const bool hovered = refine_ && tree_->rowHovered(index);
        const bool focused = cell.state & QStyle::State_HasFocus;
        const auto colors = cell.palette;
        auto ink = colors.color(selected ? QPalette::HighlightedText : QPalette::Text);
        QColor surface;
        if (refine_) {
            surface = tree_->window()->property(hovered ? "planningSoft" : "planningPanel").value<QColor>();
            if (selected) {
                surface = tree_->window()->property("planningSelection").value<QColor>();
                ink = tree_->window()->property("planningSelectionInk").value<QColor>();
            }
            painter->fillRect(cell.rect, surface);
            painter->setPen(tree_->window()->property("planningDivider").value<QColor>());
            painter->drawLine(cell.rect.bottomLeft(), cell.rect.bottomRight());
            area = cell.rect.adjusted(10, 0, -8, 0);
        } else {
            style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, cell.widget);
        }
        if (refine_ && index.column() == ActionColumn) {
            const auto button = planningActionRect(cell.rect, cell.fontMetrics);
            const bool pressed = tree_->actionPressed(index) || tree_->actionOpen(index);
            const bool over = tree_->actionHovered(index);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            auto overlay = ink;
            overlay.setAlphaF(pressed ? 0.20 : 0.10);
            painter->setBrush(over || pressed ? QBrush(overlay) : Qt::NoBrush);
            const auto accent = tree_->window()->property("dashboardChartAccent").value<QColor>();
            painter->setPen(focused || tree_->actionOpen(index) ? QPen(accent) : Qt::NoPen);
            painter->drawRoundedRect(button.adjusted(1, 1, -1, -1), 6, 6);
            paintPlanningIcon(painter, QRect(button.center() - QPoint(9, 9), QSize(19, 19)), ActionsIcon, ink);
            painter->restore();
            return;
        }
        if (refine_ && (index.column() == RepositoryColumn || (index.column() == DevelopmentColumn && index.data(Qt::UserRole).toBool()))) {
            painter->setFont(cell.font);
            painter->setPen(ink);
            painter->drawText(area, Qt::AlignVCenter, cell.fontMetrics.elidedText(title, Qt::ElideRight, area.width()));
            return;
        }
        if (index.column() != RecordColumn) {
            if (title.isEmpty() || area.isEmpty()) return;
            auto tone = ink;
            const auto state = index.data(DevelopmentRole).toString();
            const bool dark = (refine_ ? surface : colors.color(QPalette::Base)).lightness() < 128;
            if (refine_) {
                const char *semantic = state == "verified" ? "planningGood"
                    : state == "blocked" ? "planningBad"
                    : state == "reverification-needed" ? "planningWarn"
                    : state == "in-progress" || state == "implemented" ? "dashboardChartAccent" : "planningMuted";
                tone = planningInk(tree_, semantic, surface, ink);
            }
            const auto badgeFont = refine_ ? planningBadgeFont(cell.font) : cell.font;
            const QFontMetrics badgeMetrics(badgeFont);
            const int width = qMin(area.width(), badgeMetrics.horizontalAdvance(title) + (refine_ ? 14 : 16));
            const int height = qMin(area.height(), badgeMetrics.height() + (refine_ ? 6 : 8));
            const int left = index.column() == ActionColumn ? area.center().x() - width / 2 : area.left();
            const QRect tag(left, area.center().y() - height / 2, width, height);
            auto fill = tone;
            fill.setAlphaF(dark ? 0.16 : 0.09);
            if (refine_) {
                const auto mix = [](qreal base, qreal color, qreal alpha) { return base + (color - base) * alpha; };
                const auto face = QColor::fromRgbF(mix(surface.redF(), tone.redF(), fill.alphaF()),
                    mix(surface.greenF(), tone.greenF(), fill.alphaF()), mix(surface.blueF(), tone.blueF(), fill.alphaF()));
                if (DashboardColorContrast::contrastRatio(face, tone) < 4.5) fill.setAlphaF(0);
            }
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(fill);
            painter->drawRoundedRect(tag, 5, 5);
            painter->setFont(badgeFont);
            painter->setPen(tone);
            painter->drawText(tag, Qt::AlignCenter, badgeMetrics.elidedText(title, Qt::ElideRight, qMax(0, width - 10)));
            painter->restore();
            return;
        }
        if (refine_) {
            const auto icon = static_cast<PlanningIcon>(index.data(PlanningIconRole).toInt());
            const auto iconInk = icon == PlanIcon ? planningInk(tree_, "planningMuted", surface, ink)
                : planningInk(tree_, "dashboardChartAccent", surface, ink);
            paintPlanningIcon(painter, QRect(area.left(), area.center().y() - 9, 18, 18), icon, iconInk);
            area.adjust(26, 0, 0, 0);
        }
        painter->save();
        painter->setClipRect(area);
        auto heading = cell.font;
        heading.setWeight(QFont::DemiBold);
        painter->setFont(heading);
        painter->setPen(ink);
        const int height = cell.fontMetrics.lineSpacing();
        const int top = area.center().y() - height;
        painter->drawText(QRect(area.left(), top, area.width(), height), Qt::AlignVCenter,
                          QFontMetrics(heading).elidedText(title, Qt::ElideRight, area.width()));
        auto muted = ink;
        if (refine_) muted = planningInk(tree_, "planningMuted", surface, ink);
        else if (!selected) muted.setAlphaF(0.78);
        painter->setPen(muted);
        auto metadataFont = cell.font;
        if (refine_ && metadataFont.pointSizeF() > 0) metadataFont.setPointSizeF(metadataFont.pointSizeF() * 0.92);
        painter->setFont(metadataFont);
        painter->drawText(QRect(area.left(), top + height, area.width(), height), Qt::AlignVCenter,
                          painter->fontMetrics().elidedText(index.data(MetadataRole).toString(), Qt::ElideRight, area.width()));
        painter->restore();
    }

private:
    PlanningTree *tree_;
    bool refine_;
};

class PlanningWorkspace final : public QWidget {
    enum class Navigation { Direct, Related, Back, Refresh };
    struct DetailLocation {
        QString id;
        int tab = 0;
        std::array<int, 3> scroll{};
        QSet<QString> expanded;
        QString focus;
    };
    struct RecoveryLocation {
        QString search, repository, type, sort, current;
        QSet<QString> selection;
        int scroll = 0;
        DetailLocation detail;
        QJsonObject result;
        QList<DetailLocation> trail;
    };

public:
    PlanningWorkspace(const DashboardConnection &source, Copy copy, QSettings &preferences, QWidget *parent,
                      std::function<void()> changed, bool recovery, std::function<void()> snapshotChanged,
                      std::function<void(const QString &)> openProgress, std::function<void(const QString &)> openActiveRecord)
        : QWidget(parent), source_(source), copy_(copy), preferences_(preferences), changed_(std::move(changed)),
          snapshotChanged_(std::move(snapshotChanged)), openProgress_(std::move(openProgress)),
          openActiveRecord_(std::move(openActiveRecord)), recovery_(recovery)
    {
        copy_.translations = &translations_;
        setObjectName(recovery_ ? "planningRecovery" : "planningWorkspace");
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        views_ = new QStackedWidget;
        root->addWidget(views_, 1);
        buildList();
        buildDetail();
        status_ = caption({});
        status_->setObjectName("planStatus");
        root->addWidget(status_);
        window()->installEventFilter(this);
        controls();
        rebuildRoadmap();
        call("List", {});
    }

    void showRecovery(bool trash) {
        if (!recovery_ || trash_ == trash) return;
        auto &leaving = recoveryLocations_[trash_ ? 1 : 0];
        leaving.search = search_->text();
        leaving.repository = repositoryFilter_->currentData().toString();
        leaving.type = typeFilter_->currentData().toString();
        leaving.sort = sort_->currentData().toString();
        if (views_->currentWidget() == listPage_) rememberList();
        leaving.current = listSelection_;
        leaving.scroll = listScroll_;
        leaving.selection.clear();
        for (const auto *item : catalog_->selectedItems())
            if (!item->isHidden()) leaving.selection.insert(item->data(RecordColumn, RecordIdRole).toString());
        leaving.result = views_->currentWidget() == detailPage_ ? detailResult_ : QJsonObject{};
        if (!leaving.result.isEmpty()) leaving.detail = detailLocation();
        leaving.trail = detailTrail_;

        trash_ = trash;
        requestedRecord_.clear();
        const auto &entering = recoveryLocations_[trash_ ? 1 : 0];
        const QSignalBlocker searchSignals(search_), repoSignals(repositoryFilter_), typeSignals(typeFilter_),
            sortSignals(sort_), selectionSignals(catalog_);
        search_->setText(entering.search);
        repositoryFilter_->setCurrentIndex(qMax(0, repositoryFilter_->findData(entering.repository)));
        typeFilter_->setCurrentIndex(qMax(0, typeFilter_->findData(entering.type)));
        sort_->setCurrentIndex(qMax(0, sort_->findData(entering.sort)));
        catalog_->clearSelection();
        catalog_->setCurrentItem(nullptr);
        views_->setCurrentWidget(listPage_);
        rebuildRoadmap();
        if (auto *item = items_.value(entering.current); item && !item->isHidden())
            catalog_->setCurrentItem(item, RecordColumn, QItemSelectionModel::NoUpdate);
        for (const auto &id : entering.selection)
            if (auto *item = items_.value(id); item && !item->isHidden()) item->setSelected(true);
        catalog_->verticalScrollBar()->setValue(entering.scroll);
        listSelection_ = entering.current;
        listScroll_ = entering.scroll;
        listColumn_ = RecordColumn;
        detailTrail_.clear();
        if (!entering.result.isEmpty() && detailMatchesCatalog(entering.result)) {
            detailTrail_ = entering.trail;
            backToOrigin_ = true;
            showRecord(entering.result, false, entering.detail.tab);
            restoreDetailLocation(entering.detail);
        }
        controls();
    }

    void reload(const QString &expectedBasis = {}) {
        if (!expectedBasis.isEmpty() && expectedBasis == catalogBasis_) return;
        if (busy_) reloadPending_ = true;
        else call("List", {}, false);
    }

    void setRepositories(const QList<WorkspaceRepository> &bindings) {
        const auto key = [](const WorkspaceRepository &binding) { return binding.identity.isEmpty() ? binding.path : binding.identity; };
        if (registryRepositories_.size() == bindings.size()
            && std::equal(registryRepositories_.cbegin(), registryRepositories_.cend(), bindings.cbegin(),
                          [&](const auto &a, const auto &b) { return key(a) == key(b); })) return;
        registryRepositories_ = bindings;
        updateRepositoryChoices();
        rebuildRoadmap();
    }

    void retranslate(bool vietnamese) {
        if (copy_.vietnamese == vietnamese) return;
        copy_.vietnamese = vietnamese;
        translateControls(this, translations_, vietnamese);
        const QSignalBlocker pauseKind(kind_);
        const QSignalBlocker pauseScope(state_);
        const auto translate = [this, vietnamese](const QString &text) {
            return vietnamese ? translations_.value(text, text) : translations_.key(text, text);
        };
        for (auto *combo : findChildren<QComboBox *>()) {
            const QSignalBlocker blocked(combo);
            for (int index = 0; index < combo->count(); ++index)
                combo->setItemText(index, translate(combo->itemText(index)));
        }
        updateRepositoryChoices();

        if (editorPage_) {
            editorHeading_->setText(loaded_.isEmpty() ? copy_("Create new record", "Tạo hồ sơ mới")
                                                      : copy_("Edit planning record", "Sửa hồ sơ kế hoạch"));
            updateEditorKind();
        }
        rebuildRoadmap();
        if (!detailResult_.isEmpty()) refreshDetailPresentation();
        if (syncDialog_) {
            syncDialog_->setWindowTitle(copy_("Planning Sync", "Đồng bộ kế hoạch"));
            renderSyncStatus();
            syncControls();
        }
        fitPlanningColumns();
    }

    void focusRecord(const QString &id, bool edit = false, bool fromList = false) {
        if (busy_) {
            requestedRecord_ = id;
            return;
        }
        if (!confirmDiscard()) return;
        if (views_->currentWidget() == listPage_) rememberList();
        backToOrigin_ = fromList;
        call("Read", {{"id", id}}, edit);
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        if (!catalog_) return;
        fitDetailColumns();
        fitPlanningFilters();
        QTimer::singleShot(0, this, &PlanningWorkspace::fitPlanningColumns);
    }

    void changeEvent(QEvent *event) override {
        QWidget::changeEvent(event);
        if (catalog_ && dashboardFontEvent(event->type())) {
            QTimer::singleShot(0, this, [this] {
                fitPlanningFilters();
                fitPlanningColumns();
            });
        }
    }

    void showEvent(QShowEvent *event) override {
        QWidget::showEvent(event);
        if (!detailResult_.isEmpty() && displayZone_ != planningTimeZone(preferences_).id()) refreshDetailPresentation();
    }

    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == window() && event->type() == QEvent::Close && !confirmDiscard()) {
            event->ignore();
            return true;
        }
        return QWidget::eventFilter(object, event);
    }

private:
    void fitPlanningFilters() {
        const int spacing = planningFilters_->spacing();
        int space = width();
        bool resized = false;
        const auto resize = [&resized](QWidget *control, int width) {
            if (control->minimumWidth() == width && control->maximumWidth() == width) return;
            control->setFixedWidth(width);
            resized = true;
        };
        for (auto *box : {repositoryFilter_, typeFilter_, stateFilter_, approvalFilter_, sort_}) {
            QStyleOptionComboBox option;
            option.initFrom(box);
            option.rect = QRect(0, 0, 320, box->sizeHint().height());
            const auto field = box->style()->subControlRect(QStyle::CC_ComboBox, &option,
                                                           QStyle::SC_ComboBoxEditField, box);
            const int chrome = option.rect.width() - field.width() + 10;
            int textWidth = 0;
            const int count = box == repositoryFilter_ ? qMin(2, box->count()) : box->count();
            for (int i = 0; i < count; ++i)
                textWidth = qMax(textWidth, box->fontMetrics().horizontalAdvance(box->itemText(i)));
            const int width = qMax(box == repositoryFilter_ ? 165 : 120, textWidth + chrome);
            resize(box, width);
            if (!box->isHidden()) space -= width + spacing;
        }
        resize(search_, qBound(160, space - spacing, 280));
        if (resized) planningFilters_->invalidate();
    }

    void fitPlanningColumns() {
        auto *header = catalog_->header();
        const auto metrics = catalog_->fontMetrics();
        const auto headerMetrics = header->fontMetrics();
        const int width = catalog_->viewport()->width();
        if (width < 280) return;

        const int repository = metrics.horizontalAdvance(copy_("Organization", "Toàn tổ chức")) + 24;
        header->resizeSection(RepositoryColumn, recovery_ ? qBound(70, repository, qMax(70, width / 4))
            : qBound(70, qMax(repository, width / 5), width / 4));

        const int status = recovery_ ? metrics.horizontalAdvance("2000-01-01 12:00") + 20
            : QFontMetrics(planningBadgeFont(catalog_->font())).horizontalAdvance(progressName("reverification-needed")) + 34;
        const auto label = catalog_->headerItem()->text(DevelopmentColumn);
        header->resizeSection(DevelopmentColumn, qMin(width / 3, qMax(status, headerMetrics.horizontalAdvance(label) + 20)));
    }

    void buildList() {
        auto *page = new QWidget;
        listPage_ = page;
        views_->addWidget(page);
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(6);
        auto *actions = new DashboardControlRow;
        actions->setObjectName("planToolbar");
        actions->setSpacing(6);
        actions->addStretch();
        syncOpen_ = button(actions, copy_("Planning Sync", "Đồng bộ kế hoạch"), "planGit");
        reload_ = button(actions, copy_("Refresh", "Làm mới"), "planReload");
        add_ = button(actions, copy_("+ New", "+ Thêm"), "planNew", true);
        purge_ = button(actions, copy_("Permanently delete selected", "Xóa vĩnh viễn mục đã chọn"), "planPermanentDelete");
        syncOpen_->setVisible(!recovery_);
        add_->setVisible(!recovery_);
        purge_->hide();
        reload_->setVisible(!recovery_);
        layout->addLayout(actions);
        auto *filters = new DashboardControlRow;
        planningFilters_ = filters;
        filters->setSpacing(7);
        search_ = new QLineEdit;
        search_->setObjectName("planSearch");
        search_->setClearButtonEnabled(true);
        search_->setPlaceholderText(copy_("Search records", "Tìm hồ sơ"));
        search_->setToolTip(copy_("Search by title, ID or repository", "Tìm theo tiêu đề, ID hoặc kho mã"));
        search_->setAccessibleName(copy_("Search planning records", "Tìm hồ sơ kế hoạch"));
        search_->addAction(dashboardMenuIcon(DashboardGlyph::Search, *search_), QLineEdit::LeadingPosition);
        filters->addWidget(search_);
        repositoryFilter_ = new DashboardComboBox;
        repositoryFilter_->setObjectName("planRepositoryFilter");
        repositoryFilter_->setMinimumContentsLength(12);
        filters->addWidget(repositoryFilter_);
        typeFilter_ = new DashboardComboBox;
        typeFilter_->setObjectName(recovery_ ? "planRecoveryKind" : "planTypeFilter");
        typeFilter_->setAccessibleName(copy_("Record type", "Loại hồ sơ"));
        typeFilter_->addItem(copy_("All types", "Mọi loại hồ sơ"));
        typeFilter_->addItem(copy_("Roadmaps", "Lộ trình"), "roadmap");
        typeFilter_->addItem(copy_("Milestones", "Mốc"), "milestone");
        typeFilter_->addItem(copy_("Development plans", "Kế hoạch phát triển"), "plan");
        if (!recovery_) filters->addWidget(typeFilter_);
        auto *secondary = filters;
        stateFilter_ = new DashboardComboBox;
        stateFilter_->setObjectName("planStatusFilter");
        stateFilter_->setAccessibleName(copy_("Filter by development status", "Lọc theo trạng thái phát triển"));
        stateFilter_->addItem(copy_("Development status", "Trạng thái phát triển"));
        for (const auto *state : {"not-started", "in-progress", "blocked", "implemented", "verified", "reverification-needed", "unverified"})
            stateFilter_->addItem(progressName(state), QString::fromLatin1(state));
        secondary->addWidget(stateFilter_);
        approvalFilter_ = new DashboardComboBox;
        approvalFilter_->setObjectName("planApprovalFilter");
        approvalFilter_->setAccessibleName(copy_("Filter by planning state", "Lọc theo trạng thái kế hoạch"));
        approvalFilter_->addItem(copy_("Planning state", "Trạng thái kế hoạch"));
        approvalFilter_->addItem(approvalName("draft"), "draft");
        approvalFilter_->addItem(approvalName("approved"), "approved");
        secondary->addWidget(approvalFilter_);
        stateFilter_->setVisible(!recovery_);
        approvalFilter_->setVisible(!recovery_);
        sort_ = new DashboardComboBox;
        sort_->setObjectName("planSort");
        sort_->setAccessibleName(copy_("Sort records", "Sắp xếp hồ sơ"));
        if (recovery_) sort_->addItem(copy_("Newest first", "Mới nhất trước"), "latest");
        else sort_->addItem(copy_("Plan order", "Thứ tự kế hoạch"));
        sort_->addItem(copy_("Title A to Z", "Tiêu đề A đến Z"), "title");
        if (recovery_) sort_->addItem(copy_("Oldest first", "Cũ nhất trước"), "oldest");
        else sort_->addItem(copy_("Recently saved", "Lưu gần đây"), "latest");
        if (recovery_) {
            auto *group = new QWidget;
            auto *options = new QHBoxLayout(group);
            options->setContentsMargins(0, 0, 0, 0);
            options->setSpacing(filters->spacing());
            options->addWidget(typeFilter_);
            options->addWidget(sort_);
            filters->addWidget(group);
        } else secondary->addWidget(sort_);
        secondary->addStretch();
        layout->addLayout(filters);
        catalog_ = new PlanningTree(true);
        catalog_->setObjectName("planGroupedList");
        catalog_->setColumnCount(4);
        catalog_->setIndentation(recovery_ ? 23 : 24);
        catalog_->setIconSize(QSize(17, 17));
        catalog_->setAllColumnsShowFocus(false);
        catalog_->setRootIsDecorated(!recovery_);
        catalog_->setSelectionBehavior(QAbstractItemView::SelectRows);
        if (recovery_) catalog_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        catalog_->setUniformRowHeights(true);
        catalog_->setMouseTracking(true);
        catalog_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        catalog_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        catalog_->setContextMenuPolicy(Qt::CustomContextMenu);
        catalog_->setItemDelegate(new PlanningRows(catalog_, true));
        auto *header = catalog_->header();
        header->setStretchLastSection(false);
        header->setSectionResizeMode(RecordColumn, QHeaderView::Stretch);
        header->setSectionResizeMode(RepositoryColumn, QHeaderView::Fixed);
        header->setSectionResizeMode(DevelopmentColumn, QHeaderView::Fixed);
        header->setSectionResizeMode(ActionColumn, QHeaderView::ResizeToContents);
        layout->addWidget(catalog_, 1);
        listSummary_ = caption({}, "planListEmpty");
        if (recovery_) {
            auto *emptyLayout = new QVBoxLayout(catalog_->viewport());
            emptyLayout->setContentsMargins(14, 8, 14, 8);
            recoveryEmpty_ = caption({}, "archiveEmpty");
            recoveryEmpty_->setWordWrap(true);
            recoveryEmpty_->setAlignment(Qt::AlignCenter);
            recoveryEmpty_->setAttribute(Qt::WA_TransparentForMouseEvents);
            emptyLayout->addWidget(recoveryEmpty_);
            auto *footer = new DashboardControlRow;
            footer->addWidget(listSummary_, 1);
            footer->addWidget(purge_);
            layout->addLayout(footer);
            purge_->setProperty("destructive", true);
            purge_->setIcon(dashboardMenuIcon(DashboardGlyph::Trash, *purge_));
        } else layout->addWidget(listSummary_);
        const auto open = [this](QTreeWidgetItem *item) {
            if (item && !item->isHidden()) focusRecord(item->data(RecordColumn, RecordIdRole).toString(), false, true);
        };
        catalog_->showActions = [this](const QString &id, const QPoint &position) { showRoadmapMenu(id, position); };
        catalog_->openRecord = [this](const QString &id) { focusRecord(id, false, true); };
        const auto activate = [this, open](QTreeWidgetItem *item, int column) {
            if (catalog_->handlingPointerClick()) return;
            if (column != ActionColumn) open(item);
            else catalog_->openActions(catalog_->currentIndex());
        };
        connect(catalog_, &QTreeWidget::itemActivated, this, activate);
        connect(catalog_, &QWidget::customContextMenuRequested, this, [this](const QPoint &point) {
            if (const auto *item = catalog_->itemAt(point))
                showRoadmapMenu(item->data(RecordColumn, RecordIdRole).toString(), catalog_->viewport()->mapToGlobal(point));
        });
        connect(catalog_, &QTreeWidget::itemExpanded, this, [this](auto *item) {
            collapsed_.remove(item->data(RecordColumn, RecordIdRole).toString());
        });
        connect(catalog_, &QTreeWidget::itemCollapsed, this, [this](auto *item) {
            collapsed_.insert(item->data(RecordColumn, RecordIdRole).toString());
        });
        auto *debounce = new QTimer(this);
        debounce->setSingleShot(true);
        debounce->setInterval(100);
        connect(search_, &QLineEdit::textChanged, debounce, qOverload<>(&QTimer::start));
        connect(debounce, &QTimer::timeout, this, &PlanningWorkspace::rebuildRoadmap);
        for (auto *filter : {repositoryFilter_, stateFilter_, approvalFilter_, typeFilter_, sort_}) {
            if (filter) connect(filter, &QComboBox::currentIndexChanged, this, &PlanningWorkspace::rebuildRoadmap);
        }
        connect(catalog_, &QTreeWidget::itemSelectionChanged, this, [this] {
            updatePurgeAvailability();
        });
        connect(purge_, &QPushButton::clicked, this, [this] {
            QStringList ids;
            for (auto *item : catalog_->selectedItems())
                if (!item->isHidden()) ids.append(item->data(0, RecordIdRole).toString());
            previewPermanentDelete(ids);
        });
        connect(reload_, &QPushButton::clicked, this, [this] { call("List", {}); });
        connect(add_, &QPushButton::clicked, this, [this] { newRecord(); });
        connect(syncOpen_, &QPushButton::clicked, this, [this] {
            if (recovery_ || busy_) return;
            if (!syncDialog_) buildGitDialog();
            syncDialog_->show();
            syncDialog_->raise();
            synchronize("SyncStatus");
        });
    }

    void buildDetail() {
        detailPage_ = new QWidget;
        detailPage_->setObjectName("planDetailView");
        detailPage_->setAttribute(Qt::WA_StyledBackground);
        views_->addWidget(detailPage_);
        auto *layout = new QVBoxLayout(detailPage_);
        layout->setContentsMargins(14, 10, 14, 0);
        layout->setSpacing(12);
        auto *navigation = new QWidget;
        breadcrumbs_ = new DashboardControlRow(navigation);
        breadcrumbs_->setContentsMargins(0, 0, 0, 0);
        breadcrumbs_->setSpacing(4);
        auto *back = button(breadcrumbs_, {}, "planBack");
        back->setAccessibleName(copy_("Back", "Quay lại"));
        back->setToolTip(back->accessibleName());
        back->setEnabled(false);
        connect(back, &QPushButton::clicked, this, [this] {
            if (busy_) return;
            if (!detailTrail_.isEmpty() && confirmDiscard())
                call("Read", {{"id", detailTrail_.constLast().id}}, false, {}, Navigation::Back);
            else if (detailTrail_.isEmpty() && backToOrigin_) returnToList();
        });
        auto *root = button(breadcrumbs_, recovery_ ? copy_("Archive", "Lưu trữ")
            : copy_("Roadmap && Plans", "Lộ trình và kế hoạch"), "planBackToList");
        connect(root, &QPushButton::clicked, this, &PlanningWorkspace::returnToList);
        layout->addWidget(navigation);
        auto *header = new QWidget;
        auto *bar = new QHBoxLayout(header);
        bar->setContentsMargins(0, 0, 0, 0);
        detailIcon_ = new PlanningDetailIcon;
        bar->addWidget(detailIcon_, 0, Qt::AlignTop);
        auto *heading = new QVBoxLayout;
        heading->setSpacing(4);
        detailTitle_ = caption({}, "planRecordTitle");
        detailMeta_ = caption({});
        heading->addWidget(detailTitle_);
        heading->addWidget(detailMeta_);
        detailBadges_ = new QHBoxLayout;
        detailBadges_->setAlignment(Qt::AlignLeft);
        heading->addLayout(detailBadges_);
        bar->addLayout(heading, 1);
        bar->setAlignment(heading, Qt::AlignTop);
        edit_ = button(bar, copy_("Edit", "Chỉnh sửa"), "planEdit");
        approve_ = button(bar, copy_("Approve revision", "Duyệt phiên bản"), "planApprove");
        auto *more = new PlanningDetailActionsButton;
        more->setObjectName("planDetailMenu");
        bar->addWidget(more);
        more->setAccessibleName(copy_("Record actions", "Thao tác hồ sơ"));
        layout->addWidget(header);
        detailTabs_ = new QTabWidget;
        detailTabs_->setObjectName("planDetailTabs");
        detailTabs_->setUsesScrollButtons(true);
        detailTabs_->setElideMode(Qt::ElideNone);
        int tab = 0;
        for (const auto &name : {copy_("Overview", "Tổng quan"), copy_("Requirements", "Yêu cầu"),
                                  copy_("Revision history", "Lịch sử phiên bản")}) {
            detailSections_[tab] = planningScroll(detailTabs_, "");
            detailTabs_->addTab(detailSections_[tab++], name);
        }
        layout->addWidget(detailTabs_, 1);
        connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *current) {
            if (!current || !detailPage_->isVisible()) return;
            if (detailSections_[detailTabs_->currentIndex()]->isAncestorOf(current))
                detailFocus_ = current->property("planFocusKey").toString();
        });
        connect(edit_, &QPushButton::clicked, this, [this] { openEditor(loaded_); });
        connect(approve_, &QPushButton::clicked, this, [this] { saveRecord(true); });
        connect(more, &QPushButton::clicked, this, [this, more] {
            showRoadmapMenu(loaded_.value("id").toString(), more->mapToGlobal(QPoint(0, more->height())));
        });
    }

    void buildEditor(QSettings &preferences) {
        editorPage_ = new QWidget;
        editorPage_->setObjectName("planEditorView");
        views_->addWidget(editorPage_);
        auto *layout = new QVBoxLayout(editorPage_);
        editorHeading_ = caption({}, "panelTitle");
        layout->addWidget(editorHeading_);
        auto *scroll = planningScroll(editorPage_, "planEditorScroll");
        layout->addWidget(scroll, 1);
        auto *editor = static_cast<QVBoxLayout *>(scroll->widget()->layout());
        auto *form = new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapAllRows);
        form->setVerticalSpacing(7);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        kind_ = new DashboardComboBox;
        kind_->setObjectName("planKind");
        for (const auto &kind : {QString("roadmap"), QString("milestone"), QString("plan")})
            kind_->addItem(kindName(kind), kind);
        auto *choices = new QWidget;
        kind_->setParent(choices);
        kind_->hide();
        auto *typeCards = new DashboardControlRow(choices);
        typeCards->setContentsMargins(0, 0, 0, 0);
        for (int i = 0; i < kind_->count(); ++i) {
            auto *type = button(typeCards, kind_->itemText(i), "");
            type->setObjectName("planType-" + kind_->itemData(i).toString());
            type->setProperty("planTypeCard", true);
            type->setCheckable(true);
            type->setAutoExclusive(true);
            connect(type, &QPushButton::clicked, this, [this, i] { kind_->setCurrentIndex(i); });
            connect(kind_, &QComboBox::currentIndexChanged, type, [type, i](int chosen) { type->setChecked(chosen == i); });
        }
        form->addRow(copy_("Record type", "Loại hồ sơ"), choices);
        title_ = new QLineEdit;
        title_->setObjectName("planTitle");
        title_->setPlaceholderText(copy_("Enter a title", "Nhập tiêu đề"));
        form->addRow(copy_("Title", "Tiêu đề"), title_);
        id_ = new QLineEdit;
        id_->setObjectName("planId");
        id_->setPlaceholderText(copy_("Enter a stable ID", "Nhập ID ổn định"));
        form->addRow(copy_("Record ID", "ID hồ sơ"), id_);
        parent_ = new DashboardComboBox;
        parent_->setObjectName("planParent");
        form->addRow(copy_("Parent", "Hồ sơ cha"), parent_);
        parentLabel_ = form->labelForField(parent_);
        description_ = textArea(false, "planDescription");
        description_->setMaximumHeight(100);
        description_->setPlaceholderText(copy_("Describe the development objective…", "Mô tả mục tiêu phát triển…"));
        form->addRow(copy_("Description", "Mô tả"), description_);
        editor->addLayout(form);

        scopeEditor_ = new PlanScopeEditor(copy_, preferences, editorPage_);
        editor->addWidget(scopeEditor_);
        auto *options = new QFormLayout;
        options->setRowWrapPolicy(QFormLayout::WrapLongRows);
        order_ = new QLineEdit;
        order_->setObjectName("planOrder");
        options->addRow(copy_("Order", "Thứ tự"), order_);
        state_ = new DashboardComboBox;
        state_->setObjectName("planState");
        state_->addItem(copy_("Draft", "Bản nháp"), "draft");
        state_->addItem(copy_("Approved", "Đã duyệt"), "approved");
        options->addRow(copy_("Status", "Trạng thái"), state_);
        stateLabel_ = options->labelForField(state_);
        scopeEditor_->advancedOptions()->addLayout(options);
        editor->addStretch(1);
        auto *footer = new DashboardControlRow;
        review_ = button(footer, copy_("Review latest revision", "Rà soát bản mới nhất"), "planReviewConflict");
        footer->addStretch();
        auto *cancel = button(footer, copy_("Cancel", "Hủy"), "planCancel");
        save_ = button(footer, copy_("Save draft", "Lưu bản nháp"), "planSave", true);
        layout->addLayout(footer);
        connect(cancel, &QPushButton::clicked, this, [this] {
            if (busy_ || !confirmDiscard()) return;
            dirty_ = needsReview_ = false;
            if (loaded_.isEmpty()) returnToList();
            else views_->setCurrentWidget(detailPage_);
            controls();
        });
        connect(review_, &QPushButton::clicked, this, &PlanningWorkspace::reviewLatest);
        connect(save_, &QPushButton::clicked, this, [this] { saveRecord(false); });
        const auto edited = [this] {
            if (!updating_) {
                dirty_ = draftRecord() != originalForm_;
                controls();
            }
        };
        for (auto *field : {id_, title_, order_}) connect(field, &QLineEdit::textChanged, this, edited);
        for (auto *field : {parent_, state_}) connect(field, &QComboBox::currentIndexChanged, this, edited);
        connect(kind_, &QComboBox::currentIndexChanged, this, [this, edited] {
            updateEditorKind();
            edited();
        });
        connect(description_, &QPlainTextEdit::textChanged, this, edited);
        scopeEditor_->changed = edited;
    }


    void buildGitDialog() {
        syncDialog_ = new QDialog(this);
        syncDialog_->setObjectName("planGitDialog");
        syncDialog_->setWindowTitle(copy_("Planning Sync", "Đồng bộ kế hoạch"));
        auto *syncLayout = new QVBoxLayout(syncDialog_);
        syncLayout->setContentsMargins(14, 14, 14, 14);
        syncLayout->setSpacing(9);
        syncDialog_->setSizeGripEnabled(true);
        syncDialog_->resize(qBound(360, window()->width() - 64, 640), 1);

        auto *header = new QHBoxLayout;
        auto *icon = new QLabel;
        icon->setPixmap(dashboardOutlineIcon(DashboardGlyph::Progress, palette().color(QPalette::WindowText)).pixmap(22, 22));
        header->addWidget(icon, 0, Qt::AlignTop);
        auto *heading = new QVBoxLayout;
        heading->addWidget(caption(copy_("Planning Sync", "Đồng bộ kế hoạch"), "panelTitle"));
        heading->addWidget(caption(QFileInfo(source_.repository).fileName() + " · master"));
        header->addLayout(heading, 1);
        syncLayout->addLayout(header);

        syncBlockers_ = caption({}, "planningSyncBlockers");
        syncBlockers_->hide();
        syncLayout->addWidget(syncBlockers_);
        auto *summary = new DashboardControlRow;
        summary->setSpacing(8);
        const auto summaryCard = [summary](const QString &title, const char *name) {
            auto *frame = new QFrame;
            frame->setObjectName("planningSyncCard");
            auto *body = new QVBoxLayout(frame);
            body->setContentsMargins(10, 8, 10, 8);
            body->addWidget(caption(title));
            auto *value = caption(QStringLiteral("—"), name);
            body->addWidget(value);
            summary->addWidget(frame, 1);
            return value;
        };
        syncCount_ = summaryCard(copy_("Pending planning records", "Hồ sơ kế hoạch chờ commit"), "planningSyncCount");
        syncState_ = summaryCard(copy_("Publication status", "Trạng thái công bố"), "planningSyncStatus");
        syncLayout->addLayout(summary);

        pending_ = new QListWidget;
        pending_->setObjectName("planningPendingRecords");
        pending_->setAccessibleName(copy_("Records to include in the publication commit", "Hồ sơ sẽ đưa vào commit công bố"));
        pending_->setMaximumHeight(130);
        syncLayout->addWidget(pending_);
        pending_->hide();
        syncEmpty_ = caption(copy_("No local planning changes to select.", "Không có thay đổi kế hoạch cục bộ để chọn."));
        syncEmpty_->setObjectName("planningSyncEmpty");
        syncEmpty_->hide();
        syncLayout->addWidget(syncEmpty_);

        auto *details = new QToolButton;
        details->setObjectName("planningGitDetails");
        details->setCheckable(true);
        details->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setDashboardDisclosureIcon(details, false);
        details->setText(copy_("Technical details", "Chi tiết kỹ thuật"));
        syncLayout->addWidget(details, 0, Qt::AlignLeft);
        syncDetails_ = textArea(true, "planningPublicationPreview");
        syncLayout->addWidget(syncDetails_);
        syncDetails_->setFixedHeight(120);
        syncDetails_->hide();
        connect(details, &QToolButton::toggled, this, [this, details](bool expanded) {
            setDashboardDisclosureIcon(details, expanded);
            syncDetails_->setVisible(expanded);
            fitSyncDialog();
        });

        auto *actions = new DashboardControlRow;
        actions->setSpacing(7);
        syncRefresh_ = button(actions, copy_("Refresh status", "Làm mới trạng thái"), "planningSyncRefresh");
        syncCommit_ = button(actions, copy_("Preview master commit", "Xem trước commit vào master"), "planningPreviewCommit");
        syncPush_ = button(actions, copy_("Preview push to master", "Xem trước push lên master"), "planningPreviewPush");
        syncApply_ = button(actions, {}, "planningApplyPublication", true);
        actions->addStretch();
        auto *close = button(actions, copy_("Close", "Đóng"), "planGitClose");
        syncLayout->addLayout(actions);
        connect(syncCommit_, &QPushButton::clicked, details, [details] { details->setChecked(true); });
        connect(syncPush_, &QPushButton::clicked, details, [details] { details->setChecked(true); });
        connect(close, &QPushButton::clicked, syncDialog_, &QDialog::reject);
        connect(syncRefresh_, &QPushButton::clicked, this, [this] { synchronize("SyncStatus"); });
        connect(pending_, &QListWidget::itemChanged, this, [this] {
            syncPreview_ = {};
            syncDetails_->setPlainText(synchronizationDetails(syncStatus_));
            renderSyncStatus();
            syncControls();
            fitSyncDialog();
        });
        connect(syncCommit_, &QPushButton::clicked, this, [this] {
            auto ids = selectedRecords();
            if (!ids.isEmpty())
                synchronize("PreviewPublication", {{"operation", "commit"}, {"recordIds", ids}});
        });
        connect(syncPush_, &QPushButton::clicked, this, [this] {
            synchronize("PreviewPublication", {{"operation", "push"}});
        });
        connect(syncApply_, &QPushButton::clicked, this, [this] {
            if (busy_ || syncPreview_.value("fingerprint").toString().isEmpty()) return;
            const auto operation = syncPreview_.value("operation").toString();
            const auto question = operation == "push"
                ? copy_("Push the exact reviewed commits to origin/master?", "Push đúng các commit đã duyệt lên origin/master?")
                : copy_("Commit only the reviewed planning records on master?", "Commit đúng hồ sơ kế hoạch đã duyệt vào master?");
            const auto title = operation == "push" ? copy_("Confirm planning push", "Xác nhận push kế hoạch")
                : copy_("Confirm planning commit", "Xác nhận commit kế hoạch");
            if (QMessageBox::question(syncDialog_, title, question,
                                      QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
                QJsonObject request{{"operation", operation}, {"fingerprint", syncPreview_.value("fingerprint")}, {"confirmOwner", true}};
                if (operation == "commit")
                    request.insert("recordIds", syncPreview_.value("recordIds"));
                synchronize("Publish", request);
            }
        });
    }

    void openRequestedRecord() {
        const auto id = std::exchange(requestedRecord_, QString{});
        if (!id.isEmpty())
            focusRecord(id);
    }

    bool confirmDiscard() {
        return !dirty_ || QMessageBox::question(this, copy_("Discard unsaved edits?", "Bỏ thay đổi chưa lưu?"),
                    copy_("The saved planning record will be kept.", "Hồ sơ kế hoạch đã lưu sẽ được giữ lại."),
                    QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Discard;
    }

    QString lifecycleName(const QString &state) const {
        if (state == "archived") return copy_("Archived", "Đã lưu trữ");
        if (state == "deleted") return recovery_ ? copy_("In Trash", "Trong Thùng rác") : copy_("Deleted", "Đã xóa");
        return copy_("Active", "Đang làm việc");
    }

QString kindName(const QString &kind) const {
        if (kind == "roadmap") return copy_("Roadmap", "Lộ trình");
        if (kind == "milestone") return copy_("Milestone", "Mốc");
        return copy_("Development plan", "Kế hoạch phát triển");
    }

    QString approvalName(const QString &status) const {
        return status == "approved" ? copy_("Approved", "Đã duyệt") : copy_("Draft", "Bản nháp");
    }

    QString progressName(const QString &state) const {
        if (state == "verified") return copy_("Verified", "Đã kiểm chứng");
        if (state == "implemented") return copy_("Implemented", "Đã triển khai");
        if (state == "in-progress") return copy_("In progress", "Đang thực hiện");
        if (state == "blocked") return copy_("Blocked", "Bị chặn");
        if (state == "not-started") return copy_("Not started", "Chưa bắt đầu");
        if (state == "unverified") return copy_("Unverified", "Chưa kiểm chứng");
        if (state == "reverification-needed") return copy_("Reverification needed", "Cần kiểm chứng lại");
        return QStringLiteral("—");
    }

    void returnToList() {
        if (busy_ || !confirmDiscard()) return;
        dirty_ = needsReview_ = false;
        detailTrail_.clear();
        backToOrigin_ = false;
        ++detailPresentation_;
        views_->setCurrentWidget(listPage_);
        if (!catalogBasis_.isEmpty() && !basis_.isEmpty() && catalogBasis_ != basis_) reload();
        else controls();
        if (auto *row = items_.value(listSelection_); row && !row->isHidden()) {
            if (catalog_->currentItem() != row || catalog_->currentColumn() != listColumn_)
                catalog_->setCurrentItem(row, listColumn_);
            catalog_->setFocus(Qt::BacktabFocusReason);
        } else search_->setFocus(Qt::BacktabFocusReason);
        catalog_->verticalScrollBar()->setValue(listScroll_);
    }

    void updateEditorKind(const QString &requested = {}) {
        const auto kind = kind_->currentData().toString();
        const auto selected = requested.isNull() ? parent_->currentData().toString() : requested;
        const auto parentKind = kind == "plan" ? QString("milestone") : QString("roadmap");
        const QSignalBlocker block(parent_);
        parent_->clear();
        parent_->addItem(copy_("No parent", "Không có hồ sơ cha"), QString{});
        auto parents = planningRecords_.values();
        std::sort(parents.begin(), parents.end(), [](const auto &a, const auto &b) {
            return QString::localeAwareCompare(a.value("title").toString(), b.value("title").toString()) < 0;
        });
        for (const auto &record : std::as_const(parents)) {
            if (record.value("kind") == parentKind && record.value("lifecycle").toString("active") == "active")
                parent_->addItem(record.value("title").toString() + " · " + record.value("id").toString(), record.value("id").toString());
        }
        if (kind != "roadmap" && !selected.isEmpty() && parent_->findData(selected) < 0 && !requested.isNull())
            parent_->addItem(selected, selected);
        parent_->setCurrentIndex(kind == "roadmap" ? 0 : qMax(0, parent_->findData(selected)));
        const auto type = kind_->currentData().toString();
        for (auto *choice : editorPage_->findChildren<QPushButton *>()) {
            if (!choice->property("planTypeCard").toBool()) continue;
            choice->setEnabled(loaded_.isEmpty());
            if (choice->objectName() == "planType-" + type) choice->setChecked(true);
        }
        parent_->setVisible(kind != "roadmap");
        parentLabel_->setVisible(kind != "roadmap");
        const bool plan = kind == "plan";
        state_->setVisible(!plan);
        stateLabel_->setVisible(!plan);
        save_->setText(plan ? copy_("Save draft", "Lưu bản nháp") : copy_("Save changes", "Lưu thay đổi"));
    }

    void openEditor(const QJsonObject &record) {
        if (busy_ || recovery_) return;
        if (!editorPage_) buildEditor(preferences_);
        loadFields(record);
        needsReview_ = false;
        originalForm_ = draftRecord();
        dirty_ = false;
        editorHeading_->setText(record.value("id").toString().isEmpty()
            ? copy_("Create new record", "Tạo hồ sơ mới") : copy_("Edit planning record", "Sửa hồ sơ kế hoạch"));
        for (auto *toggle : editorPage_->findChildren<QToolButton *>())
            if (toggle->isCheckable()) toggle->setChecked(false);
        views_->setCurrentWidget(editorPage_);
        controls();
        title_->setFocus();
    }

    void newRecord(const QString &parentId = {}, const QString &childKind = {}) {
        if (views_->currentWidget() == listPage_) rememberList();
        if (busy_ || !confirmDiscard()) return;
        loaded_ = {};
        loadedActive_ = true;
        detailResult_ = {};
        basis_ = catalogBasis_;
        openEditor(QJsonObject{{"kind", childKind.isEmpty() ? "plan" : childKind},
                               {"parentId", parentId}, {"scope", "organization"}, {"status", "draft"}});
    }

    QString valuesText(const QJsonArray &values, const QString &separator = QStringLiteral(", ")) const {
        QStringList lines;
        for (const auto &value : values) {
            if (value.isString()) lines << value.toString();
            else if (value.isDouble()) lines << QString::number(value.toInt());
        }
        return lines.join(separator);
    }

    void replaceChildren(QLayout *layout, int first = 0) const {
        while (auto *child = layout->takeAt(first)) {
            if (auto *widget = child->widget()) {
                widget->hide();
                widget->deleteLater();
                widget->setParent(nullptr);
            }
            delete child;
        }
    }

    void rememberList() {
        const auto *row = catalog_->currentItem();
        listSelection_ = row ? row->data(RecordColumn, RecordIdRole).toString() : QString{};
        listColumn_ = catalog_->currentColumn();
        listScroll_ = catalog_->verticalScrollBar()->value();
    }

    DetailLocation detailLocation() const {
        DetailLocation location;
        location.id = loaded_.value("id").toString();
        location.tab = detailTabs_->currentIndex();
        location.focus = detailFocus_;
        for (size_t index = 0; index < detailSections_.size(); ++index) {
            const auto *section = detailSections_[index];
            location.scroll[index] = section->verticalScrollBar()->value();
            for (auto *toggle : section->findChildren<QToolButton *>()) {
                const auto key = toggle->property("planDisclosureKey").toString();
                if (!key.isEmpty() && toggle->isChecked()) location.expanded.insert(key);
            }
        }
        return location;
    }

    void restoreDetailLocation(const DetailLocation &location) {
        detailFocus_ = location.focus;
        for (auto *section : detailSections_)
            for (auto *toggle : section->findChildren<QToolButton *>())
                if (location.expanded.contains(toggle->property("planDisclosureKey").toString()))
                    toggle->setChecked(true);
        const auto presentation = detailPresentation_;
        QTimer::singleShot(0, this, [this, location, presentation] {
            if (presentation != detailPresentation_ || views_->currentWidget() != detailPage_) return;
            if (location.tab == detailTabs_->currentIndex() && !location.focus.isEmpty()) {
                for (auto *widget : detailSections_[location.tab]->findChildren<QWidget *>())
                    if (widget->isVisible() && widget->property("planFocusKey") == location.focus) {
                        widget->setFocus(Qt::BacktabFocusReason);
                        break;
                    }
            }
            for (size_t index = 0; index < detailSections_.size(); ++index)
                detailSections_[index]->verticalScrollBar()->setValue(location.scroll[index]);
        });
    }

    void detailLine(QVBoxLayout *layout, const QString &label, const QString &value) const {
        if (value.isEmpty()) return;
        if (!label.isEmpty()) layout->addWidget(caption(label, "planDetailLabel"));
        layout->addWidget(caption(value, "planDetailValue"));
    }

    void navigateRelated(const QString &id) {
        if (busy_ || id == loaded_.value("id") || !confirmDiscard()) return;
        const auto record = planningRecords_.value(id);
        if (recovery_ && openActiveRecord_ && !record.isEmpty() && record.value("lifecycle").toString("active") == "active") {
            openActiveRecord_(id);
            return;
        }
        call("Read", {{"id", id}}, false, {}, Navigation::Related);
    }

    bool detailMatchesCatalog(const QJsonObject &detail) const {
        return !catalogBasis_.isEmpty() && detail.value("basis") == catalogBasis_;
    }

    static QString childKind(const QJsonObject &record) {
        if (record.value("kind") == "roadmap") return QStringLiteral("milestone");
        if (record.value("kind") == "milestone") return QStringLiteral("plan");
        return {};
    }

    static bool planOrderLess(const QJsonObject &a, const QJsonObject &b) {
        const int left = a.value("order").toInt();
        const int right = b.value("order").toInt();
        return left == right ? a.value("id").toString() < b.value("id").toString() : left < right;
    }

    QString repositoryName(const QJsonObject &record) const {
        const auto repository = planningRepositoryKey(record.value("repository").toString());
        const auto scope = record.value("scope").toString(repository.isEmpty() ? "organization" : "repository");
        return scope == "organization" ? copy_("Organization", "Toàn tổ chức")
            : repository.isEmpty() ? copy_("Unassigned", "Chưa chỉ định")
            : repository.startsWith("cirnetlab/") ? repository.section('/', -1) : repository;
    }

    void relatedRecord(QVBoxLayout *layout, const QString &id, const QString &metadata = {},
                       const QString &status = {}, const QString &state = {}) {
        if (id.isEmpty()) return;
        const auto record = detailMatchesCatalog(detailResult_) ? planningRecords_.value(id) : QJsonObject{};
        const auto title = record.value("title").toString(id);
        auto *link = new PlanningRelatedButton;
        link->setText(QString(title).replace("&", "&&"));
        link->setObjectName("planRelatedRecord");
        link->setAccessibleName(title);
        link->setToolTip(title + "\n" + id);
        link->setProperty("recordId", id);
        link->setProperty("planFocusKey", "related/" + id);
        if (metadata.isEmpty()) {
            layout->addWidget(link);
        } else {
            link->setProperty("childRow", true);
            link->setAccessibleDescription(metadata + " · " + status);
            auto *row = new QHBoxLayout(link);
            row->setContentsMargins(4, 7, 6, 7);
            auto *icon = new PlanningDetailIcon(28);
            icon->setKind(record.value("kind").toString());
            row->addWidget(icon);
            auto *titleColumn = new QVBoxLayout;
            titleColumn->setSpacing(0);
            auto *heading = caption(title, "planChildTitle");
            heading->setMinimumWidth(0);
            titleColumn->addWidget(heading);
            titleColumn->addWidget(caption(metadata, "planChildRepository"));
            row->addLayout(titleColumn, 1);
            row->addWidget(detailBadge(status, state));
            row->addWidget(new PlanningChevron);
            for (auto *part : link->findChildren<QWidget *>()) {
                part->setAttribute(Qt::WA_TransparentForMouseEvents);
                part->setFocusPolicy(Qt::NoFocus);
            }
            layout->addWidget(link);
        }
        connect(link, &QPushButton::clicked, this, [this, link, id] {
            detailFocus_ = link->property("planFocusKey").toString();
            navigateRelated(id);
        });
    }

    void renderBreadcrumbs(const QJsonObject &record) {
        replaceChildren(breadcrumbs_, 2);
        auto *back = detailPage_->findChild<QPushButton *>("planBack");
        back->setAccessibleName(copy_("Back", "Quay lại"));
        back->setToolTip(back->accessibleName());
        back->setEnabled(backToOrigin_ || !detailTrail_.isEmpty());
        detailPage_->findChild<QPushButton *>("planBackToList")->setText(recovery_ ? copy_("Archive", "Lưu trữ")
            : copy_("Roadmap && Plans", "Lộ trình và kế hoạch"));

        QList<QPair<QString, QString>> ancestors;
        QSet<QString> visited{record.value("id").toString()};
        auto child = record;
        while (detailMatchesCatalog(detailResult_)) {
            const auto parentId = child.value("parentId").toString();
            if (parentId.isEmpty() || visited.contains(parentId)) break;
            visited.insert(parentId);
            const auto parent = planningRecords_.value(parentId);
            if (parent.isEmpty() || childKind(parent) != child.value("kind").toString()) {
                ancestors.prepend({{}, copy_("Parent unavailable (%1)", "Hồ sơ cha không khả dụng (%1)").arg(parentId)});
                break;
            }
            ancestors.prepend({parentId, parent.value("title").toString(parentId)});
            child = parent;
        }

        for (const auto &[id, title] : std::as_const(ancestors)) {
            breadcrumbs_->addWidget(new PlanningChevron);
            if (id.isEmpty()) {
                auto *missing = caption(fontMetrics().elidedText(title, Qt::ElideRight, 210), "planBreadcrumbCurrent");
                missing->setWordWrap(false);
                missing->setToolTip(title);
                breadcrumbs_->addWidget(missing);
                continue;
            }
            auto *part = button(breadcrumbs_, fontMetrics().elidedText(title, Qt::ElideRight, 185).replace("&", "&&"),
                                "planBreadcrumbAncestor");
            part->setAccessibleName(title);
            part->setToolTip(title);
            part->setProperty("recordId", id);
            connect(part, &QPushButton::clicked, this, [this, id] { navigateRelated(id); });
        }
        breadcrumbs_->addWidget(new PlanningChevron);
        const auto id = record.value("id").toString();
        const auto title = record.value("title").toString(id);
        auto *current = caption(fontMetrics().elidedText(title, Qt::ElideRight, 230), "planBreadcrumbCurrent");
        current->setWordWrap(false);
        current->setToolTip(title);
        current->setAccessibleName(title);
        breadcrumbs_->addWidget(current);
    }

    QLabel *detailBadge(const QString &label, const QString &state) const {
        auto *badge = caption(label, "planRecordBadge");
        badge->setWordWrap(false);
        badge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        const auto tone = state == "approved" || state == "verified" ? "good"
            : state == "blocked" || state == "deleted" ? "bad"
            : state == "reverification-needed" || state == "archived" ? "warning"
            : state == "in-progress" || state == "implemented" ? "active" : "neutral";
        badge->setProperty("tone", tone);
        return badge;
    }

    QVBoxLayout *detailCard(QVBoxLayout *owner, const QString &heading) const {
        auto *frame = card(owner);
        frame->setObjectName("planRecordSection");
        auto *layout = new QVBoxLayout(frame);
        layout->setContentsMargins(12, 10, 12, 10);
        layout->setSpacing(7);
        if (!heading.isEmpty()) layout->addWidget(caption(heading, "planRecordSectionTitle"));
        return layout;
    }

     void copyableDetail(QVBoxLayout *owner, const QString &title, const QString &value) {
        if (value.isEmpty()) return;
        owner->addWidget(caption(title, "planDetailLabel"));
        auto *row = new QHBoxLayout;
        if (value.contains('\n')) {
            auto *full = textArea(true, "planFullValue");
            full->setPlainText(value);
            full->setAccessibleName(title);
            full->setFixedHeight(qMin(5, full->blockCount()) * fontMetrics().lineSpacing() + 14);
            row->addWidget(full, 1);
        } else {
            auto *field = new QLineEdit(value);
            field->setReadOnly(true);
            field->setAccessibleName(title);
            field->setCursorPosition(0);
            field->setToolTip(value);
            row->addWidget(field, 1);
        }
        auto *copy = button(row, copy_("Copy", "Sao chép"), "planCopyValue");
        copy->setAccessibleName(copy_("Copy %1", "Sao chép %1").arg(title));
        connect(copy, &QPushButton::clicked, this, [value] { QApplication::clipboard()->setText(value); });
        owner->addLayout(row);
    }

    void renderDetail() {
        const auto zone = planningTimeZone(preferences_);
        displayZone_ = zone.id();
        auto record = detailResult_.value("record").toObject();
        const auto metadata = detailResult_.value("recordMeta").toObject();
        record.insert("meta", metadata);
        const auto lifecycle = detailResult_.value("lifecycle").toString("active");
        ++detailPresentation_;
        renderBreadcrumbs(record);
        const auto kind = record.value("kind").toString();
        const auto id = record.value("id").toString();
        const bool plan = kind == "plan";
        detailIcon_->setKind(kind);
        detailTitle_->setText(record.value("title").toString(id));
        detailTitle_->setToolTip(id);
        detailMeta_->setText(copy_("%1 · %2 · Revision %3", "%1 · %2 · Phiên bản %3")
            .arg(kindName(kind), repositoryName(record), QString::number(metadata.value("revisionNumber").toInt())));
        replaceChildren(detailBadges_);
        const auto approval = record.value("status").toString();
        detailBadges_->addWidget(lifecycle == "active" ? detailBadge(approvalName(approval), approval)
                                                      : detailBadge(lifecycleName(lifecycle), lifecycle));
        if (plan && lifecycle == "active") {
            const auto state = developmentState(record, detailResult_.value("planMetric").toObject());
            detailBadges_->addWidget(detailBadge(progressName(state), state));
        }

        const auto expectedKind = childKind(record);
        const bool scoped = detailMatchesCatalog(detailResult_);
        QList<QJsonObject> children;
        if (!plan && scoped) {
            for (const auto &other : std::as_const(planningRecords_))
                if (other.value("parentId") == id && other.value("kind") == expectedKind
                    && (recovery_ || other.value("lifecycle").toString("active") == "active"))
                    children.append(other);
            std::sort(children.begin(), children.end(), planOrderLess);
        }
        const auto childLabel = kind == "roadmap" ? copy_("Milestones", "Mốc")
            : copy_("Development plans", "Kế hoạch phát triển");
        detailTabs_->setTabText(0, copy_("Overview", "Tổng quan"));
        detailTabs_->setTabText(1, plan ? copy_("Requirements && criteria", "Yêu cầu và tiêu chí")
            : scoped ? QString("%1 (%2)").arg(childLabel).arg(children.size()) : childLabel);
        detailTabs_->setTabText(2, copy_("Revision history", "Lịch sử phiên bản"));

        std::array<QVBoxLayout *, 3> content{};
        for (int i = 0; i < int(content.size()); ++i) {
            content[i] = static_cast<QVBoxLayout *>(detailSections_[i]->widget()->layout());
            replaceChildren(content[i]);
        }

        if (plan && openProgress_) {
            auto *progress = button(content[0], copy_("Open Progress && Changelog", "Mở Tiến độ và nhật ký"), "planProgressLink");
            content[0]->setAlignment(progress, Qt::AlignLeft);
            connect(progress, &QPushButton::clicked, this, [this, id] { openProgress_(id); });
        }
        const auto description = record.value("description").toString();
        const auto priority = record.value("priority").toString();
        if (!description.trimmed().isEmpty() || !priority.trimmed().isEmpty()) {
            auto *overview = detailCard(content[0], {});
            detailLine(overview, copy_("Description", "Mô tả"), description);
            detailLine(overview, copy_("Priority", "Ưu tiên"), priority);
        }

        const auto addChild = [this, &expectedKind](QVBoxLayout *section, const QJsonObject &child) {
            if (recovery_) {
                const auto lifecycle = child.value("lifecycle").toString("active");
                relatedRecord(section, child.value("id").toString(), repositoryName(child), lifecycleName(lifecycle), lifecycle);
                return;
            }
            const auto state = expectedKind == "plan" ? developmentState(child) : child.value("status").toString();
            const auto status = expectedKind == "plan" ? progressName(state) : approvalName(state);
            relatedRecord(section, child.value("id").toString(), repositoryName(child), status, state);
        };
        if (!plan) {
            const auto empty = recovery_ ? copy_("No retained child records.", "Không có hồ sơ con được giữ lại.")
                                          : copy_("No active child records.", "Không có hồ sơ con đang hoạt động.");
            auto *list = detailCard(content[1], {});
            for (const auto &child : std::as_const(children)) addChild(list, child);
            if (!scoped)
                detailLine(list, {}, copy_("Child records are unavailable for this snapshot.",
                    "Không có dữ liệu hồ sơ con cho bản chụp này."));
            else if (children.isEmpty())
                detailLine(list, {}, empty);
            if (scoped) {
                const auto heading = kind == "roadmap" ? copy_("Milestone summary (%1)", "Tóm tắt mốc (%1)")
                    : copy_("Development plan summary (%1)", "Tóm tắt kế hoạch phát triển (%1)");
                auto *summary = detailCard(content[0], heading.arg(children.size()));
                for (qsizetype i = 0; i < qMin<qsizetype>(children.size(), 3); ++i) addChild(summary, children[i]);
                if (children.isEmpty())
                    detailLine(summary, {}, empty);
                else if (children.size() > 3) {
                    const auto label = kind == "roadmap" ? copy_("View all %1 milestones", "Xem cả %1 mốc")
                        : copy_("View all %1 plans", "Xem cả %1 kế hoạch");
                    auto *all = button(summary, label.arg(children.size()), "planViewAllChildren");
                    summary->setAlignment(all, Qt::AlignLeft);
                    connect(all, &QPushButton::clicked, detailTabs_, [this] {
                        detailTabs_->setCurrentIndex(1);
                        detailSections_[1]->verticalScrollBar()->setValue(0);
                    });
                }
            }
        }

        QStringList dependencies;
        for (const auto &dependency : record.value("dependencies").toArray()) dependencies << dependency.toString();
        dependencies.removeAll(QString{});
        dependencies.removeDuplicates();
        if (!dependencies.isEmpty()) {
            auto *section = detailCard(content[0], copy_("Dependencies", "Phụ thuộc"));
            for (const auto &dependency : std::as_const(dependencies)) relatedRecord(section, dependency);
        }

        const auto specification = record.value("specificationPath").toString();
        const auto specificationText = record.value("specification").toString();
        const auto provenance = metadata.value("referenceProvenance").toObject();
        auto paths = provenance.keys();
        for (const auto &path : record.value("references").toArray()) paths.append(path.toString());
        if (!specification.isEmpty()) paths.append(specification);
        paths.removeAll(QString{});
        paths.removeDuplicates();
        paths.sort();
        if (!paths.isEmpty() || (!specificationText.isEmpty() && specificationText != specification)) {
            auto *section = detailCard(content[0], copy_("Document references (%1)", "Tài liệu tham chiếu (%1)").arg(paths.size()));
            if (!specificationText.isEmpty() && specificationText != specification)
                detailLine(section, copy_("Specification", "Đặc tả"), specificationText);
            for (const auto &path : std::as_const(paths)) {
                const auto reference = provenance.value(path).toObject();
                const auto sourceKind = reference.value("source").toString();
                const auto origin = sourceKind == "management-worktree" ? copy_("Management worktree", "Worktree quản lý")
                    : sourceKind == "declared-repository-revision" ? copy_("Declared repository revision", "Phiên bản kho mã đã khai báo")
                    : copy_("Unavailable", "Không khả dụng");
                const auto tooltip = path + "\n" + origin;
                auto *source = disclosure(section, fontMetrics().elidedText(QFileInfo(path).fileName(), Qt::ElideRight, 285),
                    "planReferenceDetails", "reference/" + path);
                section->itemAt(section->count() - 2)->widget()->setToolTip(tooltip);
                if (path == specification) detailLine(source, {}, copy_("Specification file", "Tệp đặc tả"));
                detailLine(source, copy_("Source", "Nguồn"), origin);
                detailLine(source, copy_("Repository", "Kho mã"), reference.value("repository").toString());
                copyableDetail(source, copy_("Path", "Đường dẫn"), path);
                copyableDetail(source, copy_("Revision", "Phiên bản"), reference.value("revision").toString());
                copyableDetail(source, QStringLiteral("SHA-256"), reference.value("sha256").toString());
            }
        }

        const auto revision = record.value("revision").toString();
        const auto implementation = valuesText(record.value("paths").toArray(), "\n");
        const auto checkpoint = record.value("checkpointKey").toString();
        const auto repository = record.value("repository").toString();
        const bool qualifiedRepository = !repository.isEmpty() && repository != repositoryName(record);
        if (!revision.isEmpty() || !implementation.isEmpty() || !checkpoint.isEmpty() || qualifiedRepository) {
            auto *technical = disclosure(content[0], copy_("Technical metadata", "Thông tin kỹ thuật"),
                "planDetailTechnical", "technical");
            if (qualifiedRepository) copyableDetail(technical, copy_("Repository", "Kho mã"), repository);
            copyableDetail(technical, copy_("Exact revision", "Revision đầy đủ"), revision);
            copyableDetail(technical, copy_("Implementation paths", "Đường dẫn triển khai"), implementation);
            copyableDetail(technical, copy_("Checkpoint key", "Khóa checkpoint"), checkpoint);
        }

        const auto requirements = record.value("requirements").toArray();
        const auto criteria = record.value("acceptanceCriteria").toArray();
        if (plan || !requirements.isEmpty() || !criteria.isEmpty()) {
            auto *sections = plan ? content[1] : disclosure(content[1],
                copy_("Requirements && criteria", "Yêu cầu và tiêu chí"), "planGroupCriteria", "group-criteria");
            const auto [requirementsColumn, criteriaColumn] = detailColumns(sections);
            renderCriteria(requirementsColumn, copy_("Requirements", "Yêu cầu"), requirements, {});
            renderCriteria(criteriaColumn, copy_("Acceptance criteria", "Tiêu chí nghiệm thu"), criteria,
                detailResult_.value("planMetric").toObject().value("criteriaIssues").toArray());
        }
        auto *history = content[2];
        detailLine(history, copy_("Current revision", "Phiên bản hiện tại"), planningDateLabel(metadata.value("savedAt").toString(), zone));
        const auto versions = detailResult_.value("history").toArray();
        for (int i = versions.size() - 1; i >= 0; --i) {
            const auto version = versions.at(i).toObject();
            const auto former = version.value("record").toObject();
            auto *section = disclosure(history, copy_("Revision %1 · %2", "Phiên bản %1 · %2")
                .arg(version.value("revisionNumber").toInt()).arg(planningDateLabel(version.value("savedAt").toString(), zone)),
                "", "history/" + QString::number(i));
            detailLine(section, {}, former.value("title").toString());
            detailLine(section, copy_("Description", "Mô tả"), former.value("description").toString());
            detailLine(section, copy_("Status", "Trạng thái"), version.contains("lifecycle")
                ? lifecycleName(version.value("lifecycle").toString()) : approvalName(former.value("status").toString()));
            for (const auto &[field, label] : Fields{{"repository", copy_("Repository", "Kho mã")},
                     {"revision", copy_("Exact revision", "Revision đầy đủ")}, {"parentId", copy_("Parent", "Hồ sơ cha")},
                     {"priority", copy_("Priority", "Ưu tiên")}, {"checkpointKey", copy_("Checkpoint key", "Khóa checkpoint")},
                     {"specificationPath", copy_("Specification path", "Đường dẫn đặc tả")},
                     {"specification", copy_("Specification", "Đặc tả")}})
                detailLine(section, label, former.value(field).toString());
            for (const auto &[field, label] : Fields{{"paths", copy_("Implementation paths", "Đường dẫn triển khai")},
                     {"dependencies", copy_("Dependency IDs", "ID phụ thuộc")}, {"references", copy_("Reference files", "Tệp tham chiếu")}})
                detailLine(section, label, valuesText(former.value(field).toArray(), "\n"));
            for (const auto &field : {QString("requirements"), QString("acceptanceCriteria")})
                for (const auto &value : former.value(field).toArray()) {
                    const auto row = value.toObject();
                    detailLine(section, row.value("id").toString(), row.value("text").toString());
                }
        }
        const auto amendment = detailResult_.value("amendment").toObject();
        for (const auto &[field, label] : Fields{{"addedCriteria", copy_("Added criteria", "Tiêu chí đã thêm")},
                 {"changedCriteria", copy_("Changed criteria", "Tiêu chí đã đổi")},
                 {"removedCriteria", copy_("Removed criteria", "Tiêu chí đã xóa")}})
            detailLine(history, label, valuesText(amendment.value(field).toArray()));
        for (auto *layout : content) layout->addStretch();
        fitDetailColumns();
    }

    void refreshDetailPresentation() {
        const auto location = detailLocation();
        renderDetail();
        restoreDetailLocation(location);
    }

    void fitDetailColumns() {
        const bool wide = width() >= QFontMetrics(font()).horizontalAdvance(QString(76, QLatin1Char('n')));
        for (auto *columns : findChildren<QBoxLayout *>("planDetailColumns"))
            columns->setDirection(wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    }

    std::pair<QVBoxLayout *, QVBoxLayout *> detailColumns(QVBoxLayout *owner) {
        auto *panel = new QWidget;
        auto *columns = new QBoxLayout(QBoxLayout::TopToBottom, panel);
        columns->setObjectName("planDetailColumns");
        columns->setContentsMargins(0, 0, 0, 0);
        columns->setSpacing(16);
        auto *first = new QVBoxLayout;
        auto *second = new QVBoxLayout;
        columns->addLayout(first, 3);
        columns->addLayout(second, 2);
        owner->addWidget(panel);
        return {first, second};
    }

    void renderCriteria(QVBoxLayout *column, const QString &heading, const QJsonArray &entries, const QJsonArray &issues) {
        column->addWidget(caption(heading, "panelTitle"));
        if (entries.isEmpty()) detailLine(column, {}, copy_("No entries recorded.", "Chưa có mục nào được ghi."));
        for (const auto &value : entries) {
            const auto row = value.toObject();
            detailLine(column, row.value("id").toString(), row.value("text").toString());
            detailLine(column, {}, valuesText(row.value("requirementIds").toArray()));
            if (row.value("referencePaths").isArray())
                detailLine(column, copy_("Evidence references", "Tham chiếu bằng chứng"),
                           row.value("referencePaths").toArray().isEmpty() ? copy_("None", "Không có")
                               : valuesText(row.value("referencePaths").toArray()));
            for (const auto &issue : issues)
                if (issue.toObject().value("criterionId") == row.value("id"))
                    detailLine(column, {}, evidenceBasisReason(copy_, issue.toObject()));
        }
        column->addStretch();
    }

    void showRoadmapMenu(const QString &id, const QPoint &globalPosition) {
        if (busy_ || !planningRecords_.contains(id)) return;
        const auto record = planningRecords_.value(id);
        const auto kind = record.value("kind").toString();
        const auto active = record.value("lifecycle").toString("active") == "active";
        QMenu menu(this);
        menu.setObjectName("roadmapContextMenu");
        const auto addAction = [&menu](const QString &label, const char *name, DashboardGlyph glyph) {
            auto *action = menu.addAction(dashboardMenuIcon(glyph, menu), label);
            action->setObjectName(name);
            return action;
        };
        connect(addAction(copy_("Open", "Mở"), "roadmapOpen", DashboardGlyph::Open), &QAction::triggered, &menu,
                [this, id, active] {
                    if (active && recovery_ && openActiveRecord_) openActiveRecord_(id);
                    else focusRecord(id, false, recovery_);
                });
        if (recovery_ && (active || !catalogError_.isEmpty())) {
            menu.exec(globalPosition);
            return;
        }
        if (active) {
            connect(addAction(copy_("Edit", "Chỉnh sửa"), "roadmapEdit", DashboardGlyph::Edit), &QAction::triggered, &menu,
                    [this, id] { focusRecord(id, true); });
            if (kind != "plan") {
                connect(addAction(copy_("Add child", "Thêm hồ sơ con"), "roadmapAddChild", DashboardGlyph::Add), &QAction::triggered, &menu,
                        [this, id, kind] { newRecord(id, kind == "roadmap" ? "milestone" : "plan"); });
            }
            menu.addSeparator();
            connect(addAction(copy_("Archive", "Lưu trữ"), "roadmapArchive", DashboardGlyph::Archive), &QAction::triggered, &menu,
                    [this, id] { previewLifecycle(id, "Archive"); });
            connect(addAction(copy_("Move to Trash", "Chuyển vào Thùng rác"), "roadmapDelete", DashboardGlyph::Trash), &QAction::triggered, &menu,
                    [this, id] { previewLifecycle(id, "Delete"); });
        } else {
            connect(addAction(copy_("Restore", "Khôi phục"), "roadmapRestore", DashboardGlyph::Restore), &QAction::triggered, &menu,
                    [this, id] { previewLifecycle(id, "Restore"); });
            if (recovery_ && record.value("lifecycle") == "archived")
                connect(addAction(copy_("Move to Trash", "Chuyển vào Thùng rác"), "roadmapDelete", DashboardGlyph::Trash), &QAction::triggered, &menu,
                        [this, id] { previewLifecycle(id, "Delete"); });
        }
        menu.addSeparator();
        connect(addAction(copy_("Permanently delete…", "Xóa vĩnh viễn…"), "roadmapPermanentDelete", DashboardGlyph::Remove),
                &QAction::triggered, &menu, [this, id] { previewPermanentDelete({id}); });
        menu.exec(globalPosition);
    }

    bool archivePreviewCurrent(const QString &basis, bool fromTrash) {
        if (!recovery_ || (isVisible() && trash_ == fromTrash && catalogError_.isEmpty() && basis == catalogBasis_)) return true;
        status_->setText(copy_("Archive changed. Refresh and review a new preview.",
                               "Kho lưu trữ đã đổi. Hãy làm mới và xem lại bản xem trước."));
        return false;
    }

    void previewLifecycle(const QString &id, const QString &operation) {
        const bool fromTrash = trash_;
        busy_ = true;
        controls();
        status_->setText(copy_("Checking affected records…", "Đang kiểm tra hồ sơ bị ảnh hưởng…"));
        invoke(this, source_, copy_, Workflow::planning, "PreviewLifecycle", {{"id", id}, {"operation", operation}}, {},
               [this, id, operation, fromTrash](const auto &reply, const auto &error) {
            busy_ = false;
            controls();
            if (reply.value("status") != "PASS") {
                status_->setText(responseMessage(reply, error));
                return;
            }
            const auto result = reply.value("result").toObject();
            const auto blocked = !result.value("canApply").toBool();
            const auto title = operation == "Archive" ? copy_("Archive planning record", "Lưu trữ hồ sơ kế hoạch")
                : operation == "Delete" ? copy_("Move planning record to Trash", "Chuyển hồ sơ kế hoạch vào Thùng rác")
                                        : copy_("Restore planning record", "Khôi phục hồ sơ kế hoạch");
            const auto basis = result.value("basis").toString();
            if (basis.isEmpty() || result.value("id") != id) {
                status_->setText(copy_("The lifecycle preview could not be verified.", "Không xác minh được bản xem trước."));
                return;
            }
            if (!archivePreviewCurrent(basis, fromTrash)) return;
            const auto scope = copy_("%1 (%2), revision %3  ·  %4 → %5", "%1 (%2), phiên bản %3  ·  %4 → %5")
                .arg(result.value("title").toString(), id, QString::number(result.value("revisionNumber").toInt()),
                     lifecycleName(result.value("lifecycle").toString()), lifecycleName(result.value("targetLifecycle").toString()));
            QStringList blockers;
            for (const auto &item : result.value("blockers").toArray()) {
                const auto record = item.toObject();
                const auto relationship = record.value("relationship").toString();
                const auto label = relationship == "child" ? copy_("Active child", "Hồ sơ con đang hoạt động")
                    : relationship == "dependent" ? copy_("Active dependent", "Hồ sơ phụ thuộc đang hoạt động")
                    : relationship == "parent" ? copy_("Inactive parent", "Hồ sơ cha chưa khôi phục")
                                               : copy_("Inactive dependency", "Hồ sơ được tham chiếu chưa khôi phục");
                blockers.append(QStringLiteral("%1 · %2 (%3)").arg(label, record.value("title").toString(),
                                                                   record.value("id").toString()));
            }
            const auto outcome = blockers.isEmpty()
                ? copy_("This action is unavailable for the current state.", "Thao tác không khả dụng ở trạng thái hiện tại.")
                : copy_("%1 related record(s) block this action.", "Có %1 hồ sơ liên quan đang chặn thao tác.").arg(blockers.size());
            QMessageBox dialog(blocked ? QMessageBox::Warning : QMessageBox::Question, title, scope,
                               blocked ? QMessageBox::Ok : QMessageBox::Yes | QMessageBox::Cancel, this);
            dialog.setObjectName("roadmapLifecycleConfirmation");
            dialog.setTextFormat(Qt::PlainText);
            dialog.setDefaultButton(blocked ? QMessageBox::Ok : QMessageBox::Cancel);
            dialog.setInformativeText(blocked ? outcome + (blockers.isEmpty() ? QString{} : "\n" + blockers.first())
                : recovery_ ? copy_("Creates revision %1. Earlier revisions and evidence remain available.",
                                    "Tạo phiên bản %1. Các phiên bản trước và bằng chứng vẫn còn.").arg(result.value("revisionNumber").toInt() + 1)
                : copy_("Only this record changes. Earlier revisions and evidence remain available.",
                        "Chỉ hồ sơ này thay đổi. Lịch sử phiên bản và bằng chứng vẫn có thể xem."));
            if (recovery_ && !blocked) {
                auto *confirm = dialog.button(QMessageBox::Yes);
                confirm->setText(operation == "Restore" ? copy_("Restore", "Khôi phục") : copy_("Move to Trash", "Chuyển vào Thùng rác"));
                if (operation == "Delete") confirm->setProperty("destructive", true);
            }
            if (!blockers.isEmpty()) dialog.setDetailedText(blockers.join('\n'));
            status_->setText(blocked ? copy_("Blocked · %1", "Bị chặn · %1").arg(outcome)
                                     : copy_("Preview · %1", "Xem trước · %1").arg(scope));
            const auto choice = dialog.exec();
            if (blocked) return;
            if (choice != QMessageBox::Yes || !confirmDiscard()) {
                status_->setText(copy_("Lifecycle change cancelled.", "Đã hủy thay đổi vòng đời."));
                return;
            }
            if (archivePreviewCurrent(basis, fromTrash))
                call(operation, {{"id", id}, {"basis", basis}, {"confirmOwner", true}});
        });
    }

    void previewPermanentDelete(QStringList ids) {
        if (busy_ || ids.isEmpty()) return;
        ids.sort();
        const bool fromTrash = trash_;
        busy_ = true;
        controls();
        status_->setText(copy_("Checking deletion eligibility…", "Đang kiểm tra điều kiện xóa…"));
        const auto selection = QJsonArray::fromStringList(ids);
        invoke(this, source_, copy_, Workflow::planning, "PreviewLifecycle",
               {{"operation", "PermanentDelete"}, {"recordIds", selection}}, {},
               [this, selection, fromTrash](const auto &reply, const auto &error) {
            busy_ = false;
            controls();
            if (reply.value("status") != "PASS") {
                status_->setText(responseMessage(reply, error));
                return;
            }
            const auto result = reply.value("result").toObject();
            const auto basis = result.value("basis").toString();
            const auto records = result.value("records").toArray();
            const auto fingerprint = result.value("fingerprint").toString();
            if (basis.isEmpty() || fingerprint.isEmpty() || result.value("recordIds") != selection || records.size() != selection.size()) {
                status_->setText(copy_("The deletion preview could not be verified.", "Không xác minh được bản xem trước thao tác xóa."));
                return;
            }
            if (!archivePreviewCurrent(basis, fromTrash)) return;
            QStringList details;
            for (const auto &entry : records) {
                const auto record = entry.toObject();
                details.append(copy_("%1 (%2) · %3 revisions · %4 → Removed", "%1 (%2) · %3 phiên bản · %4 → Đã loại bỏ")
                    .arg(record.value("title").toString(), record.value("id").toString())
                    .arg(record.value("revisionCount").toInt())
                    .arg(lifecycleName(record.value("lifecycle").toString())));
            }
            const QMap<QString, QString> reasons{

                {"checkpoint", copy_("A saved revision links to a checkpoint.", "Một phiên bản đã lưu liên kết với checkpoint.")},
                {"approved-revision", copy_("A saved revision was approved.", "Một phiên bản đã lưu từng được phê duyệt.")},
                {"progress-evidence", copy_("Recorded progress or evidence must be preserved.", "Cần giữ tiến độ hoặc bằng chứng đã ghi nhận.")},
                {"child", copy_("A retained child revision uses this parent.", "Phiên bản hồ sơ con còn giữ đang dùng hồ sơ cha này.")},
                {"dependent", copy_("A retained revision depends on this record.", "Một phiên bản còn giữ phụ thuộc vào hồ sơ này.")},
                {"ledger-conflict", copy_("The working ledger conflicts with its committed history.", "Sổ làm việc xung đột với lịch sử đã commit.")},
                {"committed-reference", copy_("Committed records still reference this selection.", "Hồ sơ đã commit vẫn tham chiếu đến mục đã chọn.")}
            };
            for (const auto &entry : result.value("blockers").toArray()) {
                const auto blocker = entry.toObject();
                const auto relationship = blocker.value("relationship").toString();
                QStringList parts{blocker.value("id").toString(), reasons.value(relationship, relationship),
                    blocker.value("sourceId").toString()};
                if (blocker.contains("revisionNumber"))
                    parts.append(copy_("Revision %1", "Phiên bản %1").arg(blocker.value("revisionNumber").toInt()));
                parts.removeAll(QString{});
                details.append(parts.join(" · "));
            }
            const bool allowed = result.value("canApply").toBool();
            const auto message = allowed
                ? copy_("Remove %1 record(s) and their revisions from the current ledger? They cannot be restored from Trash.",
                        "Xóa %1 hồ sơ và các phiên bản khỏi sổ hiện tại? Sau đó không thể khôi phục từ Thùng rác.").arg(records.size())
                : copy_("Permanent deletion is blocked for this selection.", "Không thể xóa vĩnh viễn các mục đã chọn.");
            QMessageBox dialog(allowed ? QMessageBox::Warning : QMessageBox::Information,
                copy_("Permanent deletion", "Xóa vĩnh viễn"), message,
                allowed ? QMessageBox::Yes | QMessageBox::Cancel : QMessageBox::Ok, this);
            dialog.setObjectName("planningPermanentDeleteConfirmation");
            dialog.setTextFormat(Qt::PlainText);
            dialog.setInformativeText(details.mid(0, 5).join('\n'));
            dialog.setDetailedText(details.join('\n'));
            dialog.setDefaultButton(allowed ? QMessageBox::Cancel : QMessageBox::Ok);
            if (allowed) {
                auto *confirm = dialog.button(QMessageBox::Yes);
                confirm->setText(copy_("Permanently delete", "Xóa vĩnh viễn"));
                confirm->setProperty("destructive", true);
            }
            status_->setText(allowed ? copy_("Permanent deletion preview", "Xem trước thao tác xóa vĩnh viễn") : message);
            const auto choice = dialog.exec();
            if (!allowed) return;
            if (choice != QMessageBox::Yes) {
                status_->setText(copy_("Permanent deletion cancelled.", "Đã hủy thao tác xóa vĩnh viễn."));
                return;
            }
            if (archivePreviewCurrent(basis, fromTrash))
                call("PermanentDelete", {{"recordIds", selection}, {"basis", basis}, {"fingerprint", fingerprint}, {"confirmOwner", true}});
        });
    }

    void updateRepositoryChoices() {
        QMap<QString, QString> choices;
        const auto add = [&](const QString &repository) {
            const auto key = planningRepositoryKey(repository);
            if (key.isEmpty()) return;
            choices.insert(key, key.startsWith("cirnetlab/") ? key.section('/', -1) : key);
        };
        for (const auto &binding : std::as_const(registryRepositories_))
            add(binding.identity.isEmpty() ? QFileInfo(binding.path).fileName() : binding.identity);
        for (const auto &record : std::as_const(planningRecords_)) add(record.value("repository").toString());

        const auto previous = repositoryFilter_->currentData().toString();
        const QSignalBlocker pause(repositoryFilter_);
        repositoryFilter_->clear();
        repositoryFilter_->addItem(copy_("All repositories", "Mọi kho mã"));
        repositoryFilter_->addItem(copy_("Organization", "Toàn tổ chức"), "organization");
        for (auto i = choices.cbegin(); i != choices.cend(); ++i)
            repositoryFilter_->addItem(i.value(), i.key());
        repositoryFilter_->setCurrentIndex(qMax(0, repositoryFilter_->findData(previous)));
    }

    void rebuildRoadmap() {
        const auto type = typeFilter_->currentData().toString();
        const bool archived = recovery_;
        const auto search = search_->text().trimmed();
        const auto repoFilter = repositoryFilter_->currentData().toString();
        const bool planFilters = !archived && (type.isEmpty() || type == "plan");
        stateFilter_->setVisible(planFilters);
        approvalFilter_->setVisible(planFilters);
        const auto stateFilter = planFilters ? stateFilter_->currentData().toString() : QString{};
        const auto approval = planFilters ? approvalFilter_->currentData().toString() : QString{};
        const auto sort = sort_->currentData().toString();
        fitPlanningFilters();
        auto records = planningRecords_.values();
        std::sort(records.begin(), records.end(), [&sort, archived](const auto &a, const auto &b) {
            if (!archived) {
                const auto kindRank = [](const QJsonObject &record) {
                    const auto kind = record.value("kind");
                    return kind == "roadmap" ? 0 : kind == "milestone" ? 1 : 2;
                };
                const int left = kindRank(a), right = kindRank(b);
                if (left != right) return left < right;
            }
            if (archived && sort != "title") {
                const auto left = QDateTime::fromString(a.value("meta").toObject().value("savedAt").toString(), Qt::ISODateWithMs);
                const auto right = QDateTime::fromString(b.value("meta").toObject().value("savedAt").toString(), Qt::ISODateWithMs);
                if (left.isValid() != right.isValid()) return left.isValid();
                if (left.isValid() && left != right) return sort == "oldest" ? left < right : left > right;
            } else if (sort == "title") {
                const int title = QString::localeAwareCompare(a.value("title").toString(), b.value("title").toString());
                if (title != 0) return title < 0;
            } else if (sort == "latest") {
                const auto left = a.value("meta").toObject().value("savedAt").toString();
                const auto right = b.value("meta").toObject().value("savedAt").toString();
                if (left != right) return left > right;
            }
            return archived ? a.value("id").toString() < b.value("id").toString() : planOrderLess(a, b);
        });

        QHash<QString, int> children;
        QSet<QString> matches;
        const auto activeLifecycle = trash_ ? QStringLiteral("deleted") : QStringLiteral("archived");
        const auto zone = archived ? planningTimeZone(preferences_) : QTimeZone{};
        int available = 0;
        for (const auto &row : std::as_const(records)) {
            const auto id = row.value("id").toString();
            const auto parent = row.value("parentId").toString();
            const auto lifecycle = row.value("lifecycle").toString("active");
            const bool active = lifecycle == "active";
            const auto parentActive = planningRecords_.value(parent).value("lifecycle").toString("active") == "active";
            if (!parent.isEmpty() && (archived || active == parentActive)) ++children[parent];
            if (archived && lifecycle == activeLifecycle) ++available;
            const auto kind = row.value("kind").toString();
            const auto rawRepository = row.value("repository").toString();
            const auto repository = planningRepositoryKey(rawRepository);
            const auto scope = row.value("scope").toString(repository.isEmpty() ? "organization" : "repository");
            const auto development = developmentState(row);
            if ((!repoFilter.isEmpty() && (repoFilter == "organization" ? scope != "organization" : repoFilter != repository))
                || (!search.isEmpty() && !(row.value("title").toString() + ' ' + id + ' ' + rawRepository + ' ' + repository)
                    .contains(search, Qt::CaseInsensitive))) continue;
            if (!type.isEmpty() && type != kind) continue;
            if (archived) {
                if (lifecycle == activeLifecycle) matches.insert(id);
            } else if (active && (approval.isEmpty() || (kind == "plan" && row.value("status") == approval))
                && (stateFilter.isEmpty() || (kind == "plan" && development == stateFilter))) {
                matches.insert(id);
            }
        }

        const auto count = matches.size();
        const bool filtering = !type.isEmpty() || !search.isEmpty() || !repoFilter.isEmpty() || !stateFilter.isEmpty() || !approval.isEmpty();
        auto shown = matches;
        if (!archived) {
            for (const auto &id : std::as_const(matches)) {
                auto parent = planningRecords_.value(id).value("parentId").toString();
                while (planningRecords_.contains(parent) && !shown.contains(parent)
                    && planningRecords_.value(parent).value("lifecycle").toString("active") == "active") {
                    shown.insert(parent);
                    parent = planningRecords_.value(parent).value("parentId").toString();
                }
            }
        }

        const auto selected = catalog_->currentItem() ? catalog_->currentItem()->data(0, RecordIdRole).toString() : QString{};
        QSet<QString> selection;
        if (archived)
            for (auto *item : catalog_->selectedItems()) selection.insert(item->data(0, RecordIdRole).toString());
        const int scroll = catalog_->verticalScrollBar()->value();
        const QSignalBlocker quiet(catalog_);
        catalog_->setUpdatesEnabled(false);
        catalog_->setHeaderLabels({copy_("Record", "Hồ sơ"), copy_("Repository", "Kho mã"),
            archived ? (trash_ ? copy_("Trashed at", "Ngày vào Thùng rác") : copy_("Archived at", "Ngày lưu trữ"))
                     : copy_("Development status", "Trạng thái phát triển"), copy_("Action", "Thao tác")});
        for (const auto &record : std::as_const(records)) {
            const auto id = record.value("id").toString();
            if (items_.contains(id)) continue;
            auto *item = new PlanningItem;
            item->setData(0, RecordIdRole, id);
            items_.insert(id, item);
            catalog_->addTopLevelItem(item);
        }
        for (qsizetype i = 0; i < records.size(); ++i) {
            const auto &record = records.at(i);
            const auto id = record.value("id").toString();
            const auto kind = record.value("kind").toString();
            const auto parentId = record.value("parentId").toString();
            auto *item = items_.value(id);
            auto *parent = !archived && shown.contains(parentId) && shown.contains(id) ? items_.value(parentId) : nullptr;
            if (item->parent() != parent) {
                if (auto *previous = item->parent()) previous->takeChild(previous->indexOfChild(item));
                else catalog_->takeTopLevelItem(catalog_->indexOfTopLevelItem(item));
                if (parent) parent->addChild(item);
                else catalog_->addTopLevelItem(item);
            }
            item->setHidden(!shown.contains(id));
            if (item->data(0, RankRole) != int(i)) item->setData(0, RankRole, int(i));
            if (!shown.contains(id)) continue;

            auto metadata = id;
            const int childCount = children.value(id);
            if (kind == "plan") metadata += " · " + approvalName(record.value("status").toString());
            else if (kind == "roadmap") metadata += " · " + (childCount == 1 ? copy_("1 milestone", "1 mốc")
                : copy_("%1 milestones", "%1 mốc").arg(childCount));
            else metadata += " · " + (childCount == 1 ? copy_("1 plan", "1 kế hoạch")
                : copy_("%1 plans", "%1 kế hoạch").arg(childCount));
            if (kind == "plan" && parentId.isEmpty())
                metadata += " · " + copy_("Standalone", "Độc lập");
            const auto title = record.value("title").toString(id);
            const auto repositoryLabel = repositoryName(record);
            const auto repository = planningRepositoryKey(record.value("repository").toString());
            const auto development = developmentState(record);
            auto breadcrumb = title;
            QSet<QString> seen{id};
            auto ancestor = parentId;
            while (planningRecords_.contains(ancestor) && !seen.contains(ancestor)) {
                seen.insert(ancestor);
                const auto group = planningRecords_.value(ancestor);
                breadcrumb.prepend(group.value("title").toString(ancestor) + " › ");
                ancestor = group.value("parentId").toString();
            }
            item->setText(RecordColumn, title);
            item->setData(RecordColumn, MetadataRole, metadata);
            item->setData(RecordColumn, Qt::AccessibleTextRole, title + " · " + metadata);
            item->setToolTip(RecordColumn, breadcrumb + " · " + metadata);
            item->setData(RecordColumn, PlanningIconRole, kind == "roadmap" ? RoadmapIcon
                : kind == "milestone" ? MilestoneIcon : PlanIcon);
            item->setText(RepositoryColumn, repositoryLabel);
            item->setToolTip(RepositoryColumn, repository.isEmpty() ? repositoryLabel : repository);
            const auto timestamp = record.value("meta").toObject().value("savedAt").toString();
            const auto date = archived ? planningTimestamp(timestamp, zone) : QDateTime{};
            item->setText(DevelopmentColumn, archived ? (date.isValid() ? date.toString("yyyy-MM-dd HH:mm") : QStringLiteral("—"))
                : kind == "plan" ? progressName(development) : QString{});
            item->setToolTip(DevelopmentColumn, archived && date.isValid() ? planningDateLabel(timestamp, zone) : item->text(DevelopmentColumn));
            item->setData(DevelopmentColumn, DevelopmentRole, archived ? QString{} : development);
            if (archived) item->setData(DevelopmentColumn, Qt::UserRole, true);
            item->setData(ActionColumn, Qt::AccessibleTextRole, copy_("Record actions", "Thao tác hồ sơ"));
            item->setTextAlignment(ActionColumn, Qt::AlignCenter);
            item->setToolTip(ActionColumn, copy_("Record actions", "Thao tác hồ sơ"));
        }
        QList<QTreeWidgetItem *> removed;
        for (const auto &id : items_.keys()) {
            if (planningRecords_.contains(id)) continue;
            auto *item = items_.take(id);
            if (auto *parent = item->parent()) parent->takeChild(parent->indexOfChild(item));
            else catalog_->takeTopLevelItem(catalog_->indexOfTopLevelItem(item));
            removed.append(item);
        }
        qDeleteAll(removed);
        catalog_->sortItems(RecordColumn, Qt::AscendingOrder);
        for (const auto &id : std::as_const(shown))
            items_.value(id)->setExpanded(filtering || !collapsed_.contains(id));
        if (auto *item = items_.value(selected); item && !item->isHidden())
            catalog_->setCurrentItem(item, 0, archived ? QItemSelectionModel::NoUpdate : QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        if (archived) {
            catalog_->clearSelection();
            for (const auto &id : selection)
                if (auto *item = items_.value(id); item && !item->isHidden()) item->setSelected(true);
            purge_->setVisible(trash_);
            updatePurgeAvailability();
        }
        catalog_->setUpdatesEnabled(true);
        catalog_->doItemsLayout();
        catalog_->verticalScrollBar()->setValue(scroll);
        if (archived) {
            const auto empty = !catalogError_.isEmpty() ? copy_("Could not load archive records.", "Không thể tải hồ sơ lưu trữ.")
                : !catalogReady_ ? copy_("Loading archive records…", "Đang tải hồ sơ lưu trữ…")
                : available ? copy_("No records match these filters.", "Không có hồ sơ khớp bộ lọc.")
                : trash_ ? copy_("Trash is empty.", "Thùng rác trống.")
                         : copy_("No archived records.", "Chưa có hồ sơ lưu trữ.");
            recoveryEmpty_->setText(empty);
            recoveryEmpty_->setVisible(count == 0);
            listSummary_->setText(copy_("%1 of %2 records", "%1/%2 hồ sơ").arg(count).arg(available));
            fitPlanningColumns();
            return;
        }
        listSummary_->setText(!catalogReady_ ? copy_("Loading planning records…", "Đang tải hồ sơ kế hoạch…")
            : count == 0 ? copy_("No matching records.", "Không tìm thấy hồ sơ phù hợp.")
            : copy_("%1 matching records", "%1 hồ sơ phù hợp").arg(count));
    }

    QString developmentState(const QJsonObject &record) const {
        return developmentState(record, progressStates_.value(record.value("id").toString()));
    }

    static QString developmentState(const QJsonObject &record, const QJsonObject &state) {
        if (record.value("kind") != "plan") return {};
        if (record.value("status") == "draft") return "not-started";
        if (state.value("revisionNumber").isDouble() && state.value("revisionNumber") != record.value("meta").toObject().value("revisionNumber"))
            return "unverified";
        return state.value("state").toString("unverified");
    }

    void loadFields(QJsonObject record) {
        updating_ = true;
        id_->setText(record.value("id").toString());
        id_->setReadOnly(!loaded_.isEmpty());
        kind_->setEnabled(loaded_.isEmpty());
        title_->setText(record.value("title").toString());
        kind_->setCurrentIndex(qMax(0, kind_->findData(record.value("kind").toString())));
        const auto order = record.value("order");
        order_->setText(order.isDouble() ? QString::number(order.toInt()) : QString{});
        state_->setCurrentIndex(qMax(0, state_->findData(record.value("status").toString())));
        description_->setPlainText(record.value("description").toString());
        scopeEditor_->load(record);
        updateEditorKind(record.value("parentId").toString(""));
        updating_ = false;
    }

    QJsonObject draftRecord() const {
        auto record = scopeEditor_->value();
        record.insert("id", id_->text().trimmed());
        record.insert("title", title_->text().trimmed());
        record.insert("kind", kind_->currentData().toString());
        record.insert("status", state_->currentData().toString());
        record.insert("description", description_->toPlainText());
        const auto parent = parent_->currentData().toString();
        record.insert("parentId", parent.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(parent));
        bool integer = false;
        const auto order = order_->text().trimmed().toInt(&integer);
        if (integer) record.insert("order", order);
        else if (!order_->text().trimmed().isEmpty()) record.insert("order", order_->text().trimmed());
        return record;
    }

    void showReadResult(const QJsonObject &result, bool edit, Navigation navigation) {
        if (!detailMatchesCatalog(result)) {
            status_->setText(copy_("Planning records changed during loading. Reopen the record to retry.",
                                  "Hồ sơ kế hoạch đổi trong lúc tải. Hãy mở lại hồ sơ để thử lại."));
            return;
        }
        if (recovery_ && openActiveRecord_ && result.value("lifecycle") == "active") {
            openActiveRecord_(result.value("record").toObject().value("id").toString());
            return;
        }
        DetailLocation location;
        if (navigation == Navigation::Back && !detailTrail_.isEmpty()) {
            location = detailTrail_.takeLast();
        } else if (navigation == Navigation::Related) {
            detailTrail_.append(detailLocation());
        } else if (navigation == Navigation::Refresh) {
            location = detailLocation();
        } else {
            detailTrail_.clear();
        }
        basis_ = catalogBasis_;
        showRecord(result, edit, location.tab);
        if (!edit) restoreDetailLocation(location);
    }

    void showRecord(const QJsonObject &result, bool edit, int tab = 0) {
        detailResult_ = result;
        loaded_ = result.value("record").toObject();
        const auto lifecycle = result.value("lifecycle").toString("active");
        loadedActive_ = lifecycle == "active";
        const auto id = loaded_.value("id").toString();
        if (loaded_.isEmpty() || id.isEmpty()) return;
        needsReview_ = dirty_ = false;
        renderDetail();
        detailTabs_->setCurrentIndex(tab);
        views_->setCurrentWidget(detailPage_);
        if (edit && loadedActive_) openEditor(loaded_);
        else {
            for (auto *section : detailSections_) section->verticalScrollBar()->setValue(0);
            auto *back = detailPage_->findChild<QPushButton *>("planBack");
            auto *target = back && back->isEnabled() ? back : detailPage_->findChild<QPushButton *>("planBackToList");
            if (target) target->setFocus();
        }
    }

    void saveRecord(bool approve) {
        if (busy_ || needsReview_ || basis_.isEmpty()) return;
        if (approve && (views_->currentWidget() != detailPage_ || !loadedActive_ || loaded_.value("status") != "draft")) return;
        if (!approve && views_->currentWidget() != editorPage_) return;
        if (!approve) save_->setFocus(); // Commit an active table cell before reading the form.
        auto record = approve ? loaded_ : draftRecord();
        if (record.value("order").isString()) {
            status_->setText(copy_("Order must be an integer.", "Thứ tự phải là số nguyên."));
            return;
        }
        if (loaded_.isEmpty() && planningRecords_.contains(record.value("id").toString())) {
            status_->setText(copy_("That ID already exists. Choose a different ID.", "ID đã tồn tại. Hãy chọn một ID khác."));
            return;
        }
        if (record.value("id").toString().isEmpty() || record.value("title").toString().isEmpty()) {
            status_->setText(copy_("Enter a title and record ID.", "Nhập tiêu đề và ID hồ sơ."));
            return;
        }
        const bool plan = record.value("kind") == "plan";
        if (plan) record.insert("status", approve ? "approved" : "draft");
        const auto title = approve ? copy_("Approve this revision?", "Duyệt phiên bản này?")
                                   : copy_("Confirm owner edit", "Xác nhận sửa với quyền chủ dự án");
        const auto message = plan && !approve
            ? copy_("Save this revision as a draft in the selected worktree? Approval is a separate action.",
                    "Lưu phiên bản này dưới dạng bản nháp trong worktree đã chọn? Bạn có thể duyệt sau.")
            : copy_("Save this exact change to the selected worktree?", "Lưu đúng thay đổi này vào worktree đã chọn?");
        if (QMessageBox::question(this, title, message, QMessageBox::Save | QMessageBox::Cancel,
                                  QMessageBox::Cancel) != QMessageBox::Save) return;
        call("Save", {{"basis", basis_}, {"confirmOwner", true}, {"record", record}});
    }


    void reviewLatest() {
        if (!needsReview_ || busy_) return;
        const auto draft = draftRecord();
        if (draft.value("order").isString()) {
            status_->setText(copy_("Order must be an integer.", "Thứ tự phải là số nguyên."));
            return;
        }
        busy_ = true;
        controls();
        const auto id = loaded_.value("id").toString();
        const bool creating = id.isEmpty();
        invoke(this, source_, copy_, Workflow::planning, creating ? "List" : "Read",
               creating ? QJsonObject{{"includeInactive", true}} : QJsonObject{{"id", id}}, {},
               [this, draft, creating](const auto &reply, const auto &error) {
            busy_ = false;
            controls();
            if (reply.value("status") != "PASS") {
                status_->setText(responseMessage(reply, error));
                return;
            }
            const auto result = reply.value("result").toObject();
            if (creating) {
                for (const auto &item : result.value("records").toArray()) {
                    if (item.toObject().value("id") != draft.value("id")) continue;
                    status_->setText(copy_("That ID now exists. Choose another ID and review again. Your draft is still open.",
                                          "ID này đã tồn tại. Chọn ID khác rồi rà soát lại. Bản nháp vẫn được giữ."));
                    return;
                }
            } else {
                const auto latest = result.value("record").toObject();
                if (latest.isEmpty()) return;
                if (result.value("lifecycle").toString("active") != "active") {
                    status_->setText(copy_("Restore the inactive record before saving. Your draft is preserved.",
                                          "Hãy khôi phục hồ sơ trước khi lưu. Bản nháp vẫn được giữ."));
                    return;
                }
                auto merged = latest;
                auto keys = draft.keys();
                keys.append(originalForm_.keys());
                keys.removeDuplicates();
                QJsonObject conflictingLatest, conflictingDraft;
                for (const auto &key : std::as_const(keys)) {
                    const auto local = draft.value(key);
                    if (local == originalForm_.value(key)) continue;
                    const auto current = latest.value(key);
                    if (current != loaded_.value(key) && current != local) {
                        conflictingLatest.insert(key, current.isUndefined() ? QJsonValue(QJsonValue::Null) : current);
                        conflictingDraft.insert(key, local.isUndefined() ? QJsonValue(QJsonValue::Null) : local);
                    }
                    if (local.isUndefined()) merged.remove(key);
                    else merged.insert(key, local);
                }
                if (!conflictingLatest.isEmpty()) {
                    QMessageBox review(QMessageBox::Warning, copy_("Concurrent plan edits", "Kế hoạch đã được chỉnh sửa đồng thời"),
                        copy_("Both revisions changed the fields shown in Details. Keep your changes in the draft or cancel to retain the original draft.",
                              "Cả hai phiên bản đã đổi các trường ở phần Chi tiết. Giữ thay đổi của bạn trong bản nháp hoặc hủy để giữ nguyên bản nháp."), {}, this);
                    review.setTextFormat(Qt::PlainText);
                    review.setDetailedText(pretty({{"latest", conflictingLatest}, {"draft", conflictingDraft}}));
                    auto *keep = review.addButton(copy_("Keep my edits", "Giữ phần tôi sửa"), QMessageBox::AcceptRole);
                    review.addButton(QMessageBox::Cancel);
                    review.setDefaultButton(QMessageBox::Cancel);
                    review.exec();
                    if (review.clickedButton() != keep) return;
                }
                loaded_ = latest;
                loadFields(latest);
                originalForm_ = draftRecord();
                loadFields(merged);
            }
            basis_ = result.value("basis").toString();
            needsReview_ = basis_.isEmpty();
            dirty_ = true;
            status_->setText(copy_("Draft retained against the latest revision. Review before saving.",
                                  "Đã giữ bản nháp trên phiên bản mới nhất. Rà soát trước khi lưu."));
            controls();
        });
    }

    QJsonArray selectedRecords() const {
        QJsonArray selections;
        for (int index = 0; index < pending_->count(); ++index) {
            const auto *item = pending_->item(index);
            if (item->checkState() == Qt::Checked)
                selections.append(item->text());
        }
        return selections;
    }

    void fitSyncDialog() {
        auto *layout = syncDialog_->layout();
        layout->activate();
        const int height = layout->hasHeightForWidth() ? layout->heightForWidth(syncDialog_->width()) : layout->sizeHint().height();
        syncDialog_->resize(syncDialog_->width(), qMin(height, syncDialog_->screen()->availableGeometry().height() - 60));
    }

    void syncControls() {
        if (!syncDialog_) return;
        const bool commit = syncStatus_.value("canCommit").toBool();
        const bool push = syncStatus_.value("canPush").toBool();
        const auto operation = syncPreview_.value("operation").toString();
        const bool reviewed = (operation == "commit" || operation == "push") && !syncPreview_.value("fingerprint").toString().isEmpty();
        syncRefresh_->setEnabled(!busy_);
        pending_->setEnabled(!busy_ && commit);
        syncCommit_->setVisible(commit && !reviewed);
        syncCommit_->setEnabled(!busy_ && commit && !selectedRecords().isEmpty());
        syncCommit_->setToolTip(selectedRecords().isEmpty()
            ? copy_("Select at least one pending record.", "Chọn ít nhất một hồ sơ đang chờ.") : QString{});
        syncPush_->setVisible(push && !reviewed);
        syncPush_->setEnabled(!busy_ && push);
        syncApply_->setVisible(reviewed);
        syncApply_->setEnabled(!busy_ && reviewed);
        syncApply_->setText(operation == "push" ? copy_("Push reviewed commits", "Push commit đã rà soát")
                                               : copy_("Commit reviewed records", "Commit hồ sơ đã rà soát"));
    }

    void renderSyncStatus() {
        const auto state = syncStatus_.value("state").toString();
        const QHash<QString, QString> states{
            {"local", copy_("Local", "Cục bộ")}, {"modified", copy_("Modified", "Đã sửa")},
            {"committed", copy_("Committed", "Đã commit")}, {"published", copy_("Published", "Đã công bố")},
            {"conflicting", copy_("Conflicting", "Xung đột")}, {"behind", copy_("Behind origin/master", "Đi sau origin/master")},
            {"other-branch", copy_("Outside master", "Ngoài nhánh master")}
        };
        syncState_->setText(busy_ ? copy_("Checking…", "Đang kiểm tra…")
            : states.value(state, state.isEmpty() ? copy_("Unavailable", "Không khả dụng") : state));
        const bool countKnown = !syncStatus_.isEmpty() && (syncStatus_.value("pendingRecordIds").isArray() || state == "published")
            && state != "conflicting" && state != "behind" && state != "other-branch";
        syncCount_->setText(countKnown ? QString::number(pending_->count()) : QStringLiteral("—"));
        QStringList messages;
        if (!syncError_.isEmpty()) messages << syncError_;
        for (const auto *field : {"reason", "commitBlocker", "pushBlocker"}) {
            const auto message = syncStatus_.value(field).toString();
            if (!message.isEmpty()) messages << message;
        }
        messages.removeDuplicates();
        if (!syncPreview_.isEmpty()) {
            messages.prepend(copy_("Preview ready for review", "Bản xem trước đã sẵn sàng để rà soát"));
        }
        syncBlockers_->setText(messages.join("\n"));
        syncBlockers_->setVisible(!messages.isEmpty());
    }

    void synchronize(const QString &action, const QJsonObject &request = {}) {
        if (busy_) return;
        const auto previousSelection = selectedRecords();
        QStringList previousRecords;
        for (int i = 0; i < pending_->count(); ++i) previousRecords.append(pending_->item(i)->text());
        busy_ = true;
        syncPreview_ = {};
        syncError_.clear();
        controls();
        renderSyncStatus();
        fitSyncDialog();
        invoke(this, source_, copy_, Workflow::planning, action, request, {},
               [this, action, previousSelection, previousRecords](const QJsonObject &response, const QString &error) {
            busy_ = false;
            const auto result = response.value("result").toObject();
            const bool observed = response.value("status") == "PASS";
            if (action == "SyncStatus" || action == "Publish") {
                syncStatus_ = observed ? result : QJsonObject{};
                const QSignalBlocker blocker(pending_);
                pending_->clear();
                for (const auto &id : syncStatus_.value("pendingRecordIds").toArray()) {
                    auto *item = new QListWidgetItem(id.toString(), pending_);
                    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                    const bool selected = action != "SyncStatus" || !previousRecords.contains(item->text())
                        || previousSelection.contains(item->text());
                    item->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
                }
                if (pending_->count())
                    pending_->setFixedHeight(qMin(130, pending_->sizeHintForRow(0) * pending_->count() + 6));
                pending_->setVisible(pending_->count() > 0);
                syncEmpty_->setVisible(observed && pending_->count() == 0 && result.value("reason").toString().isEmpty());
            }
            if (action == "PreviewPublication" && observed) syncPreview_ = result;
            if (!observed) syncError_ = responseMessage(response, error);
            renderSyncStatus();
            syncDetails_->setPlainText(synchronizationDetails(syncPreview_.isEmpty() ? syncStatus_ : syncPreview_));
            syncDetails_->setFixedHeight(qBound(88, (syncDetails_->blockCount() + 1) * syncDetails_->fontMetrics().lineSpacing(), 210));
            if (action == "Publish" && observed) {
                if (changed_) changed_();
                basis_.clear();
                catalogBasis_.clear();
                needsReview_ = views_->currentWidget() == editorPage_;
                status_->setText(copy_("Git state changed. Review the latest revision before saving more edits.",
                                       "Trạng thái Git đã đổi. Rà soát phiên bản mới nhất trước khi lưu sửa đổi."));
            }
            controls();
            fitSyncDialog();
            if (action == "Publish" && observed) call("List", {});
            else openRequestedRecord();
        });
    }

QString synchronizationDetails(const QJsonObject &result) const {
        QStringList lines;
        const auto operation = result.value("operation").toString();
        if (!operation.isEmpty())
            lines << (operation == "push" ? copy_("Push preview", "Xem trước push") : copy_("Commit preview", "Xem trước commit"));
        for (const auto &[field, label] : Fields{{"sourcePath", copy_("Ledger", "Sổ kế hoạch")},
                 {"destination", copy_("Destination ref", "Ref đích")}, {"remote", copy_("Remote", "Kho từ xa")},
                 {"committedRevision", copy_("Local revision", "Revision cục bộ")}, {"publishedRevision", copy_("Observed origin/master", "origin/master đã quan sát")},
                 {"ledgerSha256", QStringLiteral("SHA-256")}, {"fingerprint", copy_("Preview fingerprint", "Mã băm bản xem trước")}}) {
            const auto value = result.value(field).toString();
            if (!value.isEmpty()) lines << label + "\n" + value;
        }
        for (const auto &[field, label] : Fields{{"commits", copy_("Exact commits", "Commit chính xác")},
                 {"recordIds", copy_("Selected records", "Hồ sơ đã chọn")}}) {
            const auto values = valuesText(result.value(field).toArray(), "\n");
            if (!values.isEmpty()) lines << label + "\n" + values;
        }
        for (const auto &value : result.value("changes").toArray()) {
            const auto change = value.toObject();
            const auto description = change.value("permanentlyDeleted").toBool()
                ? copy_("Permanently removed from the ledger", "Đã xóa vĩnh viễn khỏi sổ")
                : copy_("Revisions: %1  ·  Progress entries: %2", "Phiên bản: %1  ·  Mục tiến độ: %2")
                    .arg(valuesText(change.value("revisionNumbers").toArray()), valuesText(change.value("progressIds").toArray()));
            lines << change.value("title").toString() + " · " + change.value("id").toString() + "\n" + description;
        }
        return lines.join("\n\n");
    }

    void updatePurgeAvailability() {
        purge_->setEnabled(!busy_ && catalogError_.isEmpty() && !catalog_->selectedItems().isEmpty());
    }

    void controls() {
        syncControls();
        auto *editor = editorPage_;
        const bool editing = editor && views_->currentWidget() == editor;
        const bool writable = !busy_ && !basis_.isEmpty() && !needsReview_;
        reload_->setEnabled(!busy_);
        // Cached records and local filters remain available while the CLI is running.
        add_->setEnabled(!busy_ && !catalogBasis_.isEmpty() && !recovery_);
        updatePurgeAvailability();
        syncOpen_->setEnabled(!busy_);
        edit_->setVisible(!recovery_ && loadedActive_);
        edit_->setEnabled(writable);
        approve_->setVisible(!recovery_ && loadedActive_ && loaded_.value("kind") == "plan" && loaded_.value("status") == "draft");
        approve_->setEnabled(writable);
        if (editor) {
            review_->setVisible(editing && needsReview_);
            review_->setEnabled(!busy_);
            editor->findChild<QWidget *>("planEditorScroll")->setEnabled(!busy_);
            editor->findChild<QPushButton *>("planCancel")->setEnabled(!busy_);
            save_->setEnabled(writable);
        }
        breadcrumbs_->parentWidget()->setEnabled(!busy_);
    }

    void call(const QString &action, const QJsonObject &request, bool edit = false, const QString &notice = {},
              Navigation navigation = Navigation::Direct, std::function<void()> afterCatalog = {}) {
        if (busy_) return;
        busy_ = true;
        controls();
        status_->setText(notice.isEmpty() ? copy_("Reading planning records…", "Đang đọc hồ sơ kế hoạch…") : notice);
        auto query = request;
        if (action == "List") {
            query.insert("includeInactive", recovery_);
            query.insert("summaryOnly", true);
        }
        const bool fromTrash = trash_;
        invoke(this, source_, copy_, Workflow::planning, action, query, {}, [this, action, edit, notice, fromTrash, navigation, afterCatalog = std::move(afterCatalog)]
               (const auto &response, const auto &error) {
            busy_ = false;
            if (action == "Read" && recovery_ && fromTrash != trash_) {
                status_->clear();
                controls();
                openRequestedRecord();
                if (!busy_ && std::exchange(reloadPending_, false)) reload();
                return;
            }
            const auto result = response.value("result").toObject();
            status_->setText(responseMessage(response, error));
            if (response.value("status") == "PASS") {
                const auto observedBasis = result.value("basis").toString();
                const auto previousBasis = action == "Read"
                    ? detailResult_.value("basis").toString(catalogBasis_) : catalogBasis_;
                if (action != "List" && action != "Read") {
                    if (changed_) changed_();
                } else if (snapshotChanged_ && !recovery_ && !previousBasis.isEmpty() &&
                           !observedBasis.isEmpty() && previousBasis != observedBasis) {
                    snapshotChanged_();
                }
                if ((action != "List" && action != "Read") ||
                    (action == "List" && views_->currentWidget() == listPage_)) basis_ = observedBasis;
                status_->setToolTip(observedBasis);
                status_->setText(notice);
                if (action == "List") {
                    catalogBasis_ = observedBasis;
                    catalogReady_ = true;
                    catalogError_.clear();
                    planningRecords_.clear();
                    for (const auto &item : result.value("records").toArray()) {
                        const auto record = item.toObject();
                        planningRecords_.insert(record.value("id").toString(), record);
                    }
                    progressStates_.clear();
                    for (const auto &value : result.value("planningState").toObject().value("planMetrics").toArray()) {
                        const auto plan = value.toObject();
                        progressStates_.insert(plan.value("id").toString(), plan);
                    }
                    updateRepositoryChoices();
                    rebuildRoadmap();
                    if (afterCatalog) {
                        afterCatalog();
                        if (busy_) return;
                    } else if (views_->currentWidget() == detailPage_ && !detailResult_.isEmpty()) {
                        if (detailMatchesCatalog(detailResult_)) {
                            refreshDetailPresentation();
                        } else {
                            const auto id = loaded_.value("id").toString();
                            if (planningRecords_.contains(id)) {
                                refreshDetailPresentation();
                                call("Read", {{"id", id}}, false, notice, Navigation::Refresh);
                                return;
                            }
                            detailTrail_.clear();
                            views_->setCurrentWidget(listPage_);
                            basis_ = observedBasis;
                        }
                    }
                } else if (action == "Read") {
                    if (detailMatchesCatalog(result)) {
                        showReadResult(result, edit, navigation);
                    } else {
                        call("List", {}, false, notice, Navigation::Direct, [this, result, edit, navigation] {
                            if (views_->currentWidget() == detailPage_ && !detailMatchesCatalog(detailResult_))
                                refreshDetailPresentation();
                            showReadResult(result, edit, navigation);
                        });
                        return;
                    }
                } else if (action == "Save") {
                    showRecord(result, edit, views_->currentWidget() == detailPage_ ? detailTabs_->currentIndex() : 0);
                    call("List", {}, false, copy_("Saved · %1", "Đã lưu · %1").arg(basis_.left(12)));
                    return;
                } else if (action == "PermanentDelete") {
                    views_->setCurrentWidget(listPage_);
                    call("List", {}, false, copy_("Selected records permanently deleted.", "Đã xóa vĩnh viễn các hồ sơ đã chọn."));
                    return;
                } else {
                    showRecord(result, false);
                    const auto record = result.value("record").toObject();
                    const auto message = copy_("Completed · %1 · %2", "Đã hoàn tất · %1 · %2")
                        .arg(record.value("title").toString(), lifecycleName(result.value("lifecycle").toString()));
                    views_->setCurrentWidget(listPage_);
                    call("List", {}, false, message);
                    return;
                }
            } else if (action == "Save" && response.value("status") == "BLOCKED"
                       && response.value("reason").toString().contains("basis changed", Qt::CaseInsensitive)) {
                if (views_->currentWidget() == detailPage_) {
                    status_->setText(copy_("This revision changed. Reopen it before approving.", "Phiên bản đã đổi. Mở lại hồ sơ trước khi duyệt."));
                    basis_.clear();
                } else {
                    needsReview_ = true;
                    dirty_ = true;
                    status_->setText(copy_("The plan source changed. Your draft is preserved. Review the latest revision before saving.",
                                          "Nguồn kế hoạch đã đổi. Bản nháp được giữ lại. Hãy rà soát phiên bản mới nhất trước khi lưu."));
                }
            } else if (action == "List" && (recovery_ || !catalogReady_)) {
                catalogError_ = responseMessage(response, error);
                if (recovery_ && !catalogBasis_.isEmpty())
                    status_->setText(copy_("Archive refresh failed. Last loaded records are read-only. %1",
                        "Không thể làm mới. Chỉ có thể đọc hồ sơ tải lần trước. %1").arg(catalogError_));
                catalogReady_ = true;
                rebuildRoadmap();
            }
            controls();
            openRequestedRecord();
            if (!busy_ && std::exchange(reloadPending_, false)) reload();
        });
    }

    DashboardConnection source_;
    Copy copy_;
    QSettings &preferences_;
    std::function<void()> changed_, snapshotChanged_;
    std::function<void(const QString &)> openProgress_, openActiveRecord_;
    std::array<RecoveryLocation, 2> recoveryLocations_;
    bool recovery_ = false, trash_ = false, reloadPending_ = false;
    QByteArray displayZone_;
    QHash<QString, QString> translations_;
    QString requestedRecord_, basis_, catalogBasis_;
    QJsonObject loaded_, originalForm_, detailResult_;
    QList<DetailLocation> detailTrail_;
    QString listSelection_, detailFocus_;
    int listScroll_ = 0, listColumn_ = 0;
    bool backToOrigin_ = false;
    quint64 detailPresentation_ = 0;
    DashboardControlRow *breadcrumbs_ = nullptr;
    QHBoxLayout *detailBadges_ = nullptr;
    PlanningDetailIcon *detailIcon_ = nullptr;
    QHash<QString, QJsonObject> planningRecords_;
    QHash<QString, QJsonObject> progressStates_;
    QHash<QString, PlanningItem *> items_;
    QList<WorkspaceRepository> registryRepositories_;
    QSet<QString> collapsed_;
    bool needsReview_ = false, loadedActive_ = true, catalogReady_ = false;
    bool busy_ = false, dirty_ = false, updating_ = false;
    QStackedWidget *views_ = nullptr;
    QWidget *listPage_ = nullptr, *detailPage_ = nullptr, *editorPage_ = nullptr;
    DashboardControlRow *planningFilters_ = nullptr;
    QTabWidget *detailTabs_ = nullptr;
    std::array<QScrollArea *, 3> detailSections_{};
    QLabel *listSummary_ = nullptr, *recoveryEmpty_ = nullptr;
    QString catalogError_;
    QLabel *detailTitle_ = nullptr, *detailMeta_ = nullptr, *editorHeading_ = nullptr, *status_ = nullptr;
    PlanningTree *catalog_ = nullptr;
    QWidget *parentLabel_ = nullptr, *stateLabel_ = nullptr;
    QComboBox *kind_ = nullptr, *state_ = nullptr, *parent_ = nullptr, *stateFilter_ = nullptr, *typeFilter_ = nullptr, *sort_ = nullptr;
    QComboBox *repositoryFilter_ = nullptr, *approvalFilter_ = nullptr;
    QLineEdit *search_ = nullptr, *id_ = nullptr, *title_ = nullptr, *order_ = nullptr;
    QPlainTextEdit *description_ = nullptr;
    PlanScopeEditor *scopeEditor_ = nullptr;
    QPushButton *add_ = nullptr, *reload_ = nullptr, *save_ = nullptr, *edit_ = nullptr, *review_ = nullptr, *approve_ = nullptr;
    QPushButton *purge_ = nullptr;
    QDialog *syncDialog_ = nullptr;
    QLabel *syncState_ = nullptr, *syncCount_ = nullptr, *syncEmpty_ = nullptr, *syncBlockers_ = nullptr;
    QListWidget *pending_ = nullptr;
    QPlainTextEdit *syncDetails_ = nullptr;
    QPushButton *syncOpen_ = nullptr, *syncRefresh_ = nullptr, *syncCommit_ = nullptr, *syncPush_ = nullptr, *syncApply_ = nullptr;
    QJsonObject syncStatus_, syncPreview_;
    QString syncError_;
};

}

QWidget *makePlanningWorkspace(const DashboardConnection &connection, bool vietnamese, QSettings &preferences,
                               QWidget *parent, std::function<void()> changed, bool recovery, std::function<void()> snapshotChanged,
                               std::function<void(const QString &)> openProgress, std::function<void(const QString &)> openActiveRecord)
{
    return new PlanningWorkspace(connection, Copy{vietnamese}, preferences, parent, std::move(changed),
                                 recovery, std::move(snapshotChanged), std::move(openProgress), std::move(openActiveRecord));
}

void showPlanningRecovery(QWidget *workspace, bool trash)
{
    if (auto *planning = dynamic_cast<PlanningWorkspace *>(workspace)) planning->showRecovery(trash);
}

void reloadPlanningWorkspace(QWidget *workspace, const QString &expectedBasis)
{
    if (auto *planning = dynamic_cast<PlanningWorkspace *>(workspace)) planning->reload(expectedBasis);
}

void focusPlanningRecord(QWidget *workspace, const QString &id)
{
    if (auto *planning = dynamic_cast<PlanningWorkspace *>(workspace))
        planning->focusRecord(id);
}

void setPlanningRepositories(QWidget *workspace, const QList<WorkspaceRepository> &bindings)
{
    if (auto *planning = dynamic_cast<PlanningWorkspace *>(workspace))
        planning->setRepositories(bindings);
}

void retranslatePlanningWorkspace(QWidget *workspace, bool vietnamese)
{
    for (auto *child : workspace->findChildren<QWidget *>())
        if (auto *planning = dynamic_cast<PlanningWorkspace *>(child)) planning->retranslate(vietnamese);
}
