#include "dashboard_preferences.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTest>

namespace {
bool writeFile(const QString &path, const QByteArray &contents)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
}

class DashboardPreferencesTest : public QObject {
    Q_OBJECT

private slots:
    void persistentLifecycle();
};

void DashboardPreferencesTest::persistentLifecycle()
{
    const auto shell = QStandardPaths::findExecutable("pwsh");
    const auto git = QStandardPaths::findExecutable("git");
    if (shell.isEmpty() || git.isEmpty()) QSKIP("PowerShell and Git are required for Storage integration.");
    const auto script = QDir(QStringLiteral(CIRNET_DASHBOARD_TEST_SOURCE)).filePath("../scripts/continuity/storage.ps1");
    QTemporaryDir fixture(QDir::current().absoluteFilePath("prefs-XXXXXX"));
    QVERIFY(fixture.isValid());
    const auto profile = fixture.filePath("profile");
    const auto first = fixture.filePath("first");
    const auto second = fixture.filePath("second");
    const auto third = fixture.filePath("third");
    const auto checkout = fixture.filePath("checkout");
    const auto otherCheckout = fixture.filePath("another");
    for (const auto &path : {profile, first, second, third, checkout, otherCheckout}) QVERIFY(QDir().mkpath(path));
    qunsetenv("CIRNET_STORAGE");
    qunsetenv("CIRNET_LOCAL_STORAGE_ROOT");
    QCoreApplication::setOrganizationName("CIRNET Settings Fixture");
    QCoreApplication::setApplicationName("Preferences Test");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile);
    for (const auto &path : {checkout, otherCheckout}) {
        QCOMPARE(QProcess::execute(git, {"-C", path, "init", "--quiet", "--template="}), 0);
        QCOMPARE(QProcess::execute(git, {"-C", path, "remote", "add", "origin",
                                         "https://github.com/cirnetlab/cirnet-testing.git"}), 0);
    }

    const auto cli = [&](const QStringList &args) {
        QProcess process;
        process.start(shell, QStringList{"-NoProfile", "-NonInteractive", "-File", script,
                                         "-Repository", checkout} + args);
        process.closeWriteChannel();
        if (!process.waitForFinished(15000)) {
            process.kill();
            process.waitForFinished();
            return QJsonObject{{"reason", "PowerShell timed out."}};
        }
        const auto bytes = process.readAllStandardOutput();
        const auto reply = QJsonDocument::fromJson(bytes).object();
        if (reply.isEmpty()) return QJsonObject{{"reason", QString::fromUtf8(process.readAllStandardError())}};
        return reply;
    };
    const auto apply = [&](const QStringList &args, const QJsonObject &preview) {
        return cli(args + QStringList{"-ConfirmChange", "-ExpectedPreview",
                                     preview.value("result").toObject().value("fingerprint").toString()});
    };
    const auto unexpectedChoice = [](const QStringList &) { return QString{}; };
    const auto noRepair = [](const QString &) { return false; };

    const auto fresh = fixture.filePath("fresh");
    QVERIFY(QDir().mkpath(fresh));
    qputenv("LOCALAPPDATA", QFile::encodeName(fresh));
    qputenv("XDG_DATA_HOME", QFile::encodeName(fresh));
    {
        DashboardPreferences unconfigured;
        QVERIFY2(unconfigured.open(shell, script, otherCheckout, {}, unexpectedChoice, noRepair),
                 qPrintable(unconfigured.notice()));
        QCOMPARE(QDir::fromNativeSeparators(unconfigured.global().fileName()),
                 fresh + "/CIRNET_STORAGE/.cirnet/storage-archives/cirnet-testing/dashboard/dashboard.ini");
        QVERIFY(QFileInfo(fresh + "/CIRNET_STORAGE/.cirnet/storage-archives/cirnet-testing/dashboard/storage.json").isFile());
        QVERIFY(!QFileInfo::exists(fresh + "/CIRNET/storage.json"));
    }
    qputenv("LOCALAPPDATA", QFile::encodeName(profile));
    qputenv("XDG_DATA_HOME", QFile::encodeName(profile));
    const QStringList configureFirst{"-Action", "Configure", "-Root", first};
    const auto initial = apply(configureFirst, cli(configureFirst));
    QCOMPARE(initial.value("status").toString(), "PASS");
    const auto locator = profile + "/CIRNET/storage.json";
    const auto locatorBytes = readFile(locator);
    QVERIFY(!locatorBytes.isEmpty());
    QCOMPARE(QJsonDocument::fromJson(locatorBytes).object().size(), 2);
    const auto paths = cli({"-Action", "Dashboard"}).value("result").toObject();
    const auto canonical = first + "/.cirnet/storage-archives/cirnet-testing/dashboard/dashboard.ini";
    QCOMPARE(QDir::fromNativeSeparators(paths.value("settings").toString()), canonical);
    const auto key = paths.value("worktreeKey").toString();
    QVERIFY(!key.isEmpty());
    const auto legacy = first + "/.cirnet-build-output/cirnet-testing/dashboard/" + key.left(16) + "/dashboard.ini";
    const QByteArray header("old\x00 Qt header", 14);
    QVERIFY(writeFile(legacy, QByteArray{}));
    {
        QSettings settings(legacy, QSettings::IniFormat);
        settings.setValue("appearance/mode", "dark");
        settings.setValue("appearance/fontFamily", "Inter");
        settings.setValue("vietnamese", true);
        settings.setValue("taskTableHeader", header);
        settings.setValue("workspace/recordFilters/Tasks/text", "unfinished");
        settings.setValue("workspace/tools/rustc", "fixture compiler");
        settings.setValue("runWorkspace/reports/savedFilters", QVariantMap{{"status", "PASS"}});
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        QSettings native;
        native.setValue("fontSize", 14);
        native.setValue("appearance/mode", "light");
        native.sync();
    }
    const auto original = readFile(legacy);
    // A conflict leaves both sources and the absent destination untouched until confirmed.
    {
        DashboardPreferences pending;
        QVERIFY(!pending.open(shell, script, checkout, {}, unexpectedChoice, noRepair));
        QVERIFY2(pending.notice().contains("awaiting a source selection"), qPrintable(pending.notice()));
        QVERIFY(!QFile::exists(canonical));
        QCOMPARE(readFile(legacy), original);
    }
    {
        DashboardPreferences migrated;
        QVERIFY2(migrated.open(shell, script, checkout, {}, [&](const QStringList &sources) {
            const auto source = QDir::toNativeSeparators(legacy);
            return sources.contains(source) ? source : QString{};
        }, noRepair), qPrintable(migrated.notice()));
        QCOMPARE(migrated.global().value("appearance/mode").toString(), "dark");
        QCOMPARE(migrated.global().value("appearance/fontFamily").toString(), "Inter");
        QCOMPARE(migrated.global().value("fontSize").toInt(), 14);
        QCOMPARE(migrated.global().value("vietnamese").toBool(), true);
        QCOMPARE(migrated.global().value("taskTableHeader").toByteArray(), header);
        QCOMPARE(migrated.workspace().value("workspace/recordFilters/Tasks/text").toString(), "unfinished");
        QCOMPARE(migrated.workspace().value("runWorkspace/reports/savedFilters").toMap().value("status").toString(), "PASS");
        QCOMPARE(migrated.workspace().value("workspace/tools/rustc").toString(), "fixture compiler");
        QCOMPARE(readFile(legacy), original);
        migrated.global().setValue("appearance/fontFamily", "Test Font");
        QVERIFY(migrated.sync());
        DashboardPreferences competing;
        QVERIFY(!competing.open(shell, script, checkout, {}, unexpectedChoice, noRepair));
        QVERIFY2(competing.notice().contains("Close the Dashboard"), qPrintable(competing.notice()));
    }
    QVERIFY(QFile::remove(legacy));
    {
        DashboardPreferences reopened;
        QVERIFY2(reopened.open(shell, script, checkout, {}, unexpectedChoice, noRepair), qPrintable(reopened.notice()));
        QCOMPARE(reopened.global().value("appearance/fontFamily").toString(), "Test Font");
        QCOMPARE(reopened.workspace().value("workspace/recordFilters/Tasks/text").toString(), "unfinished");
    }
    {
        DashboardPreferences another;
        QVERIFY2(another.open(shell, script, otherCheckout, {}, unexpectedChoice, noRepair), qPrintable(another.notice()));
        QCOMPARE(another.global().value("appearance/fontFamily").toString(), "Test Font");
        QVERIFY(!another.workspace().contains("workspace/recordFilters/Tasks/text"));
    }

    const QStringList configureSecond{"-Action", "Configure", "-Root", second};
    const auto stale = cli(configureSecond);
    const auto destination = second + "/.cirnet/storage-archives/cirnet-testing/dashboard/dashboard.ini";
    QVERIFY(writeFile(destination, "[General]\nfontSize=16\n"));
    QCOMPARE(apply(configureSecond, stale).value("status").toString(), "BLOCKED");
    const auto conflict = cli(configureSecond);
    QCOMPARE(conflict.value("result").toObject().value("plan").toObject().value("integrity").toString(), "CONFLICT");
    QCOMPARE(apply(configureSecond, conflict).value("status").toString(), "BLOCKED");
    QCOMPARE(readFile(locator), locatorBytes);
    QCOMPARE(readFile(destination), "[General]\nfontSize=16\n");
    QVERIFY(QFile::remove(destination));
    const auto sourceBytes = readFile(canonical);
    QCOMPARE(apply(configureSecond, cli(configureSecond)).value("status").toString(), "PASS");
    QCOMPARE(readFile(canonical), sourceBytes);
    QCOMPARE(readFile(destination), sourceBytes);

    {
        DashboardPreferences transferred;
        QVERIFY2(transferred.open(shell, script, checkout, {}, unexpectedChoice, noRepair), qPrintable(transferred.notice()));
        QCOMPARE(transferred.global().value("appearance/fontFamily").toString(), "Test Font");
        QCOMPARE(transferred.workspace().value("workspace/tools/rustc").toString(), "fixture compiler");
    }
    const auto badJson = QByteArray("{ malformed JSON");
    const auto storage = QFileInfo(destination).absolutePath() + "/storage.json";
    QVERIFY(writeFile(storage, badJson));
    {
        DashboardPreferences retained;
        QVERIFY2(retained.open(shell, script, checkout, {}, unexpectedChoice, noRepair), qPrintable(retained.notice()));
        QVERIFY(!retained.notice().isEmpty());
        QCOMPARE(retained.global().value("appearance/fontFamily").toString(), "Test Font");
    }
    QCOMPARE(apply(configureSecond, cli(configureSecond)).value("status").toString(), "PASS");
    const auto jsonHash = QCryptographicHash::hash(badJson, QCryptographicHash::Sha256).toHex();
    QCOMPARE(readFile(storage + "." + QString::fromLatin1(jsonHash) + ".backup"), badJson);

    const QByteArray badIni("invalid ini bytes\n");
    QVERIFY(writeFile(destination, badIni));
    {
        DashboardPreferences declined;
        QVERIFY(!declined.open(shell, script, checkout, {}, unexpectedChoice, noRepair));
        QCOMPARE(readFile(destination), badIni);
    }
    {
        DashboardPreferences repaired;
        QVERIFY2(repaired.open(shell, script, checkout, {}, unexpectedChoice, [](const QString &) { return true; }),
                 qPrintable(repaired.notice()));
    }
    const auto iniHash = QCryptographicHash::hash(badIni, QCryptographicHash::Sha256).toHex();
    QCOMPARE(readFile(destination + "." + QString::fromLatin1(iniHash) + ".backup"), badIni);
    QVERIFY(QFile::remove(destination));
    QVERIFY(QDir().mkdir(destination));
    {
        DashboardPreferences blocked;
        QVERIFY(!blocked.open(shell, script, checkout, {}, unexpectedChoice, noRepair));
        QVERIFY(QFileInfo(destination).isDir());
    }
    QVERIFY(QDir().rmdir(destination));
    {
        DashboardPreferences recovered;
        QVERIFY2(recovered.open(shell, script, checkout, {}, unexpectedChoice, noRepair), qPrintable(recovered.notice()));
        QVERIFY(QFileInfo(destination).isFile());
    }
    const QStringList transfer{"-Action", "TransferDashboard", "-Root", second, "-TargetRoot", third};
    QCOMPARE(apply(transfer, cli(transfer)).value("status").toString(), "PASS");
    const auto thirdIni = third + "/.cirnet/storage-archives/cirnet-testing/dashboard/dashboard.ini";
    QCOMPARE(readFile(thirdIni), readFile(destination));
    QVERIFY(writeFile(thirdIni, "[General]\nfontSize=15\n"));
    const QStringList keepThird{"-Action", "Configure", "-Root", third, "-KeepDashboardSettings"};
    QCOMPARE(apply(keepThird, cli(keepThird)).value("status").toString(), "PASS");
    QCOMPARE(readFile(thirdIni), "[General]\nfontSize=15\n");
    QVERIFY(QFileInfo(destination).isFile());

    const auto invalidLocator = QByteArray("{\"schemaVersion\":1,\"root\":7}\n");
    QVERIFY(writeFile(locator, invalidLocator));
    {
        DashboardPreferences blocked;
        QVERIFY(!blocked.open(shell, script, checkout, {}, unexpectedChoice, noRepair));
        QVERIFY2(blocked.notice().contains("Invalid CIRNET storage profile"), qPrintable(blocked.notice()));
    }
    QCOMPARE(apply(keepThird, cli(keepThird)).value("status").toString(), "PASS");
    const auto locatorHash = QCryptographicHash::hash(invalidLocator, QCryptographicHash::Sha256).toHex();
    QCOMPARE(readFile(locator + "." + QString::fromLatin1(locatorHash) + ".backup"), invalidLocator);
}

QTEST_GUILESS_MAIN(DashboardPreferencesTest)
#include "preferences_test.moc"
