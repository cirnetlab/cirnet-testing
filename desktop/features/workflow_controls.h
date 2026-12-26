#pragma once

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

inline void translateControls(QWidget *root, const QHash<QString, QString> &translations, bool vietnamese)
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

inline QString pretty(const QJsonObject &data)
{
    return QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Indented));
}

inline QLabel *caption(const QString &text, const char *role = "meta")
{
    auto *label = new QLabel(text);
    label->setObjectName(role);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

inline QFrame *card(QVBoxLayout *parent)
{
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    parent->addWidget(frame);
    return frame;
}

inline QPushButton *button(QLayout *layout, const QString &text, const char *name, bool primary = false)
{
    auto *control = new QPushButton(text);
    control->setObjectName(name);
    control->setProperty("primary", primary);
    layout->addWidget(control);
    return control;
}

inline QPlainTextEdit *textArea(bool readOnly, const char *name, bool code = false)
{
    auto *area = readOnly || code ? new DashboardCodeView : new QPlainTextEdit;
    area->setObjectName(name);
    area->setReadOnly(readOnly);
    area->setTabChangesFocus(true);
    return area;
}

inline bool localAbsolute(const QString &path)
{
    const auto value = QDir::fromNativeSeparators(path);
    return QDir::isAbsolutePath(value) && !value.startsWith("//")
        && !value.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f]")));
}

enum class Workflow { planning, verification };
using Reply = std::function<void(const QJsonObject &, const QString &)>;

inline DashboardProcess *invoke(QWidget *owner, const DashboardConnection &source, const Copy &copy, Workflow workflow,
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

inline QString responseMessage(const QJsonObject &response, const QString &error)
{
    if (!error.isEmpty())
        return error;
    const auto status = response.value("status").toString();
    const auto reason = response.value("reason").toString(response.value("result").toObject().value("reason").toString());
    return reason.isEmpty() ? status : status + "  ·  " + reason;
}

using Fields = QList<QPair<QString, QString>>;

inline QScrollArea *planningScroll(QWidget *parent, const char *name)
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

inline QVBoxLayout *disclosure(QVBoxLayout *page, const QString &title, const char *name, const QString &key = {})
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

}
