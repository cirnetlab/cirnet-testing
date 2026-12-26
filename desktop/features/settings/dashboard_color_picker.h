#pragma once

#include <QColor>
#include <QDialog>
#include <QList>
#include <QString>

class ColorPickerDialog final : public QDialog {
public:
    struct Preset {
        QColor color;
        QString name;
    };

    struct Options {
        QString title;
        QColor current;
        QColor defaultColor;
        QList<Preset> presets;
        bool vietnamese = false;
    };

    explicit ColorPickerDialog(const Options &options, QWidget *parent);
    QColor selectedColor() const { return selected_; }

private:
    void showEvent(QShowEvent *event) override;

    QList<QWidget *> paletteWidgets_;
    QColor selected_;
};
