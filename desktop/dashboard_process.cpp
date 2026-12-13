#include "dashboard_process.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QProcess>
#include <QThread>
#include <QTimer>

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
        if (command_.timeoutMs > 0)
            QTimer::singleShot(command_.timeoutMs, this, [this] {
                if (process_->state() == QProcess::NotRunning || cancelled_) return;
                stop(DashboardCommandResult::Failure::TimedOut);
            });
        process_->start();
    }

    void cancel()
    {
        cancelled_ = true;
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
        if (!cancelled_) {
            collect();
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
};

}

DashboardProcess::DashboardProcess(DashboardCommand command, QObject *owner, QObject *presentationOwner)
    : QObject(owner)
{
    for (auto *scope = presentationOwner ? presentationOwner : owner; scope; scope = scope->parent()) {
        if (auto *loading = scope->findChild<DashboardLoadingState *>(QString{}, Qt::FindDirectChildrenOnly)) {
            loading->track(this);
            break;
        }
    }

    static auto *service = new ProcessThread(QCoreApplication::instance());
    auto *job = new ProcessJob(std::move(command));
    job->moveToThread(&service->thread);
    connect(&service->thread, &QThread::finished, job, &QObject::deleteLater);
    connect(this, &QObject::destroyed, job, &ProcessJob::cancel, Qt::QueuedConnection);
    connect(job, &ProcessJob::completed, this, &DashboardProcess::completed, Qt::QueuedConnection);
    QMetaObject::invokeMethod(job, &ProcessJob::start, Qt::QueuedConnection);
}

void DashboardLoadingState::track(DashboardProcess *process)
{
    pending_.insert(process);
    if (pending_.size() == 1) emit loadingChanged(true);

    const auto finish = [this, process] {
        if (pending_.remove(process) && pending_.isEmpty()) emit loadingChanged(false);
    };
    connect(process, &DashboardProcess::completed, this, finish);
    connect(process, &QObject::destroyed, this, finish);
}

#include "dashboard_process.moc"
