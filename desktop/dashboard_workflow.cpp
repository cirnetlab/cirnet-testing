
#include "dashboard_workflow.h"
#include "dashboard_columns.h"
#include "dashboard_color_contrast.h"
#include "dashboard_status.h"
#include "dashboard_typography.h"
#include "dashboard_process.h"
#include "dashboard_icons.h"
#include "dashboard_registry.h"
#include "dashboard_overview.h"
#include "dashboard_revision_picker.h"
#include "dashboard_telemetry.h"
#include <QResizeEvent>

#include <QCheckBox>
#include <QCalendarWidget>
#include <QClipboard>
#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateEdit>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QToolButton>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMap>
#include <QMessageBox>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QPainterPath>
#include <QPolygonF>
#include <QStyledItemDelegate>
#include <QTimeZone>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QTableWidget>
#include <QTreeWidget>
#include <QHeaderView>
#include <QSettings>
#include <QSet>
#include <QStackedWidget>
#include <QIcon>
#include <QStyle>
#include <QStylePainter>
#include <QTabBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextCursor>
#include <QTextLayout>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <utility>

namespace {

struct Copy {
    bool vietnamese;
    QHash<QString, QString> *translations = nullptr;
    QString operator()(const char *en, const char *vi) const {
        const auto english = QString::fromUtf8(en);
        const auto localized = QString::fromUtf8(vi);
        if (translations) translations->insert(english, localized);
        return vietnamese ? localized : english;
    }
};

void translateControls(QWidget *root, const QHash<QString, QString> &translations, bool vietnamese)
{
    QHash<QString, QString> labels;
    for (auto item = translations.cbegin(); item != translations.cend(); ++item)
        labels.insert(vietnamese ? item.key() : item.value(), vietnamese ? item.value() : item.key());
    const auto translate = [&labels](const QString &value) { return labels.value(value, value); };
    for (auto *button : root->findChildren<QAbstractButton *>()) button->setText(translate(button->text()));
    for (auto *label : root->findChildren<QLabel *>()) label->setText(translate(label->text()));
    for (auto *edit : root->findChildren<QLineEdit *>()) edit->setPlaceholderText(translate(edit->placeholderText()));
    for (auto *tabs : root->findChildren<QTabWidget *>())
        for (int i = 0; i < tabs->count(); ++i) tabs->setTabText(i, translate(tabs->tabText(i)));
    for (auto *widget : root->findChildren<QWidget *>())
        if (!widget->accessibleName().isEmpty()) widget->setAccessibleName(translate(widget->accessibleName()));
}

QString pretty(const QJsonObject &data)
{
    return QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Indented));
}

QLabel *caption(const QString &text, const char *role = "meta")
{
    auto *label = new QLabel(text);
    label->setObjectName(role);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QFrame *card(QVBoxLayout *parent)
{
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    parent->addWidget(frame);
    return frame;
}

QPushButton *button(QLayout *layout, const QString &text, const char *name, bool primary = false)
{
    auto *control = new QPushButton(text);
    control->setObjectName(name);
    control->setProperty("primary", primary);
    layout->addWidget(control);
    return control;
}

QPlainTextEdit *textArea(bool readOnly, const char *name, bool code = false)
{
    auto *area = readOnly || code ? new DashboardCodeView : new QPlainTextEdit;
    area->setObjectName(name);
    area->setReadOnly(readOnly);
    area->setTabChangesFocus(true);
    return area;
}

bool localAbsolute(const QString &path)
{
    const auto value = QDir::fromNativeSeparators(path);
    return QDir::isAbsolutePath(value) && !value.startsWith("//")
        && !value.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f]")));
}

enum class Workflow { planning, verification };
using Reply = std::function<void(const QJsonObject &, const QString &)>;

DashboardProcess *invoke(QWidget *owner, const DashboardConnection &source, const Copy &copy, Workflow workflow,
                         const QString &action, const QJsonObject &input, const QString &engine, Reply reply,
                         const DashboardConnection &target = {}, const QString &profile = {},
                         DashboardLoad loading = DashboardLoad::Foreground)
{
    const bool planning = workflow == Workflow::planning;
    const auto &selection = planning ? source : target;
    const auto root = source.installed ? QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("..")
                                       : source.repository;
    const auto script = QDir(root).absoluteFilePath(planning ? "scripts/development-plan.ps1"
                                                           : "scripts/run-verification.ps1");
    if (source.fixture || !localAbsolute(source.repository) || !localAbsolute(selection.repository) || !localAbsolute(source.shell)) {
        reply({}, copy("This workflow requires a trusted workspace and the corresponding local script.",
                       "Luồng này cần không gian làm việc đáng tin cậy và tập lệnh cục bộ tương ứng."));
        return nullptr;
    }
    const auto deliver = [owner = QPointer<QWidget>(owner), reply = std::move(reply)]
                         (const QJsonObject &response, const QString &error) {
        if (owner) reply(response, error);
    };
    DashboardCommand command;
    command.program = source.shell;
    command.preflight = [source, script, root, missing = copy(
        "This workflow requires a trusted workspace and the corresponding local script.",
        "Luồng này cần không gian làm việc đáng tin cậy và tập lệnh cục bộ tương ứng.")] {
        return QFileInfo(source.shell).isExecutable() && QFileInfo(script).isFile()
            && (!source.installed || QFileInfo(QDir(root).filePath("operational.json")).isFile()) ? QString{} : missing;
    };
    command.control = !planning && (action == "Cancel" || action == "Status");
    if (planning && (action == "Save" || action == "Delete" || action == "Archive" || action == "Restore" || action == "PermanentDelete" || action == "Publish"))
        command.mutationKey = "planning:" + QDir::cleanPath(source.repository);
    if (action != "Run" && action != "Publish") {
        const bool readsProductInputs = !profile.isEmpty() && (action == "Discover" || action == "Preview");
        command.timeoutMs = readsProductInputs ? ProductInspectionTimeoutMs : 45000;
    }
    QStringList args{"-NoLogo", "-NoProfile", "-NonInteractive", "-File", script,
                     "-Action", action, "-Repository", QDir::toNativeSeparators(selection.repository)};
    if (planning && source.isolatedAuthoring)
        args << "-Isolated";
    if (!planning) {
        args << "-Revision" << selection.revision;
        if (!engine.isEmpty())
            args << "-Engine" << QDir::toNativeSeparators(engine);
        if (!source.verificationStorage.isEmpty() && (action == "ProfileChoices"
            || QDir::cleanPath(QDir::fromNativeSeparators(source.repository))
                == QDir::cleanPath(QDir::fromNativeSeparators(selection.repository))))
            args << "-StorageRoot" << QDir::toNativeSeparators(source.verificationStorage);
        if (!profile.isEmpty())
            args << "-ProductProfile" << QDir::toNativeSeparators(profile);
    }
    command.arguments = args;
    command.directory = root;
    command.input = QJsonDocument(input).toJson(QJsonDocument::Compact);
    if ((planning && action == "List") || (!planning && (action == "Activity" || action == "History" || action == "Discover")))
        command.readKey = QJsonDocument(QJsonArray::fromStringList(QStringList{command.program} + args))
            .toJson(QJsonDocument::Compact) + '\0' + command.input;
    command.diagnosticLimit = command.outputLimit;
    command.parseJson = true;
    command.terminateOnOverflow = false;
    command.loading = loading;
    // Authorized writes and verification execution outlive the originating widget.
    const bool durable = action == "Run" || action == "Cancel" || action == "Publish"
        || (planning && (action == "Save" || action == "Delete" || action == "Archive" || action == "Restore" || action == "PermanentDelete"));
    QObject *processOwner = durable ? static_cast<QObject *>(QCoreApplication::instance()) : owner;
    auto *process = new DashboardProcess(std::move(command), processOwner, owner);
    QObject::connect(process, &DashboardProcess::completed, process,
                     [process, copy = Copy{copy.vietnamese}, deliver](const DashboardCommandResult &result) {
        process->deleteLater();
        using Failure = DashboardCommandResult::Failure;
        if (result.failure == Failure::Preflight) {
            deliver({}, result.detail);
            return;
        }
        if (result.failure == Failure::Busy) {
            deliver({}, copy("The workspace request queue is full.", "Hàng đợi yêu cầu đã đầy."));
            return;
        }
        if (result.failure == Failure::FailedToStart) {
            deliver({}, copy("Could not start the selected PowerShell.", "Không thể chạy PowerShell đã chọn."));
            return;
        }
        if (result.failure == Failure::TimedOut) {
            deliver({}, copy("The workflow inspection timed out.", "Hết thời gian kiểm tra luồng thao tác."));
            return;
        }
        if (result.failure == Failure::OutputLimit) {
            deliver({}, copy("The workflow response exceeds the display limit.", "Kết quả vượt giới hạn hiển thị."));
            return;
        }
        const auto &response = result.json;
        const auto status = response.value("status").toString();
        const QStringList statuses{"PASS", "FAIL", "BLOCKED", "NOT_RUN", "CANCELLED", "RUNNING"};
        if (result.failure != Failure::None || response.value("schemaVersion").toInt() != 1
            || !statuses.contains(status)) {
            deliver({}, copy("The workflow response was unavailable or invalid (exit %1).",
                             "Kết quả của luồng không khả dụng hoặc không hợp lệ (mã thoát %1).").arg(result.exitCode));
        } else {
            deliver(response, {});
        }
    });
    return process;
}

QString responseMessage(const QJsonObject &response, const QString &error)
{
    if (!error.isEmpty())
        return error;
    const auto status = response.value("status").toString();
    const auto reason = response.value("reason").toString(response.value("result").toObject().value("reason").toString());
    return reason.isEmpty() ? status : status + "  ·  " + reason;
}

using Fields = QList<QPair<QString, QString>>;

QScrollArea *planningScroll(QWidget *parent, const char *name)
{
    auto *scroll = new QScrollArea(parent);
    scroll->setObjectName(name);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *surface = new QWidget;
    surface->setObjectName("planningScrollSurface");
    surface->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(surface);
    layout->setContentsMargins(14, 12, 14, 12);
    scroll->setWidget(surface);
    return scroll;
}

QVBoxLayout *disclosure(QVBoxLayout *page, const QString &title, const char *name, const QString &key = {})
{
    auto *toggle = new QToolButton;
    toggle->setObjectName(name);
    if (!key.isEmpty()) {
        toggle->setProperty("planDisclosureKey", key);
        toggle->setProperty("planFocusKey", key);
    }
    toggle->setText(title);
    toggle->setCheckable(true);
    toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setDashboardDisclosureIcon(toggle, false);
    page->addWidget(toggle, 0, Qt::AlignLeft);
    auto *contents = new QWidget;
    auto *layout = new QVBoxLayout(contents);
    layout->setContentsMargins(0, 2, 0, 8);
    page->addWidget(contents);
    contents->hide();
    QObject::connect(toggle, &QToolButton::toggled, contents, [toggle, contents](bool expanded) {
        contents->setVisible(expanded);
        setDashboardDisclosureIcon(toggle, expanded);
    });
    return layout;
}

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

constexpr auto planningZoneKey = "planning/timeZone";
constexpr auto projectZoneId = "Asia/Ho_Chi_Minh";

QTimeZone planningTimeZone(const QSettings &preferences)
{
    const auto id = preferences.value(planningZoneKey, projectZoneId).toByteArray();
    if (id == "system") return QTimeZone::systemTimeZone();
    const QTimeZone zone(id);
    return zone.isValid() ? zone : QTimeZone(projectZoneId);
}

QDateTime planningTimestamp(const QString &timestamp, const QTimeZone &zone)
{
    const auto observed = QDateTime::fromString(timestamp, Qt::ISODateWithMs);
    return observed.toTimeZone(zone);
}

QString planningDateLabel(const QString &timestamp, const QTimeZone &zone)
{
    const auto date = planningTimestamp(timestamp, zone);
    return date.isValid() ? date.toString("yyyy-MM-dd HH:mm t") : timestamp;
}

QString evidenceBasisReason(Copy copy, const QJsonObject &evidence)
{
    const auto reason = evidence.value("basisReason").toString();
    if (reason == "reference-unavailable") {
        QStringList paths;
        for (const auto &path : evidence.value("unavailableReferences").toArray()) paths << path.toString();
        return copy("Cannot read required references: %1", "Không đọc được tham chiếu bắt buộc: %1").arg(paths.join(", "));
    }
    if (reason == "criterion-scope-changed")
        return copy("Criterion, linked requirements or approved scope changed.", "Tiêu chí, yêu cầu liên kết hoặc phạm vi đã duyệt đã đổi.");
    if (reason == "reference-or-dependency-changed")
        return copy("Reference content or a technical dependency changed.", "Nội dung tham chiếu hoặc phụ thuộc kỹ thuật đã đổi.");
    if (reason == "criterion-no-longer-approved")
        return copy("This criterion is no longer approved.", "Tiêu chí này không còn được duyệt.");
    if (reason == "historical-snapshot")
        return copy("Applicability cannot be established in this historical snapshot.", "Chưa xác định được hiệu lực trong bản chụp lịch sử này.");
    if (reason == "fingerprint-not-recorded")
        return copy("No evidence fingerprint was recorded.", "Chưa ghi dấu vân tay của bằng chứng.");
    return {};
}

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

VerificationWorkspace *makeVerificationWorkspace(const DashboardConnection &connection, bool vietnamese, bool benchmark,
                                                  QSettings &preferences, QWidget *parent)
{
    return new VerificationPage(connection, Copy{vietnamese}, benchmark, preferences, parent);
}
