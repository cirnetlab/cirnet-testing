#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcessEnvironment>
#include <QHash>
#include <QPointer>

#include <functional>
#include <optional>

class QWidget;

enum class DashboardLoad { Foreground, Background };

struct DashboardCommand {
    QString program;
    QStringList arguments;
    QString directory;
    QByteArray input;
    std::optional<QProcessEnvironment> environment;
    // A nonempty result prevents launch and becomes the failure detail.
    std::function<QString()> preflight;
    // Stream stdout on the process thread instead of retaining it in the bounded result buffer.
    std::function<void(const QByteArray &)> consumeOutput;
    int timeoutMs = 0;
    qsizetype outputLimit = 2 * 1024 * 1024;
    qsizetype diagnosticLimit = 16 * 1024;
    bool parseJson = false;
    bool terminateOnOverflow = true;
    DashboardLoad loading = DashboardLoad::Foreground;
    bool interactive = false;
    bool control = false;
    QString mutationKey;
    QByteArray readKey;
};

struct DashboardCommandResult {
    enum class Failure { None, Preflight, FailedToStart, TimedOut, OutputLimit, Crashed, Busy };

    QByteArray output;
    QByteArray diagnostics;
    QJsonObject json;
    QString detail;
    int exitCode = -1;
    Failure failure = Failure::None;
};

class DashboardProcess final : public QObject {
    Q_OBJECT

public:
    DashboardProcess(DashboardCommand command, QObject *owner, QObject *presentationOwner = nullptr);
    void cancel();
    void setLoading(DashboardLoad loading);
    void deliver(const DashboardCommandResult &result);

signals:
    void completed(const DashboardCommandResult &result);
    void settled();
    void cancelRequested();
    void loadingModeChanged(DashboardLoad loading);

private:
    DashboardLoad loading_;
    bool settled_ = false;
};

class DashboardLoadingState final : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    void track(DashboardProcess *process, QWidget *scope, DashboardLoad loading);

signals:
    void loadingChanged(bool active);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    struct Pending {
        QPointer<QWidget> scope;
        DashboardLoad loading;
    };
    void updateForeground();
    QHash<DashboardProcess *, Pending> pending_;
    bool foreground_ = false;
};
