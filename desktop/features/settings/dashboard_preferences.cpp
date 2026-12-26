#include "dashboard_preferences.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFutureWatcher>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStringDecoder>
#include <QTemporaryFile>
#include <QTimer>
#include <QThread>
#include <QtConcurrentRun>

namespace {
using Values = QMap<QString, QVariant>;
constexpr auto maxIniBytes = 4 * 1024 * 1024;

QString digest(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool readBytes(const QString &path, QByteArray &bytes)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly) || file.size() > maxIniBytes) return false;
    bytes = file.read(maxIniBytes + 1);
    return bytes.size() <= maxIniBytes && file.atEnd() && file.error() == QFileDevice::NoError;
}

bool saveBytes(const QString &path, const QByteArray &bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

bool saveNewBytes(const QString &path, const QByteArray &bytes)
{
    QTemporaryFile file(path + ".XXXXXX");
    if (!file.open() || file.write(bytes) != bytes.size() || !file.flush()) return false;
    file.close();
    // QTemporaryFile publishes in the same directory and refuses to replace a destination.
    if (!file.rename(path)) return false;
    file.setAutoRemove(false);
    return true;
}

Values settingsValues(QSettings &settings)
{
    Values values;
    for (const auto &key : settings.allKeys()) values.insert(key, settings.value(key));
    return values;
}

bool readIni(const QString &snapshot, const QByteArray &bytes, Values &result)
{
    QStringDecoder decode(QStringDecoder::Utf8);
    const auto contents = QString(decode(bytes));
    if (decode.hasError() || contents.contains(QChar::Null)) return false;
    bool continuation = false;
    for (const auto &raw : contents.split(u'\n')) {
        const auto line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(u';') || line.startsWith(u'#')) continue;
        if (!continuation && (line.startsWith(u'[') ? !line.contains(u']') : line.indexOf(u'=') < 1)) return false;
        qsizetype slashes = 0;
        while (slashes < line.size() && line.at(line.size() - 1 - slashes) == u'\\') ++slashes;
        continuation = slashes % 2;
    }
    if (continuation || !saveBytes(snapshot, bytes)) return false;
    QSettings reader(snapshot, QSettings::IniFormat);
    result = settingsValues(reader);
    return reader.status() == QSettings::NoError;
}

bool workspaceKey(const QString &key)
{
    static const QStringList bindings{"repository", "revision", "engine", "pwsh", "profile",
                                      "verificationRustc", "verificationProductProfile"};
    return bindings.contains(key) || key.startsWith("runWorkspace/")
        || (key.startsWith("workspace/") && !key.startsWith("workspace/dashboard")
            && !key.startsWith("workspace/columns/plan") && key != "workspace/storageRepositoryColumns");
}

struct Source {
    QString name;
    Values values;
};

bool sameRepository(const QString &first, const QString &second)
{
    if (first.isEmpty()) return false;
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    return QDir::cleanPath(QDir::fromNativeSeparators(first))
        .compare(QDir::cleanPath(QDir::fromNativeSeparators(second)), sensitivity) == 0;
}

bool publish(const QString &path, const QTemporaryDir &temporary, const Values &values,
             bool existed, const QByteArray &original)
{
    const auto stage = temporary.filePath("settings-stage.ini");
    {
        QSettings writer(stage, QSettings::IniFormat);
        for (auto it = values.cbegin(); it != values.cend(); ++it) writer.setValue(it.key(), it.value());
        writer.sync();
        if (writer.status() != QSettings::NoError) return false;
    }
    QByteArray bytes;
    Values verified;
    if (!readBytes(stage, bytes) || !readIni(temporary.filePath("settings-check.ini"), bytes, verified)
        || values != verified) return false;
    if (!existed) return saveNewBytes(path, bytes);
    QByteArray current;
    return readBytes(path, current) && current == original && saveBytes(path, bytes);
}

QJsonObject sessionReply(QProcess &process)
{
    if (!process.canReadLine() && process.state() != QProcess::NotRunning) {
        QEventLoop waiting;
        QTimer deadline;
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, &waiting, &QEventLoop::quit);
        QObject::connect(&process, &QProcess::readyReadStandardOutput, &waiting, [&] {
            if (process.canReadLine() || process.bytesAvailable() >= 256 * 1024) waiting.quit();
        });
        QObject::connect(&process, &QProcess::finished, &waiting, &QEventLoop::quit);
        QObject::connect(&process, &QProcess::errorOccurred, &waiting, &QEventLoop::quit);
        deadline.start(12000);
        waiting.exec();
    }
    return QJsonDocument::fromJson(process.readLine(256 * 1024)).object();
}

void closeSession(QProcess &process)
{
    if (process.state() == QProcess::NotRunning) return;
    QEventLoop waiting;
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&process, &QProcess::finished, &waiting, &QEventLoop::quit);
    QObject::connect(&deadline, &QTimer::timeout, &waiting, &QEventLoop::quit);
    process.closeWriteChannel();
    if (process.state() == QProcess::NotRunning) return;
    deadline.start(2000);
    waiting.exec();
    if (process.state() == QProcess::NotRunning) return;
    process.kill();
    deadline.start(2000);
    waiting.exec();
}
}

DashboardPreferences::DashboardPreferences() = default;

DashboardPreferences::~DashboardPreferences()
{
    workspace_.reset();
    global_.reset();
    closeSession(session_);
}

void DashboardPreferences::useIsolated(const QString &path)
{
    global_ = std::make_unique<QSettings>(path.isEmpty() ? temporary_.filePath("dashboard.ini") : path, QSettings::IniFormat);
}

bool DashboardPreferences::open(const QString &shell, const QString &script, const QString &repository,
                                const QString &legacy, const SelectSource &selectSource,
                                const ConfirmRecovery &confirmRecovery)
{
    // The pipe owns the same lease that Storage Core takes before changing roots.
    QStringList args{"-NoProfile", "-NonInteractive", "-File", script, "-Action", "DashboardSession",
                     "-Repository", repository};
    if (!legacy.isEmpty()) args << "-LegacySettings" << legacy;
#ifdef Q_OS_WIN
    session_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *arguments) {
        arguments->flags |= 0x08000000; // CREATE_NO_WINDOW
    });
#endif
    session_.start(shell, args);
    const auto reply = sessionReply(session_);
    QEventLoop waiting;
    QFutureWatcher<bool> read;
    QObject::connect(&read, &QFutureWatcher<bool>::finished, &waiting, &QEventLoop::quit);
    auto *ownerThread = QThread::currentThread();
    const auto askSource = [&](const QStringList &sources) {
        QString choice;
        QMetaObject::invokeMethod(&waiting, [&] { choice = selectSource(sources); }, Qt::BlockingQueuedConnection);
        return choice;
    };
    const auto askRecovery = [&](const QString &path) {
        bool accepted = false;
        QMetaObject::invokeMethod(&waiting, [&] { accepted = confirmRecovery(path); }, Qt::BlockingQueuedConnection);
        return accepted;
    };
    read.setFuture(QtConcurrent::run([&, ownerThread] {
        if (!loadSettings(reply, repository, askSource, askRecovery)) return false;
        global_->moveToThread(ownerThread);
        workspace_->moveToThread(ownerThread);
        return true;
    }));
    if (!read.isFinished()) waiting.exec();
    return read.result();
}

bool DashboardPreferences::loadSettings(const QJsonObject &reply, const QString &repository, const SelectSource &selectSource,
                                       const ConfirmRecovery &confirmRecovery)
{
    const auto result = reply.value("result").toObject();
    const auto path = result.value("settings").toString();
    const auto scope = result.value("worktreeKey").toString();
    if (reply.value("status") != "PASS" || path.isEmpty() || scope.isEmpty() || !temporary_.isValid()) {
        notice_ = reply.value("reason").toString("Storage Core could not open the Dashboard settings session.");
        return false;
    }
    notice_ = result.value("warning").toString();
    verificationStorage_ = result.value("verificationStorage").toString();
    storageRoot_ = result.value("root").toString();

    QByteArray original;
    Values values;
    const bool existed = QFileInfo::exists(path);
    const bool readable = !existed || readBytes(path, original);
    if (!readable) {
        notice_ = "The Dashboard INI is inaccessible or too large.";
        return false;
    }
    if (existed && !readIni(temporary_.filePath("current.ini"), original, values)) {
        if (!confirmRecovery(path)) {
            notice_ = "The Dashboard INI needs repair.";
            return false;
        }
        const auto hash = digest(original);
        const auto backup = path + "." + hash + ".backup";
        QByteArray check;
        if ((!QFileInfo::exists(backup) && !saveNewBytes(backup, original)) ||
            !readBytes(backup, check) || digest(check) != hash) {
            notice_ = "The damaged Dashboard INI could not be backed up.";
            return false;
        }
        values.clear();
    }

    const auto marker = "migration/worktrees/" + scope;
    const auto prefix = "worktrees/" + scope + "/";
    if (!values.contains(marker)) {
        const bool first = !values.contains("migration/version");
        QList<Source> sources;
        int index = 0;
        for (const auto &candidate : result.value("legacy").toArray()) {
            const auto entry = candidate.toObject();
            const auto name = entry.value("path").toString();
            QByteArray bytes;
            Values imported;
            if (!readBytes(name, bytes) || digest(bytes) != entry.value("sha256").toString()
                || !readIni(temporary_.filePath(QString("legacy-%1.ini").arg(++index)), bytes, imported)) {
                notice_ = "A legacy Dashboard INI could not be verified. It was left at " + QDir::toNativeSeparators(name);
                continue;
            }
            sources.append({QDir::toNativeSeparators(name), std::move(imported)});
        }
        if (first) {
            QSettings native;
            native.setFallbacksEnabled(false);
            const auto imported = settingsValues(native);
            native.sync();
            if (native.status() == QSettings::NoError && !imported.isEmpty() && imported == settingsValues(native))
                sources.append({native.fileName(), imported});
        }

        if (first) {
            // An existing unscoped INI is authoritative over an older source.
            const auto previous = values;
            for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
                if (!workspaceKey(it.key())) continue;
                values.insert(prefix + it.key(), it.value());
                values.remove(it.key());
            }
        }
        Values merged;
        bool conflict = false;
        for (auto &source : sources) {
            Values eligible;
            const auto boundRepository = source.values.value("repository").toString();
            for (auto it = source.values.cbegin(); it != source.values.cend(); ++it) {
                const bool local = workspaceKey(it.key());
                if (!local && (!first || it.key().startsWith("worktrees/") || it.key().startsWith("migration/"))) continue;
                if (local && !boundRepository.isEmpty() && !sameRepository(boundRepository, repository)) continue;
                const auto key = local ? prefix + it.key() : it.key();
                if (values.contains(key)) continue;
                eligible.insert(key, it.value());
                conflict |= merged.contains(key) && merged.value(key) != it.value();
                if (!merged.contains(key)) merged.insert(key, it.value());
            }
            source.values = std::move(eligible);
        }
        if (conflict) {
            QStringList names;
            for (const auto &source : sources) if (!source.values.isEmpty()) names << source.name;
            const auto chosen = selectSource(names);
            if (chosen.isEmpty() || !names.contains(chosen)) {
                notice_ = "Conflicting legacy settings are awaiting a source selection.";
                return false;
            }
            for (const auto &source : sources) {
                if (source.name != chosen) continue;
                for (auto it = source.values.cbegin(); it != source.values.cend(); ++it) merged.insert(it.key(), it.value());
                break;
            }
        }
        for (auto it = merged.cbegin(); it != merged.cend(); ++it) values.insert(it.key(), it.value());
        values.insert(marker, "1");
        values.insert("migration/version", "1");

        if (!publish(path, temporary_, values, existed, original)) {
            notice_ = "The Dashboard INI changed or could not be saved atomically.";
            return false;
        }
    }

    global_ = std::make_unique<QSettings>(path, QSettings::IniFormat);
    workspace_ = std::make_unique<QSettings>(path, QSettings::IniFormat);
    workspace_->beginGroup("worktrees/" + scope);
    if (global_->isWritable()) return true;
    workspace_.reset();
    global_.reset();
    notice_ = "The Dashboard INI cannot be written.";
    return false;
}

bool DashboardPreferences::sync()
{
    global_->sync();
    if (workspace_) workspace_->sync();
    return global_->status() == QSettings::NoError && (!workspace_ || workspace_->status() == QSettings::NoError);
}
