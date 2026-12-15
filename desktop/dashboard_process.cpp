#include "dashboard_process.h"

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QProcess>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <QtConcurrentRun>

#include <utility>

namespace {

class ProcessThread final : public QObject {
public:
    explicit ProcessThread(QObject *parent) : QObject(parent)
    {
        thread.setObjectName("Dashboard processes");
        thread.start();
    }

    ~ProcessThread() override
    {
        thread.quit();
        thread.wait();
    }

    QThread thread;
};

class ProcessJob final : public QObject {
    Q_OBJECT

public:
    explicit ProcessJob(DashboardCommand command) : command_(std::move(command)) {}

    void start()
    {
        if (command_.timeoutMs > 0)
            QTimer::singleShot(command_.timeoutMs, this, [this] {
                if (finished_ || cancelled_) return;
                if (process_) {
                    if (process_->state() != QProcess::NotRunning) stop(DashboardCommandResult::Failure::TimedOut);
                } else {
                    result_.failure = DashboardCommandResult::Failure::TimedOut;
                    finish(-1, QProcess::NormalExit);
                }
            });
        if (!command_.preflight) {
            launch();
            return;
        }
        auto *watcher = new QFutureWatcher<QString>(this);
        connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
            const auto detail = watcher->result();
            watcher->deleteLater();
            if (finished_ || cancelled_) return;
            if (!detail.isEmpty()) {
                result_.failure = DashboardCommandResult::Failure::Preflight;
                result_.detail = detail;
                finish(-1, QProcess::NormalExit);
            } else if (command_.program.isEmpty()) {
                finish(0, QProcess::NormalExit);
            } else {
                launch();
            }
        });
        // A filesystem probe must not block the process thread or its deadlines.
        watcher->setFuture(QtConcurrent::run(std::move(command_.preflight)));
    }

    void launch()
    {
        process_ = new QProcess(this);
        process_->setProgram(command_.program);
        process_->setArguments(command_.arguments);
        process_->setWorkingDirectory(command_.directory);
        if (command_.environment) process_->setProcessEnvironment(*command_.environment);
        if (command_.input.isEmpty()) process_->setStandardInputFile(QProcess::nullDevice());
#ifdef Q_OS_WIN
        process_->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
            args->flags |= 0x08000000; // CREATE_NO_WINDOW
        });
#endif
        connect(process_, &QProcess::started, this, [this] {
            if (command_.input.isEmpty()) return;
            process_->write(command_.input);
            process_->closeWriteChannel();
        });
        connect(process_, &QProcess::readyReadStandardOutput, this, &ProcessJob::collect);
        connect(process_, &QProcess::readyReadStandardError, this, &ProcessJob::collect);
        connect(process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            result_.failure = DashboardCommandResult::Failure::FailedToStart;
            result_.detail = process_->errorString();
            finish(-1, QProcess::CrashExit);
        });
        connect(process_, &QProcess::finished, this, &ProcessJob::finish);
        process_->start();
    }

    void cancel()
    {
        if (std::exchange(cancelled_, true) || finished_) return;
        if (process_ && process_->state() != QProcess::NotRunning) process_->kill();
        else deleteLater();
    }

signals:
    void completed(const DashboardCommandResult &result);

private:
    void stop(DashboardCommandResult::Failure failure)
    {
        if (result_.failure != DashboardCommandResult::Failure::None && failure != DashboardCommandResult::Failure::TimedOut) return;
        result_.failure = failure;
        if (failure == DashboardCommandResult::Failure::OutputLimit && !command_.terminateOnOverflow) return;
        if (process_->state() != QProcess::NotRunning) process_->kill();
    }

    void collect()
    {
        const auto output = process_->readAllStandardOutput();
        const auto diagnostics = process_->readAllStandardError();
        if (cancelled_ || result_.failure != DashboardCommandResult::Failure::None) return;
        if (output.size() > command_.outputLimit - result_.output.size() ||
            diagnostics.size() > command_.diagnosticLimit - result_.diagnostics.size()) {
            stop(DashboardCommandResult::Failure::OutputLimit);
            return;
        }
        result_.output.append(output);
        result_.diagnostics.append(diagnostics);
    }

    void finish(int exitCode, QProcess::ExitStatus exitStatus)
    {
        if (std::exchange(finished_, true)) return;
        if (!cancelled_) {
            if (process_) collect();
            result_.exitCode = exitCode;
            if (exitStatus != QProcess::NormalExit && result_.failure == DashboardCommandResult::Failure::None)
                result_.failure = DashboardCommandResult::Failure::Crashed;
            if (command_.parseJson && result_.failure == DashboardCommandResult::Failure::None) {
                result_.json = QJsonDocument::fromJson(result_.output).object();
                result_.output.clear();
            }
            emit completed(result_);
        }
        deleteLater();
    }

    DashboardCommand command_;
    DashboardCommandResult result_;
    QProcess *process_ = nullptr;
    bool cancelled_ = false;
    bool finished_ = false;
};

}

DashboardProcess::DashboardProcess(DashboardCommand command, QObject *owner, QObject *presentationOwner)
    : QObject(owner), loading_(command.loading)
{
    QWidget *presentation = nullptr;
    for (auto *scope = presentationOwner ? presentationOwner : owner; scope; scope = scope->parent()) {
        if (!presentation) presentation = qobject_cast<QWidget *>(scope);
        if (auto *loading = scope->findChild<DashboardLoadingState *>(QString{}, Qt::FindDirectChildrenOnly)) {
            loading->track(this, presentation, loading_);
            break;
        }
    }

    static auto *service = new ProcessThread(QCoreApplication::instance());
    auto *job = new ProcessJob(std::move(command));
    job->moveToThread(&service->thread);
    connect(&service->thread, &QThread::finished, job, &QObject::deleteLater);
    connect(this, &QObject::destroyed, job, &ProcessJob::cancel, Qt::QueuedConnection);
    connect(this, &DashboardProcess::cancelRequested, job, &ProcessJob::cancel, Qt::QueuedConnection);
    connect(job, &ProcessJob::completed, this, [this](const auto &result) {
        if (std::exchange(settled_, true)) return;
        emit settled();
        emit completed(result);
    }, Qt::QueuedConnection);
    QMetaObject::invokeMethod(job, &ProcessJob::start, Qt::QueuedConnection);
}

void DashboardProcess::cancel()
{
    if (std::exchange(settled_, true)) return;
    emit cancelRequested();
    emit settled();
}

void DashboardProcess::setLoading(DashboardLoad loading)
{
    if (settled_ || loading_ == loading) return;
    loading_ = loading;
    emit loadingModeChanged(loading);
}

void DashboardLoadingState::track(DashboardProcess *process, QWidget *scope, DashboardLoad loading)
{
    if (!scope) return;
    pending_.insert(process, {scope, loading});
    scope->installEventFilter(this);
    connect(scope, &QObject::destroyed, this, &DashboardLoadingState::updateForeground, Qt::UniqueConnection);
    const auto finish = [this, process] {
        if (pending_.remove(process)) updateForeground();
    };
    connect(process, &DashboardProcess::settled, this, finish);
    connect(process, &QObject::destroyed, this, finish);
    connect(process, &DashboardProcess::loadingModeChanged, this, [this, process](DashboardLoad mode) {
        if (auto item = pending_.find(process); item != pending_.end()) {
            item->loading = mode;
            updateForeground();
        }
    });
    updateForeground();
}

bool DashboardLoadingState::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::Show || event->type() == QEvent::Hide)
        updateForeground();
    return QObject::eventFilter(object, event);
}

void DashboardLoadingState::updateForeground()
{
    bool active = false;
    for (const auto &item : std::as_const(pending_)) {
        if (item.loading == DashboardLoad::Foreground && item.scope && item.scope->isVisible()) {
            active = true;
            break;
        }
    }
    if (active == foreground_) return;
    foreground_ = active;
    emit loadingChanged(active);
}

#include "dashboard_process.moc"
