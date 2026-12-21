#pragma once

#include <QWidget>
#include <functional>
#include <memory>

class QLineEdit;

class DashboardRevisionPicker final : public QWidget {
    Q_OBJECT
public:
    DashboardRevisionPicker(const char *editorName, bool vietnamese, QWidget *parent = nullptr);
    ~DashboardRevisionPicker() override;

    QLineEdit *editor() const;
    bool setRepository(const QString &path);
    void retranslate(bool vietnamese);
    void refresh(bool force = false);
    void checkCommit(const QString &sha, std::function<void(bool)> completed);

signals:
    void commitSelected(const QString &sha);

private:
    struct State;
    std::unique_ptr<State> state_;
};
