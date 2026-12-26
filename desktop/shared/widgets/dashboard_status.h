#pragma once

#include <QElapsedTimer>
#include <QLabel>
#include <QPointer>
#include <QTimer>

class DashboardStatus final : public QLabel {
public:
    enum class State { Idle, Loading, Success, Empty, Error, Refreshing, Cancelled, Stale };

    explicit DashboardStatus(const char *name);
    ~DashboardStatus() override;
    void setStatus(State state, const QString &message, bool showPlaceholder = false);
    void attachPlaceholder(QWidget *viewport);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    int heightForWidth(int width) const override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void updateMotion();

    QTimer reveal_, frame_;
    QElapsedTimer elapsed_;
    State state_ = State::Idle;
    bool revealed_ = false;
    bool showPlaceholder_ = false;
    QPointer<QWidget> placeholder_;
};
