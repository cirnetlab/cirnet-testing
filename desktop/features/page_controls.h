#pragma once
#include "dashboard_pages.h"
#include "dashboard_typography.h"
#include "dashboard_icons.h"
#include "dashboard_overview.h"

#include <QApplication>
#include <QBoxLayout>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTimeZone>
#include <QMenu>
#include <QPointer>
#include <QList>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QToolButton>
#include <QResizeEvent>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace PageUi {

using Navigate = std::function<void(const QString &)>;
using Details = std::function<void(const QString &, const QString &)>;

struct Copy {
    bool vietnamese;

    QString operator()(const char *english, const char *vietnamese) const
    {
        return QString::fromUtf8(this->vietnamese ? vietnamese : english);
    }

    QString number(qint64 value) const
    {
        return QLocale(vietnamese ? QLocale::Vietnamese : QLocale::English).toString(value);
    }
};

inline QString text(const QJsonObject &object, const char *key)
{
    return object.value(key).toString();
}

inline QString number(const Copy &copy, const QJsonValue &value)
{
    const auto count = value.toInteger(-1);
    return count >= 0 ? copy.number(count) : QStringLiteral("—");
}

inline QString list(const QJsonValue &value, const QString &separator = QStringLiteral(", "))
{
    QStringList items;
    for (const auto &item : value.toArray()) {
        if (item.isString())
            items.append(item.toString());
    }
    return items.join(separator);
}

inline QJsonObject section(const QJsonObject &response, const QString &id)
{
    const auto sections = response.value("sections").toArray();
    for (const auto &item : sections) {
        const auto object = item.toObject();
        if (object.value("id") == id)
            return object;
    }
    if (sections.size() == 1 && sections.first().toObject().value("status") != "PASS")
        return sections.first().toObject();
    return {};
}

inline QJsonValue read(const QJsonObject &section)
{
    if (section.value("status") != "PASS")
        return {};
    const auto payload = section.value("data");
    const auto object = payload.toObject();
    if (object.contains("schemaVersion") && object.contains("result"))
        return object.value("result");
    return payload;
}

inline QVBoxLayout *stack(QWidget *widget, int spacing = 10)
{
    auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(spacing);
    return layout;
}

inline QLabel *label(const QString &value, const char *role = nullptr)
{
    auto *result = new QLabel(value);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    result->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    auto policy = QSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    result->setSizePolicy(policy);
    if (role)
        result->setObjectName(role);
    return result;
}

inline QVBoxLayout *panel(QVBoxLayout *parent, const QString &title = {})
{
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    auto *layout = stack(frame, 7);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setAlignment(Qt::AlignTop);
    if (!title.isEmpty())
        layout->addWidget(label(title, "panelTitle"));
    parent->addWidget(frame);
    return layout;
}

inline void note(QVBoxLayout *layout, const QString &message)
{
    if (!message.isEmpty())
        layout->addWidget(label(message, "meta"));
}

inline void revisionNote(QVBoxLayout *layout,
                  std::initializer_list<std::pair<QString, QString>> revisions)
{
    QStringList captions;
    QStringList fullRevisions;
    for (const auto &[name, revision] : revisions) {
        if (revision.isEmpty())
            continue;
        const auto caption = name + " ";
        captions.append(caption + (revision.size() > 12 ? revision.left(12) + QStringLiteral("…") : revision));
        fullRevisions.append(caption + revision);
    }
    if (captions.isEmpty())
        return;
    auto *provenance = label(captions.join(QStringLiteral("  ·  ")), "meta");
    provenance->setToolTip(fullRevisions.join("\n"));
    provenance->setAccessibleName(fullRevisions.join(QStringLiteral(" · ")));
    layout->addWidget(provenance);
}

inline void field(QVBoxLayout *layout, const QString &name, const QString &value)
{
    if (value.isEmpty())
        return;
    auto *group = new QVBoxLayout;
    group->setSpacing(2);
    group->addWidget(label(name, "meta"));
    auto *content = label(value);
    content->setTextInteractionFlags(Qt::TextSelectableByMouse);
    group->addWidget(content);
    layout->addLayout(group);
}

inline void divider(QVBoxLayout *layout)
{
    auto *line = new QFrame;
    line->setObjectName("panelDivider");
    line->setFixedHeight(1);
    line->setStyleSheet("background: palette(mid); border: 0;");
    layout->addWidget(line);
}

inline QString severity(const QString &value)
{
    const auto key = value.toUpper();
    if (key == "PASS" || key == "AVAILABLE" || key == "MATCHED" || key == "MEASURED"
        || key == "READY" || key == "COMPATIBLE" || key == "ACCEPTED")
        return "positive";
    if (key == "BLOCKED" || key == "FAIL" || key == "BINDING-MISMATCH" || key == "PROBE-FAILED")
        return "critical";
    if (key == "AMBIGUOUS" || key == "NOT_RUN" || key == "UNAVAILABLE" || key == "IN-REVIEW"
        || key == "COMPLETION-UNVERIFIED" || key == "PREVIEW")
        return "warning";
    return "neutral";
}

inline QString statusText(const Copy &copy, const QString &value)
{
    if (value == "completion-unverified")
        return copy("Completion unverified", "Chưa kiểm chứng hoàn thành");
    if (value == "in-review")
        return copy("In review", "Đang rà soát");
    if (value == "blocked" || value == "BLOCKED")
        return copy("Blocked", "Bị chặn");
    if (value == "cancelled")
        return copy("Cancelled", "Đã hủy");
    if (value == "ready")
        return copy("Ready", "Sẵn sàng");
    if (value == "accepted")
        return copy("Accepted", "Đã nghiệm thu");
    if (value == "continuity")
        return copy("Resume required", "Cần tiếp tục qua Continuity");
    if (value == "awaiting-review")
        return copy("Awaiting review", "Đang chờ rà soát");
    if (value == "verification-pending")
        return copy("Verification pending", "Đang chờ kiểm chứng");
    if (value == "verification-failed")
        return copy("Verification failed", "Kiểm chứng thất bại");
    if (value == "matched")
        return copy("Matched", "Khớp");
    if (value == "binding-mismatch")
        return copy("Mismatch", "Không khớp");
    if (value == "NOT_CONFIGURED")
        return copy("Not configured", "Chưa cấu hình");
    if (value == "available" || value == "AVAILABLE")
        return copy("Available", "Khả dụng");
    if (value == "unavailable" || value == "UNAVAILABLE")
        return copy("Unavailable", "Chưa khả dụng");
    if (value == "NOT_RUN")
        return copy("NOT_RUN · Not run", "NOT_RUN · Chưa chạy");
    if (value == "AMBIGUOUS")
        return copy("Selection required", "Cần chọn checkpoint");
    if (value == "NONE")
        return copy("No checkpoint", "Chưa có checkpoint");
    if (value == "PREVIEW")
        return copy("Preview", "Xem trước");
    return value.isEmpty() ? QStringLiteral("—") : value;
}

inline void badge(QVBoxLayout *layout, const Copy &copy, const QString &value)
{
    if (value.isEmpty())
        return;
    auto *result = label(statusText(copy, value), "badge");
    result->setWordWrap(false);
    result->setProperty("severity", severity(value));
    result->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    layout->addWidget(result, 0, Qt::AlignLeft);
}

inline void unavailable(QVBoxLayout *layout, const Copy &copy, const QJsonObject &source)
{
    if (source.value("status") != "PASS")
        badge(layout, copy, text(source, "status"));
    const auto reason = text(source, "reason");
    note(layout, reason.isEmpty() ? copy("No observation available.", "Chưa có dữ liệu quan sát.") : reason);
}

inline void statusLine(QVBoxLayout *layout, const Copy &copy, const QString &title, const QString &state,
                const QString &caption = {}, const char *titleRole = nullptr)
{
    auto *widget = new QWidget;
    auto *row = new QHBoxLayout(widget);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    row->addWidget(label(title, titleRole), 1);
    if (!state.isEmpty()) {
        auto *value = label(caption.isEmpty() ? statusText(copy, state) : caption, "badge");
        value->setWordWrap(false);
        value->setProperty("severity", severity(state));
        value->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        row->addWidget(value, 0, Qt::AlignRight | Qt::AlignVCenter);
    }
    layout->addWidget(widget);
}

inline QPushButton *action(QVBoxLayout *layout, const QString &caption, const std::function<void()> &callback)
{
    if (!callback)
        return nullptr;
    auto *button = new QPushButton(caption);
    button->setObjectName("textAction");
    button->setCursor(Qt::PointingHandCursor);
    QObject::connect(button, &QPushButton::clicked, button, callback);
    layout->addWidget(button, 0, Qt::AlignLeft);
    return button;
}

inline void openPage(QVBoxLayout *layout, const QString &caption, const Navigate &navigate, const QString &page)
{
    if (navigate)
        action(layout, caption, [navigate, page] { navigate(page); });
}

inline void openDetails(QVBoxLayout *layout, const QString &caption, const Details &details,
                 const QString &query, const QString &record)
{
    if (details && !record.isEmpty())
        action(layout, caption, [details, query, record] { details(query, record); });
}

class ResponsivePair final : public QWidget {
public:
    explicit ResponsivePair(QVBoxLayout *parent, int leftWeight = 1)
    {
        columns_ = new QBoxLayout(QBoxLayout::TopToBottom, this);
        columns_->setContentsMargins(0, 0, 0, 0);
        columns_->setSpacing(14);
        for (size_t i = 0; i < layouts_.size(); ++i) {
            auto *widget = new QWidget;
            layouts_[i] = stack(widget, 14);
            columns_->addWidget(widget, i == 0 ? leftWeight : 1);
        }
        parent->addWidget(this);
    }

    QVBoxLayout *left() const { return layouts_[0]; }
    QVBoxLayout *right() const { return layouts_[1]; }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        columns_->setDirection(event->size().width() >= 700
            ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    }

private:
    QBoxLayout *columns_;
    std::array<QVBoxLayout *, 2> layouts_;
};

struct Bar {
    double value;
    QColor color;
};

class MeasureBar final : public QWidget {
public:
    MeasureBar(QList<Bar> segments, double scale, const QString &description, int height = 9)
        : segments_(std::move(segments)), scale_(scale)
    {
        setFixedHeight(height);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(description);
        setToolTip(description);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF track(rect());
        QPainterPath outline;
        outline.addRoundedRect(track, height() / 2.0, height() / 2.0);
        painter.setClipPath(outline);
        QColor background = palette().color(QPalette::Text);
        background.setAlpha(34);
        painter.fillRect(track, background);
        if (scale_ <= 0)
            return;
        double x = 0;
        for (const auto &segment : segments_) {
            const double width = std::clamp(segment.value / scale_, 0.0, 1.0) * track.width();
            painter.fillRect(QRectF(x, 0, width, track.height()), segment.color);
            x += width;
        }
    }

private:
    QList<Bar> segments_;
    double scale_;
};

const QColor blue("#5285ec");
const QColor green("#31a789");
const QColor red("#cf6d71");
const QColor slate("#7e91aa");
inline QString savedTime(const QJsonValue &value, const Copy &copy)
{
    if (!value.isDouble() || value.toInteger() <= 0)
        return {};
    const auto timestamp = QDateTime::fromMSecsSinceEpoch(value.toInteger()).toUTC();
    return copy("%1 UTC", "%1 UTC").arg(timestamp.toString("yyyy-MM-dd HH:mm:ss"));
}

inline QString acceptanceStatus(const QJsonObject &acceptance, const Copy &copy)
{
    if (acceptance.value("ownerAccepted").toBool())
        return copy("Owner accepted", "Chủ sở hữu đã nghiệm thu");
    if (acceptance.value("readyForOwnerAcceptance").toBool())
        return copy("Ready for owner acceptance", "Sẵn sàng để chủ sở hữu nghiệm thu");
    if (acceptance.value("readyForIndependentReview").toBool())
        return copy("Ready for independent review", "Sẵn sàng để rà soát độc lập");
    if (acceptance.value("state") == "technical-checks-outstanding")
        return copy("Technical checks outstanding", "Còn kiểm tra kỹ thuật chưa đạt");
    return text(acceptance, "state");
}

inline void verdict(QVBoxLayout *layout, const QJsonObject &data, const Copy &copy)
{
    const auto technical = data.value("technical").toObject();
    const auto acceptance = data.value("acceptance").toObject();
    statusLine(layout, copy, copy("Technical verdict", "Kết quả kỹ thuật"), text(technical, "technicalVerdict"));
    const auto state = acceptanceStatus(acceptance, copy);
    if (!state.isEmpty())
        field(layout, copy("Acceptance readiness", "Mức sẵn sàng nghiệm thu"), state);
    const auto outstanding = list(technical.value("outstanding"));
    if (!outstanding.isEmpty())
        field(layout, copy("Outstanding checks", "Kiểm tra còn thiếu"), outstanding);
}

inline QString decimal(const Copy &copy, double value, int places)
{
    const QLocale locale(copy.vietnamese ? QLocale::Vietnamese : QLocale::English);
    return locale.toString(value, 'f', places);
}

inline void artifact(QVBoxLayout *layout, const QJsonObject &data, const QString &name)
{
    if (data.isEmpty())
        return;
    field(layout, name, text(data, "path"));
    field(layout, "SHA-256", text(data, "sha256"));
}

using EvidenceProgress = std::function<void(const QString &, const QString &)>;
void continuityFixture(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy);
void quality(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Navigate &navigate);
void benchmark(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Navigate &navigate);
void evidence(QVBoxLayout *layout, const QJsonObject &response, const Copy &copy, const Navigate &navigate,
              const EvidenceProgress &openProgress);
}
