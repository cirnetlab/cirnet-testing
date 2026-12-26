#pragma once
#include "registry_controls.h"
namespace Testing {
struct ProductForm {
    void build(QWidget *editor);
    QLabel *configureTitle, *reviewTitle, *review, *suggestionTitle;
    DashboardDisclosure *profileRaw, *advanced;
    QPushButton *discard;
    QPlainTextEdit *previewText = nullptr;
    QLabel *profileStatus = nullptr;
    QComboBox *suggestions = nullptr;
    QPushButton *applySuggestion = nullptr;
    QLabel *listLabel = nullptr;
    QLabel *adapterLabel = nullptr;
    QLabel *selectorLabel = nullptr;
    QLabel *idLabel = nullptr;
    QLabel *executableLabel = nullptr;
    QLabel *guideLabel = nullptr;
    QLabel *dependencyLabel = nullptr;
    QLabel *browserLabel = nullptr;
    QLineEdit *id = nullptr;
    QLineEdit *executable = nullptr;
    QLineEdit *guide = nullptr;
    QLineEdit *dependencies = nullptr;
    QLineEdit *browsers = nullptr;
    QComboBox *checkList = nullptr;
    QComboBox *adapter = nullptr;
    QComboBox *selector = nullptr;
    QPushButton *exeBrowse = nullptr;
    QPushButton *guideBrowse = nullptr;
    QPushButton *dependencyBrowse = nullptr;
    QPushButton *browserBrowse = nullptr;
    QPushButton *update = nullptr;
    QPushButton *remove = nullptr;
    QPushButton *load = nullptr;
    QPushButton *validate = nullptr;
    QPushButton *preview = nullptr;
    QPushButton *save = nullptr;
};
}
