#include "dashboard_color_picker.h"

#include <QDialogButtonBox>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <functional>

namespace {
constexpr int cornerRadius = 8;
constexpr int pointerInset = 8;
constexpr int controlHeight = 34;
constexpr int inlineGap = 8;
constexpr int maxHue = 359;

class ColorPlane final : public QWidget {
public:
    std::function<void(qreal, qreal)> changed;

    ColorPlane()
    {
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setMinimumSize(216, 166);
        setCursor(Qt::CrossCursor);
    }

    qreal saturation() const { return saturation_; }
    qreal brightness() const { return value_; }

    void setHsv(int hue, qreal saturation, qreal value)
    {
        hue_ = hue;
        saturation_ = saturation;
        value_ = value;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto area = colorRect();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;
        clip.addRoundedRect(area, cornerRadius, cornerRadius);
        painter.save();
        painter.setClipPath(clip);
        QLinearGradient saturation(area.topLeft(), area.topRight());
        saturation.setColorAt(0, Qt::white);
        saturation.setColorAt(1, QColor::fromHsv(hue_, 255, 255));
        painter.fillRect(area, saturation);
        QLinearGradient value(area.topLeft(), area.bottomLeft());
        value.setColorAt(0, QColor(0, 0, 0, 0));
        value.setColorAt(1, Qt::black);
        painter.fillRect(area, value);
        painter.restore();
        painter.setPen(QPen(palette().color(hasFocus() ? QPalette::Highlight : QPalette::Mid),
                            hasFocus() ? 2 : 1));
        painter.drawRoundedRect(area, cornerRadius, cornerRadius);
        const QPointF cursor(area.left() + area.width() * saturation_, area.bottom() - area.height() * value_);
        painter.setPen(QPen(Qt::black, 3));
        painter.drawEllipse(cursor, 6, 6);
        painter.setPen(QPen(Qt::white, 1.5));
        painter.drawEllipse(cursor, 6, 6);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        setFocus(Qt::MouseFocusReason);
        select(event->position());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons().testFlag(Qt::LeftButton)) select(event->position());
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        qreal saturation = saturation_, value = value_;
        const qreal step = event->modifiers().testFlag(Qt::ShiftModifier) ? .1 : .01;
        switch (event->key()) {
        case Qt::Key_Left: saturation -= step; break;
        case Qt::Key_Right: saturation += step; break;
        case Qt::Key_Up: value += step; break;
        case Qt::Key_Down: value -= step; break;
        default: QWidget::keyPressEvent(event); return;
        }
        if (changed) changed(qBound(0., saturation, 1.), qBound(0., value, 1.));
    }

private:
    QRectF colorRect() const { return QRectF(rect()).adjusted(pointerInset, pointerInset, -pointerInset, -pointerInset); }

    void select(const QPointF &point)
    {
        const auto area = colorRect();
        if (changed) changed(qBound(0., (point.x() - area.left()) / area.width(), 1.),
                             qBound(0., (area.bottom() - point.y()) / area.height(), 1.));
    }

    int hue_ = 0;
    qreal saturation_ = 0, value_ = 0;
};

class HueSlider final : public QSlider {
public:
    HueSlider() : QSlider(Qt::Vertical)
    {
        setRange(0, maxHue);
        setFixedWidth(24);
        setInvertedAppearance(true);
        setInvertedControls(true);
        setFocusPolicy(Qt::StrongFocus);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto track = spectrumRect();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QLinearGradient spectrum(track.topLeft(), track.bottomLeft());
        for (int stop = 0; stop <= 6; ++stop)
            spectrum.setColorAt(stop / 6., QColor::fromHsv((stop * 60) % 360, 255, 255));
        painter.setBrush(spectrum);
        painter.setPen(QPen(palette().color(hasFocus() ? QPalette::Highlight : QPalette::Mid),
                            hasFocus() ? 2 : 1));
        painter.drawRoundedRect(track, cornerRadius, cornerRadius);
        const QPointF cursor(track.center().x(), track.top() + track.height() * value() / maximum());
        painter.setBrush(QColor::fromHsv(value(), 255, 255));
        painter.setPen(QPen(Qt::black, 3));
        painter.drawEllipse(cursor, 7, 7);
        painter.setPen(QPen(Qt::white, 1.5));
        painter.drawEllipse(cursor, 7, 7);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        setFocus(Qt::MouseFocusReason);
        select(event->position().y());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons().testFlag(Qt::LeftButton)) select(event->position().y());
    }

private:
    QRectF spectrumRect() const { return QRectF(rect()).adjusted(4, pointerInset, -4, -pointerInset); }

    void select(qreal y)
    {
        const auto track = spectrumRect();
        setValue(qRound(qBound(0., (y - track.top()) / track.height(), 1.) * maximum()));
    }
};

class ColorWell final : public QWidget {
public:
    ColorWell()
    {
        setObjectName("settingsColorWell");
        setFixedSize(controlHeight, controlHeight);
    }

    void setColor(const QColor &color)
    {
        color_ = color;
        setAccessibleName(color.name().toUpper());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(palette().color(QPalette::Mid));
        painter.setBrush(color_);
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), cornerRadius, cornerRadius);
    }

private:
    QColor color_;
};

class SuggestedColor final : public QPushButton {
public:
    SuggestedColor(const QColor &color, const QString &name) : color_(color)
    {
        setFixedSize(30, 30);
        setObjectName("settingsSuggestedColor");
        setCheckable(true);
        setAutoDefault(false);
        setCursor(Qt::PointingHandCursor);
        const auto description = name + " · " + color_.name().toUpper();
        setAccessibleName(description);
        setToolTip(description);
    }

    QColor color() const { return color_; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto bounds = QRectF(rect()).adjusted(1, 1, -1, -1);
        const auto colors = palette();
        if (isEnabled() && (hasFocus() || isDown() || isChecked() || underMouse())) {
            painter.setBrush(colors.brush(isDown() ? QPalette::Mid : QPalette::AlternateBase));
            const auto role = hasFocus() ? QPalette::WindowText : isChecked() ? QPalette::Highlight : QPalette::Mid;
            painter.setPen(QPen(colors.color(role), hasFocus() || isChecked() ? 2 : 1));
            painter.drawRoundedRect(bounds, cornerRadius, cornerRadius);
        }
        if (!isEnabled()) painter.setOpacity(.45);
        painter.setPen(colors.color(QPalette::Mid));
        painter.setBrush(color_);
        painter.drawRoundedRect(bounds.adjusted(3, 3, -3, -3), 5, 5);
        if (isChecked()) {
            const auto center = bounds.center();
            QPainterPath check;
            check.moveTo(center + QPointF(-4, 0));
            check.lineTo(center + QPointF(-1, 3));
            check.lineTo(center + QPointF(5, -3));
            painter.setPen(QPen(Qt::black, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(check);
            painter.setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(check);
        }
    }

private:
    QColor color_;
};

}

ColorPickerDialog::ColorPickerDialog(const Options &options, QWidget *parent)
    : QDialog(parent), selected_(options.current)
{
    const auto text = [vietnamese = options.vietnamese](const char *english, const char *translation) {
        return QString::fromUtf8(vietnamese ? translation : english);
    };
    setObjectName("settingsColorPicker");
    setWindowTitle(options.title);
    setAccessibleName(options.title);
    auto *layout = new QVBoxLayout(this);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    layout->setContentsMargins(16, 12, 16, 14);
    layout->setSpacing(12);

    auto *content = new QHBoxLayout;
    content->setSpacing(16);
    auto *palette = new QHBoxLayout;
    palette->setSpacing(0);
    auto *plane = new ColorPlane;
    plane->setObjectName("settingsColorPlane");
    plane->setAccessibleName(text("Saturation and brightness", "Độ bão hòa và độ sáng"));
    plane->setToolTip(text("Use arrow keys to adjust. Hold Shift for larger steps.",
                           "Dùng phím mũi tên để chỉnh. Giữ Shift để tăng bước."));
    palette->addWidget(plane, 1);
    auto *hue = new HueSlider;
    hue->setObjectName("settingsColorHue");
    hue->setAccessibleName(text("Hue", "Sắc độ"));
    palette->addWidget(hue);
    content->addLayout(palette, 1);

    auto *values = new QVBoxLayout;
    values->setSpacing(6);
    values->addStretch(1);
    auto *hex = new QLineEdit;
    hex->setObjectName("settingsColorHex");
    hex->setPlaceholderText("#RRGGBB");
    auto *hexLabel = new QLabel(text("HEX color", "Mã màu HEX"));
    hexLabel->setProperty("colorPickerLabel", true);
    hexLabel->setBuddy(hex);
    hex->setAccessibleName(hexLabel->text());
    values->addWidget(hexLabel);
    auto *hexRow = new QHBoxLayout;
    hexRow->setSpacing(inlineGap);
    auto *swatch = new ColorWell;
    hexRow->addWidget(swatch, 0, Qt::AlignVCenter);
    hexRow->addWidget(hex, 1);
    values->addLayout(hexRow);

    QList<SuggestedColor *> suggestions;
    values->addSpacing(6);
    auto *suggestionsLabel = new QLabel(text("Suggested colors", "Màu đề xuất"));
    suggestionsLabel->setProperty("colorPickerLabel", true);
    values->addWidget(suggestionsLabel);
    auto *samples = new QHBoxLayout;
    samples->setSpacing(5);
    const auto addPreset = [&](const QColor &color, const QString &name) {
        auto *sample = new SuggestedColor(color, name);
        samples->addWidget(sample);
        suggestions.append(sample);
    };
    addPreset(options.defaultColor, text("Theme default", "Mặc định theo giao diện"));
    for (const auto &preset : options.presets)
        addPreset(preset.color, preset.name);
    samples->addStretch();
    values->addLayout(samples);
    auto *error = new QLabel(text("Enter six HEX digits.", "Nhập 6 chữ số HEX."));
    error->setObjectName("meta");
    auto errorPolicy = error->sizePolicy();
    errorPolicy.setRetainSizeWhenHidden(true);
    error->setSizePolicy(errorPolicy);
    error->hide();
    values->addWidget(error);
    values->addStretch(1);
    content->addLayout(values, 1);
    layout->addLayout(content);

    auto *divider = new QFrame;
    divider->setObjectName("panelDivider");
    divider->setFrameShape(QFrame::HLine);
    layout->addWidget(divider);
    auto *footer = new QHBoxLayout;
    footer->setSpacing(inlineGap);
    auto *reset = new QPushButton(text("Restore default", "Khôi phục mặc định"));
    reset->setObjectName("settingsColorDefault");
    reset->setFlat(true);
    reset->setAutoDefault(false);
    reset->setCursor(Qt::PointingHandCursor);
    footer->addWidget(reset);
    footer->addStretch();
    auto *actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *apply = actions->button(QDialogButtonBox::Ok);
    apply->setObjectName("settingsColorApply");
    apply->setText(text("Apply", "Áp dụng"));
    apply->setProperty("primary", true);
    apply->setDefault(true);
    auto *cancel = actions->button(QDialogButtonBox::Cancel);
    cancel->setObjectName("settingsColorCancel");
    cancel->setText(text("Cancel", "Hủy"));
    footer->addWidget(actions);
    layout->addLayout(footer);
    actions->layout()->setSpacing(inlineGap);
    const auto actionSize = apply->sizeHint().expandedTo(cancel->sizeHint()).expandedTo(QSize(84, controlHeight));
    apply->setFixedSize(actionSize);
    cancel->setFixedSize(actionSize);

    const auto showColor = [this, hex, hue, plane, swatch, suggestions, error, apply](
        const QColor &color, bool updateHex, bool updateHue = true) {
        const QSignalBlocker blockHex(hex), blockHue(hue);
        const auto code = color.name().toUpper();
        if (updateHex) hex->setText(code);
        if (updateHue && color.hsvHue() >= 0) hue->setValue(color.hsvHue());
        plane->setHsv(hue->value(), color.hsvSaturationF(), color.valueF());
        swatch->setColor(color);
        SuggestedColor *matchingSample = nullptr;
        for (auto *sample : suggestions) {
            if (sample->color().rgb() != color.rgb()) continue;
            matchingSample = sample;
            // An explicit preset can share the current theme's default RGB value.
            if (!selected_.isValid() || sample != suggestions.constFirst()) break;
        }
        for (auto *sample : suggestions)
            sample->setChecked(sample == matchingSample);
        error->hide();
        apply->setEnabled(true);
    };
    const auto changeColor = [this, showColor](const QColor &color, bool updateHex = true, bool updateHue = true) {
        selected_ = QColor::fromRgb(color.rgb());
        showColor(color, updateHex, updateHue);
    };

    showColor(selected_.isValid() ? selected_ : options.defaultColor, true);
    connect(hex, &QLineEdit::textChanged, this, [error, apply, changeColor](const QString &value) {
        static const QRegularExpression format(QStringLiteral("\\A#?[0-9a-fA-F]{6}\\z"));
        if (!format.match(value).hasMatch()) {
            error->show();
            apply->setEnabled(false);
            return;
        }
        changeColor(QColor(value.startsWith('#') ? value : "#" + value), false);
    });
    plane->changed = [=](qreal saturation, qreal value) {
        changeColor(QColor::fromHsvF(hue->value() / 360., saturation, value), true, false);
    };
    connect(hue, &QSlider::valueChanged, this, [plane, changeColor](int angle) {
        changeColor(QColor::fromHsvF(angle / 360., plane->saturation(), plane->brightness()), true, false);
    });
    const auto restoreDefault = [this, defaultColor = options.defaultColor, showColor] {
        selected_ = QColor();
        showColor(defaultColor, true);
    };
    connect(reset, &QPushButton::clicked, this, restoreDefault);
    for (auto *sample : suggestions) {
        if (sample == suggestions.constFirst())
            connect(sample, &QPushButton::clicked, this, restoreDefault);
        else
            connect(sample, &QPushButton::clicked, this, [changeColor, sample] { changeColor(sample->color()); });
    }
    connect(actions, &QDialogButtonBox::accepted, this, [this, apply] {
        if (apply->isEnabled()) accept();
    });
    connect(actions, &QDialogButtonBox::rejected, this, &QDialog::reject);
    paletteWidgets_ = {plane, hue, swatch};
    for (auto *sample : suggestions)
        paletteWidgets_.append(sample);
    plane->setFocus();
}

void ColorPickerDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // The styled top-level dialog does not pass the Dashboard palette through to custom-painted controls.
    const auto colors = parentWidget() ? parentWidget()->window()->palette() : palette();
    for (auto *control : paletteWidgets_)
        control->setPalette(colors);
}
