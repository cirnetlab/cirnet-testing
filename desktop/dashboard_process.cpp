#include "dashboard_process.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QProcess>
#include <QSet>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

namespace {

class ProcessJob final : public QObject {
    Q_OBJECT

public:
    explicit ProcessJob(DashboardCommand command) : command_(std::move(command)) {}

    void start(int remainingMs, QThreadPool *preflightPool)
    {
        if (remainingMs == 0) {
            reject(DashboardCommandResult::Failure::TimedOut);
            return;
        }
        if (remainingMs > 0)
            QTimer::singleShot(remainingMs, this, [this] {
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
        preflightRunning_ = true;
        connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
            preflightRunning_ = false;
            watcher->deleteLater();
            if (finished_) {
                emit released();
                return;
            }
            const auto detail = watcher->result();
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
        watcher->setFuture(QtConcurrent::run(preflightPool, std::move(command_.preflight)));
    }

    void reject(DashboardCommandResult::Failure failure)
    {
        result_.failure = failure;
        finish(-1, QProcess::NormalExit);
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
        else finish(-1, QProcess::NormalExit);
    }

signals:
    void completed(const DashboardCommandResult &result);
    void released();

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
        if ((!command_.consumeOutput && output.size() > command_.outputLimit - result_.output.size()) ||
            diagnostics.size() > command_.diagnosticLimit - result_.diagnostics.size()) {
            stop(DashboardCommandResult::Failure::OutputLimit);
            return;
        }
        if (command_.consumeOutput) command_.consumeOutput(output);
        else result_.output.append(output);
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
        if (!preflightRunning_) emit released();
    }

    DashboardCommand command_;
    DashboardCommandResult result_;
    QProcess *process_ = nullptr;
    bool cancelled_ = false;
    bool finished_ = false;
    bool preflightRunning_ = false;
};

class ProcessThread final : public QObject {
public:
    explicit ProcessThread(QObject *parent) : QObject(parent)
    {
        preflightPool_.setMaxThreadCount(3);
        thread_.setObjectName("Dashboard processes");
        thread_.start();
    }

    ~ProcessThread() override
    {
        thread_.quit();
        thread_.wait();
    }

    void submit(DashboardProcess *request, DashboardCommand command)
    {
        const auto deadline = QDeadlineTimer(command.timeoutMs > 0 ? command.timeoutMs : -1);
        const auto mode = command.loading;
        const bool control = command.control;
        const bool interactive = command.interactive;
        const auto mutation = command.mutationKey;
        const auto readKey = command.readKey;
        if (!readKey.isEmpty()) {
            for (auto entry = entries_.begin(); entry != entries_.end(); ++entry) {
                if (entry->readKey != readKey || entry->requests.isEmpty() || entry->delivered) continue;
                attach(request, entry.key(), mode);
                return;
            }
        }
        auto *job = new ProcessJob(std::move(command));
        job->moveToThread(&thread_);
        connect(&thread_, &QThread::finished, job, &QObject::deleteLater);
        connect(job, &ProcessJob::completed, this, [this, job](const auto &result) {
            auto entry = entries_.find(job);
            if (entry == entries_.end()) return;
            entry->delivered = true;
            const auto requests = entry->requests;
            for (const auto &waiter : requests) {
                if (waiter.request) waiter.request->deliver(result);
            }
        }, Qt::QueuedConnection);
        connect(job, &ProcessJob::released, this, [this, job] {
            pending_.removeAll(job);
            entries_.remove(job);
            QMetaObject::invokeMethod(job, &QObject::deleteLater, Qt::QueuedConnection);
            dispatch();
        }, Qt::QueuedConnection);
        entries_.insert(job, {deadline, mutation, readKey, control, interactive});
        attach(request, job, mode);
        if (pending_.size() >= 48) {
            QMetaObject::invokeMethod(job, [job] { job->reject(DashboardCommandResult::Failure::Busy); }, Qt::QueuedConnection);
            return;
        }
        pending_.append(job);
        QTimer::singleShot(0, this, [this] { dispatch(); });
        if (!deadline.isForever()) {
            QTimer::singleShot(int(deadline.remainingTime()), this, [this, job = QPointer<ProcessJob>(job)] {
                if (job && pending_.removeAll(job.data()))
                    QMetaObject::invokeMethod(job.data(), [job] { job->reject(DashboardCommandResult::Failure::TimedOut); }, Qt::QueuedConnection);
            });
        }
    }

private:
    struct Waiter {
        QPointer<DashboardProcess> request;
        DashboardLoad loading;
    };

    struct Entry {
        QDeadlineTimer deadline;
        QString mutation;
        QByteArray readKey;
        bool control;
        bool interactive;
        bool active = false;
        bool background = false;
        bool delivered = false;
        QHash<DashboardProcess *, Waiter> requests;
    };

    void attach(DashboardProcess *request, ProcessJob *job, DashboardLoad mode)
    {
        entries_[job].requests.insert(request, {request, mode});
        const auto detach = [this, job = QPointer<ProcessJob>(job), request] {
            auto entry = entries_.find(job.data());
            if (entry == entries_.end()) return;
            entry->requests.remove(request);
            if (entry->requests.isEmpty() && !entry->delivered) {
                pending_.removeAll(job.data());
                QMetaObject::invokeMethod(job.data(), &ProcessJob::cancel, Qt::QueuedConnection);
            }
            dispatch();
        };
        connect(request, &QObject::destroyed, this, detach);
        connect(request, &DashboardProcess::cancelRequested, this, detach);
        connect(request, &DashboardProcess::loadingModeChanged, this,
                [this, job = QPointer<ProcessJob>(job), request](DashboardLoad loading) {
            auto entry = entries_.find(job.data());
            if (entry == entries_.end()) return;
            if (auto waiter = entry->requests.find(request); waiter != entry->requests.end()) waiter->loading = loading;
            dispatch();
        });
        QTimer::singleShot(0, this, [this] { dispatch(); });
    }

    void dispatch()
    {
        int regular = 0;
        bool control = false, background = false;
        QSet<QString> mutations;
        for (const auto &entry : std::as_const(entries_)) {
            if (!entry.active) continue;
            if (entry.control) control = true;
            else ++regular;
            background |= entry.background;
            if (!entry.mutation.isEmpty()) mutations.insert(entry.mutation);
        }
        // Reserve a slot for run status/cancellation when execution slots are busy.
        for (int priority = 0; priority < 3; ++priority) {
            for (qsizetype index = 0; index < pending_.size();) {
                auto *job = pending_[index];
                auto &entry = entries_[job];
                const bool low = !entry.control && !entry.interactive && std::none_of(entry.requests.cbegin(), entry.requests.cend(),
                    [](const auto &waiter) { return waiter.loading == DashboardLoad::Foreground; });
                const int rank = entry.control ? 0 : low ? 2 : 1;
                if (rank != priority || (entry.control ? control : regular >= 3)
                    || (low && background) || mutations.contains(entry.mutation)) {
                    ++index;
                    continue;
                }
                pending_.removeAt(index);
                entry.active = true;
                entry.background = low;
                if (entry.control) control = true;
                else ++regular;
                background |= low;
                if (!entry.mutation.isEmpty()) mutations.insert(entry.mutation);
                const int remaining = int(entry.deadline.remainingTime());
                QMetaObject::invokeMethod(job, [this, job, remaining] { job->start(remaining, &preflightPool_); }, Qt::QueuedConnection);
            }
        }
    }

    QThread thread_;
    QThreadPool preflightPool_;
    QHash<ProcessJob *, Entry> entries_;
    QList<ProcessJob *> pending_;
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
    service->submit(this, std::move(command));
}

void DashboardProcess::deliver(const DashboardCommandResult &result)
{
    if (std::exchange(settled_, true)) return;
    const QPointer<DashboardProcess> alive(this);
    emit completed(result);
    if (alive) emit settled();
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
