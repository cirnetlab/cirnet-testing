#include "dashboard_settings.h"

#include <QCheckBox>
#include <QDialog>
#include <QLineEdit>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QFile>
#include <QLabel>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest>

class AppearanceTest final : public QObject {
    Q_OBJECT

private slots:
    void legacyAndContrast();
    void previewApplyAndReset();
    void automaticConnection();
};

void AppearanceTest::legacyAndContrast()
{
    using Mode = DashboardAppearance::Mode;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings preferences(directory.filePath("appearance.ini"), QSettings::IniFormat);
    preferences.setValue("light", false);
    preferences.setValue("fontSize", 12);
    auto appearance = DashboardAppearance::load(preferences);
    QCOMPARE(appearance.mode, Mode::Dark);
    QCOMPARE(appearance.interfaceSize, 12);
    QVERIFY(!appearance.isLight());

    preferences.setValue("appearance/background", "#191919");
    preferences.setValue("appearance/foreground", "#191919");
    preferences.setValue("appearance/accent", "#191919");
    appearance = DashboardAppearance::load(preferences);
    QCOMPARE(appearance.effectiveBackground(), QColor("#191919"));
    QVERIFY(appearance.effectiveForeground() != appearance.foreground);
    QVERIFY(appearance.effectiveAccent() != appearance.accent);
    preferences.setValue("appearance/mode", "system");
    preferences.setValue("appearance/background", "invalid");
    appearance = DashboardAppearance::load(preferences);
    QCOMPARE(appearance.mode, Mode::System);
    QVERIFY(!appearance.background.isValid());
    QVERIFY(appearance.effectiveBackground().isValid());
}

void AppearanceTest::previewApplyAndReset()
{
    using Mode = DashboardAppearance::Mode;
    using Density = DashboardAppearance::Density;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings preferences(directory.filePath("appearance.ini"), QSettings::IniFormat);
    preferences.setValue("light", false);
    preferences.setValue("repository", "retained binding");
    preferences.setValue("verificationProductProfile", "retained profile");
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", true);
    DashboardSettings settings({}, false, true, 10, false);
    settings.setAppearance(DashboardAppearance::load(preferences));
    settings.resize(770, 550);
    settings.show();

    DashboardAppearance preview;
    connect(&settings, &DashboardSettings::appearancePreviewRequested, &settings,
        [&preview](const DashboardAppearance &appearance) { preview = appearance; });
    connect(&settings, &DashboardSettings::appearanceApplied, &settings,
        [&preferences, &preview](const DashboardAppearance &appearance) {
            preview = appearance;
            appearance.save(preferences);
            preferences.sync();
        });

    const auto button = [&settings](const char *name) { return settings.findChild<QPushButton *>(name); };
    QVERIFY(button("settingsDark"));
    QVERIFY(button("settingsLight"));
    QVERIFY(button("settingsSystem"));
    QVERIFY(!button("settingsApply"));
    QVERIFY(button("settingsResetAppearance"));
    QVERIFY(button("settingsDark")->isChecked());
    button("settingsLight")->click();
    QCOMPARE(preview.mode, Mode::Light);
    QVERIFY(preview.isLight());
    button("settingsSystem")->click();
    QCOMPARE(preview.mode, Mode::System);
    QCOMPARE(DashboardAppearance::load(preferences).mode, Mode::System);
    QVERIFY(button("settingsSystem")->isChecked());

    auto *advanced = settings.findChild<QToolButton *>("settingsAdvanced");
    auto *options = settings.findChild<QWidget *>("settingsAdvancedOptions");
    QVERIFY(advanced && options);
    QVERIFY(!options->isVisible());
    advanced->click();
    QVERIFY(options->isVisible());
    auto *textSize = settings.findChild<QComboBox *>("settingsTextSize");
    auto *detailSize = settings.findChild<QComboBox *>("settingsDetailSize");
    auto *density = settings.findChild<QComboBox *>("settingsDensity");
    auto *font = settings.findChild<QComboBox *>("settingsFont");
    auto *codeSize = settings.findChild<QComboBox *>("settingsCodeSize");
    QVERIFY(textSize && detailSize && codeSize && density && font);
    textSize->setCurrentIndex(textSize->findData(14));
    detailSize->setCurrentIndex(detailSize->findData(18));
    codeSize->setCurrentIndex(codeSize->findData(13));
    density->setCurrentIndex(density->findData(static_cast<int>(Density::Compact)));
    if (font->count() > 1)
        font->setCurrentIndex(1);
    QCOMPARE(preview.interfaceSize, 14);
    QCOMPARE(preview.detailSize, 18);
    QCOMPARE(preview.codeSize, 13);
    QCOMPARE(preview.density, Density::Compact);
    QCOMPARE(preview.fontFamily, font->currentData().toString());

    const auto customColor = [&](const char *field, const QColor &color, bool accept) {
        auto *control = button(field);
        QVERIFY(control);
        control->click();
        QPointer<QDialog> picker = settings.findChild<QDialog *>("settingsColorPicker");
        QVERIFY(picker);
        auto *hex = picker->findChild<QLineEdit *>("settingsColorHex");
        QVERIFY(hex);
        const auto *actions = picker->findChild<QDialogButtonBox *>();
        QVERIFY(actions);
        auto *apply = actions->button(QDialogButtonBox::Ok);
        auto *plane = picker->findChild<QWidget *>("settingsColorPlane");
        auto *hue = picker->findChild<QSlider *>("settingsColorHue");
        auto *sample = picker->findChild<QWidget *>("settingsColorPreview");
        auto *contrast = picker->findChild<QLabel *>("settingsColorContrast");
        QVERIFY(plane && hue && sample && contrast);
        QCOMPARE(picker->findChildren<QLineEdit *>().size(), 1);
        QCOMPARE(hue->orientation(), Qt::Vertical);
        hex->setText("#nothex");
        QVERIFY(!apply->isEnabled());
        hex->setText("#123456F");
        QVERIFY(!apply->isEnabled());
        hex->setText("#336699");
        QVERIFY(apply->isEnabled());
        const auto previousHue = hue->value();
        QTest::keyClick(hue, Qt::Key_Up);
        QCOMPARE(hue->value(), previousHue - 1);
        QVERIFY(hex->text() != "#336699");
        QTest::mouseClick(hue, Qt::LeftButton, Qt::NoModifier, hue->rect().center());
        QVERIFY(qAbs(hue->value() - 180) <= 3);
        QTest::mouseClick(plane, Qt::LeftButton, Qt::NoModifier, plane->rect().center());
        const auto selected = hex->text();
        QTest::keyClick(plane, Qt::Key_Up, Qt::ShiftModifier);
        QVERIFY(hex->text() != selected);
        if (qstrcmp(field, "settingsAccentColor") == 0) {
            QPushButton *suggestion = nullptr;
            for (auto *candidate : picker->findChildren<QPushButton *>()) {
                if (candidate->isCheckable() && candidate->accessibleName().endsWith("#3478DD"))
                    suggestion = candidate;
            }
            QVERIFY(suggestion);
            suggestion->click();
            QCOMPARE(hex->text(), QString("#3478DD"));
            QCOMPARE(sample->accessibleDescription(), hex->text());
            QVERIFY(suggestion->isChecked());
            suggestion->click();
            QVERIFY(suggestion->isChecked());
            const auto blocked = preview.effectiveBackground();
            hex->setText(blocked.name());
            QVERIFY(contrast->isVisible());
            QVERIFY(!suggestion->isChecked());
            QVERIFY(sample->accessibleDescription() != hex->text().toUpper());
        }
        hex->setText(color.name().mid(1));
        QVERIFY(apply->isEnabled());
        QTRY_COMPARE(control->text(), color.name().toUpper());
        if (qstrcmp(field, "settingsAccentColor") == 0)
            QVERIFY(!DashboardAppearance::load(preferences).accent.isValid());
        const auto captures = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
        if (!captures.isEmpty() && accept && qstrcmp(field, "settingsAccentColor") == 0)
            QVERIFY(picker->grab().save(QDir(captures).filePath("settings-color-picker.png")));
        auto *action = actions->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel);
        QVERIFY(action);
        action->click();
        QTRY_VERIFY(!picker);
    };
    customColor("settingsAccentColor", QColor("#659ee0"), false);
    QVERIFY(!preview.accent.isValid());
    customColor("settingsAccentColor", QColor("#659ee0"), true);
    customColor("settingsBackground", QColor("#121926"), true);
    customColor("settingsForeground", QColor("#e8f1fb"), true);
    QCOMPARE(preview.accent, QColor("#659ee0"));
    QCOMPARE(preview.background, QColor("#121926"));
    QCOMPARE(preview.foreground, QColor("#e8f1fb"));
    for (bool accept : {false, true}) {
        button("settingsAccentColor")->click();
        QPointer<QDialog> picker = settings.findChild<QDialog *>("settingsColorPicker");
        QVERIFY(picker);
        auto *themeDefault = picker->findChild<QPushButton *>("settingsColorDefault");
        auto *actions = picker->findChild<QDialogButtonBox *>();
        auto *hex = picker->findChild<QLineEdit *>("settingsColorHex");
        QVERIFY(themeDefault && actions && hex);
        QCOMPARE(actions->buttons().size(), 2);
        QVERIFY(!themeDefault->autoDefault());
        themeDefault->click();
        QTRY_VERIFY(!preview.accent.isValid());
        QCOMPARE(hex->text(), preview.effectiveAccent().name().toUpper());
        QCOMPARE(DashboardAppearance::load(preferences).accent, QColor("#659ee0"));
        actions->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        QTRY_VERIFY(!picker);
        QCOMPARE(preview.accent, accept ? QColor() : QColor("#659ee0"));
        QCOMPARE(DashboardAppearance::load(preferences).accent, preview.accent);
    }
    auto *foreground = button("settingsForeground");
    foreground->click();
    QPointer<QDialog> picker = settings.findChild<QDialog *>("settingsColorPicker");
    QVERIFY(picker);
    auto *themeDefault = picker->findChild<QPushButton *>("settingsColorDefault");
    QVERIFY(themeDefault);
    themeDefault->click();
    auto *pickerActions = picker->findChild<QDialogButtonBox *>();
    QVERIFY(pickerActions);
    pickerActions->button(QDialogButtonBox::Ok)->click();
    QTRY_VERIFY(!picker);
    QVERIFY(!preview.foreground.isValid());
    QSettings reopened(preferences.fileName(), QSettings::IniFormat);
    QVERIFY(DashboardAppearance::load(reopened) == preview);

    button("settingsResetAppearance")->click();
    QVERIFY(preview == DashboardAppearance{});
    reopened.sync();
    QVERIFY(DashboardAppearance::load(reopened) == DashboardAppearance{});
    QCOMPARE(reopened.value("repository").toString(), QString("retained binding"));
    QCOMPARE(reopened.value("verificationProductProfile").toString(), QString("retained profile"));
    QVERIFY(!settings.findChild<QCheckBox *>("settingsAutoRefresh")->isChecked());
    QCOMPARE(settings.findChild<QComboBox *>("settingsLanguage")->currentIndex(), 1);

    const auto *scroll = settings.findChild<QScrollArea *>("settingsScroll");
    QVERIFY(scroll && scroll->widget()->minimumSizeHint().width() <= scroll->viewport()->width());
}

void AppearanceTest::automaticConnection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir checkout(directory.path());
    QVERIFY(checkout.mkpath("desktop"));
    const auto git = QStandardPaths::findExecutable("git");
    QVERIFY(!git.isEmpty());
    auto runGit = [&](const QStringList &args) -> QByteArray {
        QProcess process;
        process.setWorkingDirectory(directory.path());
        process.start(git, args);
        if (!process.waitForStarted() || !process.waitForFinished() || process.exitStatus() != QProcess::NormalExit
            || process.exitCode() != 0) return {};
        return process.readAllStandardOutput().trimmed();
    };
    QVERIFY(!runGit({"init"}).isEmpty());
    QVERIFY(!runGit({"-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
                    "commit", "--allow-empty", "-m", "Fixture commit"}).isEmpty());
    const auto revision = QString::fromLatin1(runGit({"rev-parse", "HEAD"}));
    QCOMPARE(revision.size(), 40);

    auto engine = checkout.filePath("cirnet-task");
#ifdef Q_OS_WIN
    engine += ".exe";
#endif
    const auto executable = QCoreApplication::applicationFilePath();
    QVERIFY(QFile::copy(executable, engine));
    QFile bridge(checkout.filePath("desktop/read-core.ps1"));
    QVERIFY(bridge.open(QIODevice::WriteOnly));
    bridge.close();
    const auto profilePath = checkout.filePath("profile.json");
    QFile profileFile(profilePath);
    QVERIFY(profileFile.open(QIODevice::WriteOnly));
    QCOMPARE(profileFile.write("{}"), 2);
    profileFile.close();

    DashboardSettings settings({}, true, false, 10, false);
    bool allowed = true;
    settings.connectionChangeAllowed = [&] { return allowed; };
    DashboardConnection saved;
    int saves = 0;
    connect(&settings, &DashboardSettings::connectionSaved, &settings, [&](const DashboardConnection &connection) {
        saved = connection;
        ++saves;
    });
    settings.show();
    settings.findChild<QLineEdit *>("workspaceRepository")->setText(directory.path());
    settings.findChild<QLineEdit *>("workspaceEngine")->setText(engine);
    settings.findChild<QLineEdit *>("workspacePowerShell")->setText(executable);
    auto *rev = settings.findChild<QLineEdit *>("workspaceRevision");
    auto *status = settings.findChild<QLabel *>("workspaceStatus");
    QVERIFY(rev && status);

    rev->setText(QString(40, '0'));
    QTest::keyClick(rev, Qt::Key_Return);
    QTRY_VERIFY(status->text().contains("unavailable"));
    QCOMPARE(saves, 0);
    rev->setText(revision);
    QTest::keyClick(rev, Qt::Key_Return);
    QTRY_COMPARE(saves, 1);
    QCOMPARE(saved.revision, revision);

    allowed = false;
    auto *profile = settings.findChild<QLineEdit *>("workspaceProfile");
    profile->setText(profilePath);
    QTest::keyClick(profile, Qt::Key_Return);
    QTRY_VERIFY(status->text().contains("active run"));
    QCOMPARE(saves, 1);
    QVERIFY(saved.profile.isEmpty());

    allowed = true;
    settings.retryPendingConnection();
    QCOMPARE(saves, 2);
    QCOMPARE(saved.profile, profilePath);

    profile->clear();
    QTest::keyClick(profile, Qt::Key_Return);
    QTRY_COMPARE(saves, 3);
    QVERIFY(saved.profile.isEmpty());
}

QTEST_MAIN(AppearanceTest)
#include "appearance_test.moc"
