#include "dashboard.h"
#include "dashboard_activity.h"
#include "dashboard_workflow.h"

#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QTimeZone>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHeaderView>
#include <QScrollArea>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QScrollBar>
#include <QStyleOptionComboBox>
#include <QDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QTabWidget>
#include <QTableView>
#include <QTest>
#include <QTextBrowser>
#include <QTimer>
#include <QTableWidget>
#include <QTabBar>
#include <QToolButton>

namespace {

QByteArray bytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QJsonObject planAction(const DashboardConnection &connection, const QString &action, const QJsonObject &request = {})
{
    QProcess process;
    process.start(connection.shell, {"-NoProfile", "-NonInteractive", "-File",
        QDir(connection.repository).filePath("scripts/development-plan.ps1"),
        "-Action", action, "-Repository", connection.repository, "-Isolated"});
    if (!process.waitForStarted(5000))
        return {};
    process.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
    process.closeWriteChannel();
    if (!process.waitForFinished(25000))
        return {};
    const auto response = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
    if (process.exitCode() != 0 || response.value("status") != "PASS") {
        qWarning().noquote() << response.value("reason").toString() << process.readAllStandardError();
        return {};
    }
    return response.value("result").toObject();
}

void confirmSave(QPushButton *button)
{
    QTimer::singleShot(0, [] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (dialog && dialog->button(QMessageBox::Save))
            dialog->button(QMessageBox::Save)->click();
    });
    button->click();
}

bool hasVisibleText(const QWidget &window, const QString &fragment)
{
    for (const auto *label : window.findChildren<QLabel *>())
        if (label->isVisible() && label->text().contains(fragment))
            return true;
    return false;
}

bool saveJson(const QString &path, const QJsonObject &value)
{
    QSaveFile file(path);
    const auto data = QJsonDocument(value).toJson();
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QByteArray gitHead(const DashboardConnection &connection)
{
    QProcess git;
    git.start("git", {"-C", connection.repository, "rev-parse", "HEAD"});
    return git.waitForFinished(5000) && git.exitCode() == 0 ? git.readAllStandardOutput().trimmed() : QByteArray{};
}

QTreeWidgetItem *planningRow(QTreeWidget *tree, const QString &id)
{
    if (!tree) return nullptr;
    for (QTreeWidgetItemIterator it(tree, QTreeWidgetItemIterator::NotHidden); *it; ++it)
        if ((*it)->data(0, Qt::UserRole) == id) return *it;
    return nullptr;
}

void openPlanningRow(QTreeWidget *tree, QTreeWidgetItem *item)
{
    tree->setCurrentItem(item);
    tree->scrollToItem(item);
    tree->setFocus();
    QTest::keyClick(tree, Qt::Key_Space);
}

bool screenshot(QWidget &window, const QDir &output, const QString &name)
{
    return window.grab().save(output.filePath(name));
}

} // namespace

class DashboardSupportTest : public QObject {
    Q_OBJECT

private slots:
    void nativePlanningProgressAndContinuity();
    void nativePlanningLifecycle();
    void nativePlanningLayouts();
    void nativeProgressTimeline();
    void nativeProductReportInspection();
};

void DashboardSupportTest::nativePlanningProgressAndContinuity()
{
    const auto input = qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_FIXTURE");
    if (input.isEmpty())
        QSKIP("No owner-scoped native supporting workflow fixture selected.");
    QVERIFY(QGuiApplication::platformName() == "windows");
    const auto fixture = QJsonDocument::fromJson(bytes(input)).object();
    const auto root = fixture.value("repository").toString();
    const QDir directory(root);
    const QDir output(qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_OUTPUT"));
    QVERIFY(output.exists());
    const DashboardConnection connection{root, fixture.value("revision").toString(),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"),
        fixture.value("profile").toString(), false, false, true, output.filePath("isolated-runs")};
    QVERIFY(directory.exists());
    QVERIFY(QFile::exists(connection.profile));
    QCOMPARE(gitHead(connection), connection.revision.toLatin1());

    QSettings preferences(output.filePath("support-workflow.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", false);
    preferences.setValue("light", true);
    Dashboard window(connection, preferences);
    window.resize(1350, 925);
    auto *navigation = window.findChild<QListWidget *>("navigation");
    QVERIFY(navigation);
    navigation->setCurrentRow(2);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *editor = window.findChild<QWidget *>("planningWorkspace");
    QVERIFY(editor);
    auto *newRecord = editor->findChild<QPushButton *>("planNew");
    QVERIFY(newRecord);
    QVERIFY(!editor->findChild<QWidget *>("planEditorView"));
    QTRY_VERIFY_WITH_TIMEOUT(newRecord->isEnabled(), 30000);
    newRecord->click();
    auto *save = editor->findChild<QPushButton *>("planSave");
    auto *identifier = editor->findChild<QLineEdit *>("planId");
    auto *kind = editor->findChild<QComboBox *>("planKind");
    auto *title = editor->findChild<QLineEdit *>("planTitle");
    auto *order = editor->findChild<QLineEdit *>("planOrder");
    auto *scope = editor->findChild<QComboBox *>("planScope");
    auto *planStatus = editor->findChild<QLabel *>("planStatus");
    auto *parent = editor->findChild<QComboBox *>("planParent");
    auto *back = editor->findChild<QPushButton *>("planBackToList");
    auto *detail = editor->findChild<QWidget *>("planDetailView");
    QVERIFY(save && newRecord && identifier && kind && title && order && scope && planStatus && parent && back && detail);
    editor->findChild<QPushButton *>("planType-roadmap")->click();
    QVERIFY(!parent->isVisible());
    identifier->setText("ac08-roadmap");
    title->setText("Supporting workflow verification");
    confirmSave(save);
    QTRY_VERIFY_WITH_TIMEOUT(planStatus->text().startsWith("Saved"), 30000);

    back->click();
    newRecord->click();
    identifier->setText("ac08-milestone");
    title->setText("Native supporting activities");
    kind->setCurrentIndex(kind->findData("milestone"));
    parent->setCurrentIndex(parent->findData("ac08-roadmap"));
    QCOMPARE(parent->currentData().toString(), "ac08-roadmap");
    confirmSave(save);
    QTRY_VERIFY_WITH_TIMEOUT(planStatus->text().startsWith("Saved"), 30000);

    back->click();
    newRecord->click();
    QCOMPARE(identifier->text(), QString{});
    identifier->setText("ac08-core-plan");
    title->setText("Inspect criterion-level evidence");
    kind->setCurrentIndex(kind->findData("plan"));
    parent->setCurrentIndex(parent->findData("ac08-milestone"));
    QCOMPARE(parent->currentData().toString(), "ac08-milestone");
    order->setText("5");
    auto *approve = editor->findChild<QPushButton *>("planApprove");
    auto *edit = editor->findChild<QPushButton *>("planEdit");
    auto *conflict = editor->findChild<QPushButton *>("planReviewConflict");
    QVERIFY(approve && edit && conflict);
    QVERIFY(!approve->isVisible());
    const QJsonObject binding{{"scope", "repository"}, {"repository", "cirnet-testing"},
        {"revision", connection.revision}, {"paths", QJsonArray{"desktop"}},
        {"requirements", QJsonArray{QJsonObject{{"id", "r-01"}, {"text", "Expose recorded progress."}}}},
        {"acceptanceCriteria", QJsonArray{QJsonObject{{"id", "a-01"}, {"text", "Inspect the selected criterion."},
                                                       {"requirementIds", QJsonArray{"r-01"}}}}}};
    scope->setCurrentIndex(scope->findData("repository"));
    editor->findChild<QLineEdit *>("planField-repository")->setText("cirnet-testing");
    editor->findChild<QLineEdit *>("planField-revision")->setText(connection.revision);
    editor->findChild<QPlainTextEdit *>("planField-paths")->setPlainText("desktop");
    auto *requirements = editor->findChild<QTableWidget *>("planRequirements");
    requirements->insertRow(0);
    requirements->setItem(0, 0, new QTableWidgetItem("r-01"));
    requirements->setItem(0, 1, new QTableWidgetItem("Expose recorded progress."));
    auto *criteria = editor->findChild<QTableWidget *>("planCriteria");
    criteria->insertRow(0);
    criteria->setItem(0, 0, new QTableWidgetItem("a-01"));
    criteria->setItem(0, 1, new QTableWidgetItem("Inspect the selected criterion."));
    criteria->setItem(0, 2, new QTableWidgetItem("r-01"));
    auto *header = criteria->horizontalHeader();
    QCOMPARE(header->sectionResizeMode(1), QHeaderView::Interactive);
    QVERIFY(!header->stretchLastSection());
    QVERIFY(criteria->horizontalHeaderItem(2)->toolTip().contains("Requirement IDs"));
    QVERIFY(!criteria->isVisible());
    editor->findChild<QToolButton *>("planScopeDisclosure")->click();
    editor->findChild<QToolButton *>("planCriteriaDisclosure")->click();
    auto *scopePane = editor->findChild<QScrollArea *>("planEditorScroll");
    QVERIFY(scopePane);
    scopePane->ensureWidgetVisible(criteria, 0, 0);
    QTRY_VERIFY(header->sectionSize(2) >= header->sectionSizeHint(2));
    const auto originalWidth = header->sectionSize(1);
    const QPoint divider(header->sectionViewportPosition(1) + originalWidth - 1, header->height() / 2);
    QTest::mousePress(header->viewport(), Qt::LeftButton, Qt::NoModifier, divider);
    QTest::mouseMove(header->viewport(), divider + QPoint(36, 0));
    QTest::mouseRelease(header->viewport(), Qt::LeftButton, Qt::NoModifier, divider + QPoint(36, 0));
    QVERIFY(header->sectionSize(1) > originalWidth);
    QVERIFY(screenshot(window, output, "03-planning-columns.png"));
    confirmSave(save);
    QTRY_VERIFY_WITH_TIMEOUT(planStatus->text().startsWith("Saved"), 30000);
    const auto draft = planAction(connection, "Read", {{"id", "ac08-core-plan"}});
    QCOMPARE(draft.value("record").toObject().value("status").toString(), "draft");
    QVERIFY(approve->isEnabled());
    confirmSave(approve);
    QTRY_VERIFY_WITH_TIMEOUT(planStatus->text().startsWith("Saved"), 30000);
    QVERIFY(edit->isVisible());

    QVERIFY(detail->isVisible());
    QVERIFY(!identifier->isVisible());
    back->click();
    auto *tree = editor->findChild<QTreeWidget *>("planGroupedList");
    auto *planRow = planningRow(tree, "ac08-core-plan");
    auto *group = planningRow(tree, "ac08-roadmap");
    QVERIFY(planRow && group && tree->visualItemRect(planRow).isValid());
    group->setExpanded(false);
    QVERIFY(!tree->visualItemRect(planRow).isValid());
    group->setExpanded(true);
    QVERIFY(tree->visualItemRect(planRow).isValid());
    openPlanningRow(tree, planRow);
    QTRY_VERIFY_WITH_TIMEOUT(detail->isVisible(), 30000);
    const auto initial = planAction(connection, "Read", {{"id", "ac08-core-plan"}});
    QCOMPARE(initial.value("record").toObject().value("parentId").toString(), "ac08-milestone");
    QCOMPARE(initial.value("record").toObject().value("status").toString(), "approved");
    edit->click();
    title->setText("Uncommitted title");
    QTimer::singleShot(0, &window, [] {
        if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            message->button(QMessageBox::Cancel)->click();
    });
    editor->findChild<QPushButton *>("planCancel")->click();
    QVERIFY(title->isVisible());
    QCOMPARE(title->text(), "Uncommitted title");
    title->setText("Review recorded supporting evidence");
    order->setText("10");
    auto concurrent = initial.value("record").toObject();
    concurrent.insert("description", "Description from the concurrent edit");
    concurrent.insert("title", "Concurrent title");
    QVERIFY(!planAction(connection, "Save", {{"record", concurrent}, {"basis", initial.value("basis")},
                                            {"confirmOwner", true}}).isEmpty());
    confirmSave(save);
    QTRY_VERIFY_WITH_TIMEOUT(conflict->isVisible(), 30000);
    QCOMPARE(title->text(), "Review recorded supporting evidence");
    QVERIFY(!save->isEnabled());

    bool sawBothVersions = false;
    QTimer reviewPulse;
    connect(&reviewPulse, &QTimer::timeout, &window, [&] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!dialog || dialog->windowTitle() != "Concurrent plan edits") return;
        sawBothVersions = dialog->detailedText().contains("Concurrent title")
            && dialog->detailedText().contains("Review recorded supporting evidence");
        for (auto *button : dialog->buttons()) {
            if (button->text() == "Keep my edits") {
                reviewPulse.stop();
                button->click();
                break;
            }
        }
    });
    reviewPulse.start(50);
    conflict->click();
    QTRY_VERIFY_WITH_TIMEOUT(planStatus->text().startsWith("Draft retained"), 30000);
    QVERIFY(sawBothVersions);
    QCOMPARE(title->text(), "Review recorded supporting evidence");
    QCOMPARE(editor->findChild<QPlainTextEdit *>("planDescription")->toPlainText(),
             "Description from the concurrent edit");
    confirmSave(save);
    QTRY_VERIFY_WITH_TIMEOUT(planStatus->text().startsWith("Saved"), 30000);
    confirmSave(approve);
    QTRY_VERIFY_WITH_TIMEOUT(planStatus->text().startsWith("Saved"), 30000);
    const auto revised = planAction(connection, "Read", {{"id", "ac08-core-plan"}});
    QCOMPARE(revised.value("record").toObject().value("status").toString(), "approved");
    QCOMPARE(revised.value("history").toArray().size(), 4);
    QCOMPARE(revised.value("record").toObject().value("order").toInt(), 10);
    QCOMPARE(revised.value("record").toObject().value("requirements").toArray().size(), 1);
    QCOMPARE(revised.value("record").toObject().value("acceptanceCriteria").toArray().size(), 1);
    QVERIFY(screenshot(window, output, "01-plan-revision.png"));

    const auto ledgerPath = directory.filePath("management/development-plans.json");
    const auto beforePreview = bytes(ledgerPath);
    QVERIFY(!beforePreview.isEmpty());
    back->click();
    editor->findChild<QPushButton *>("planGit")->click();
    auto *git = editor->findChild<QDialog *>("planGitDialog");
    QVERIFY(git && git->isVisible());
    auto *preview = editor->findChild<QPushButton *>("planningPreviewCommit");
    auto *pending = editor->findChild<QListWidget *>("planningPendingRecords");
    auto *previewText = editor->findChild<QPlainTextEdit *>("planningPublicationPreview");
    auto *apply = editor->findChild<QPushButton *>("planningApplyPublication");
    QVERIFY(preview && pending && previewText && apply);
    QTRY_VERIFY_WITH_TIMEOUT(preview->isEnabled(), 30000);
    QCOMPARE(pending->count(), 3);
    for (int row = 0; row < pending->count(); ++row)
        pending->item(row)->setCheckState(pending->item(row)->text() == "ac08-roadmap" ? Qt::Checked : Qt::Unchecked);
    preview->click();
    QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 30000);
    const auto reviewed = planAction(connection, "PreviewPublication", {{"operation", "commit"}, {"recordIds", QJsonArray{"ac08-roadmap"}}});
    QCOMPARE(reviewed.value("destination").toString(), "refs/heads/master");
    QCOMPARE(reviewed.value("recordIds").toArray(), QJsonArray{"ac08-roadmap"});
    const auto fingerprint = reviewed.value("fingerprint").toString();
    QCOMPARE(fingerprint.size(), 64);
    QVERIFY(previewText->toPlainText().contains(fingerprint));
    QVERIFY(previewText->toPlainText().contains("refs/heads/master"));
    QVERIFY(previewText->toPlainText().contains("ac08-roadmap"));
    QVERIFY(!previewText->toPlainText().contains("ac08-milestone"));
    QCOMPARE(gitHead(connection), connection.revision.toLatin1());
    QCOMPARE(bytes(ledgerPath), beforePreview);
    QVERIFY(saveJson(output.filePath("planning-preview.json"), reviewed));
    QVERIFY(screenshot(*git, output, "02-git-preview.png"));
    editor->findChild<QPushButton *>("planGitClose")->click();

    auto secondBinding = binding;
    secondBinding.insert("repository", "ac08-neighbor");
    secondBinding.insert("id", "ac08-other-plan");
    secondBinding.insert("title", "Independent fixture update");
    secondBinding.insert("kind", "plan");
    secondBinding.insert("status", "approved");
    const auto other = planAction(connection, "Save", {{"basis", revised.value("basis")}, {"confirmOwner", true},
                                                           {"record", secondBinding}});
    QVERIFY(!other.isEmpty());

    const auto artifact = bytes(directory.filePath("README.md"));
    QVERIFY(!artifact.isEmpty());
    const auto digest = QString::fromLatin1(QCryptographicHash::hash(artifact, QCryptographicHash::Sha256).toHex());
    const auto evidence = QJsonObject{{"criterionId", "a-01"}, {"observation", "Read the pinned source artifact."},
        {"result", "PASS"}, {"artifact", "README.md"}, {"sha256", digest}};
    const auto older = planAction(connection, "RecordProgress", {{"id", "ac08-other-plan"},
        {"basis", other.value("basis")}, {"entry", QJsonObject{{"id", "archived-update"}, {"status", "blocked"},
            {"repositoryRevision", connection.revision}, {"summary", "Archived neighboring update"},
            {"blockers", QJsonArray{"Fixture approval pending"}}}}});
    QVERIFY(!older.isEmpty());
    const auto current = planAction(connection, "RecordProgress", {{"id", "ac08-core-plan"},
        {"basis", older.value("basis")}, {"entry", QJsonObject{
            {"id", "current-update"}, {"status", "verified"}, {"summary", "Criterion evidence recorded"},
            {"repositoryRevision", connection.revision}, {"checkpointKey", "ac08-checkpoint"},
            {"decisions", QJsonArray{"Reviewed the reported scope"}}, {"changes", QJsonArray{"Reviewed native progress"}},
            {"evidence", QJsonArray{evidence}}}}});
    QVERIFY(!current.isEmpty());
    auto fixtureLedger = QJsonDocument::fromJson(bytes(ledgerPath)).object();
    auto activity = fixtureLedger.value("progress").toArray();
    QCOMPARE(activity.size(), 2);
    auto archiveEvent = activity.first().toObject();
    archiveEvent.insert("recordedAt", "2000-01-01T00:00:00.0000000Z");
    activity.replace(0, archiveEvent);
    const auto utcToday = QDateTime::currentDateTimeUtc().date();
    const QTimeZone projectZone("Asia/Ho_Chi_Minh");
    const auto projectToday = QDateTime::currentDateTimeUtc().toTimeZone(projectZone).date();
    const auto localObservation = QDateTime(projectToday, utcToday == projectToday ? QTime(0, 15) : QTime(7, 15), projectZone);
    const auto utcObservation = localObservation.toUTC();
    auto currentEvent = activity.last().toObject();
    currentEvent.insert("recordedAt", utcObservation.toString("yyyy-MM-dd'T'HH:mm:ss.0000000'Z'"));
    activity.replace(1, currentEvent);
    fixtureLedger.insert("progress", activity);
    QVERIFY(saveJson(ledgerPath, fixtureLedger));
    const auto originalLedger = bytes(ledgerPath);

    navigation->setCurrentRow(4);
    auto *progress = window.findChild<QWidget *>("progressView");
    QVERIFY(progress);
    auto *updates = progress->findChild<QListWidget *>("progressUpdates");
    auto *refreshProgress = progress->findChild<QPushButton *>("progressRefresh");
    QVERIFY(updates && refreshProgress);
    // The fixture edits the ledger externally after background loading has started.
    QTRY_VERIFY_WITH_TIMEOUT(refreshProgress->isEnabled(), 35000);
    refreshProgress->click();
    QTRY_COMPARE_WITH_TIMEOUT(updates->count(), 4, 35000);
    QCOMPARE(updates->item(0)->data(Qt::UserRole + 1).toString(), projectToday.toString(Qt::ISODate));
    QVERIFY(updates->item(1)->text().contains("ac08-core-plan"));
    QVERIFY(updates->item(3)->text().contains("ac08-other-plan"));
    auto *repository = progress->findChild<QComboBox *>("progressRepository");
    auto *plan = progress->findChild<QComboBox *>("progressPlan");
    auto *date = progress->findChild<QComboBox *>("progressPeriod");
    auto *status = progress->findChild<QComboBox *>("progressStatusFilter");
    auto *search = progress->findChild<QLineEdit *>("progressSearch");
    auto *zone = progress->findChild<QComboBox *>("progressTimeZone");
    auto *options = progress->findChild<QPushButton *>("progressFilterOptions");
    auto *progressBack = progress->findChild<QPushButton *>("progressBack");
    auto *tabs = progress->findChild<QTabBar *>("progressDetailTabs");
    auto *total = progress->findChild<QLabel *>("progressTotalCount");
    QVERIFY(repository && plan && date && status && search && zone && options && progressBack && tabs && total);
    QCOMPARE(total->text(), "2");
    QCOMPARE(zone->currentData().toByteArray(), QByteArray("Asia/Ho_Chi_Minh"));
    QVERIFY(!zone->isVisible());
    options->click();
    QVERIFY(zone->isVisible());
    date->setCurrentIndex(date->findData(1));
    QCOMPARE(total->text(), "1");
    QVERIFY(updates->item(1)->text().contains(localObservation.toString("HH:mm")));
    zone->setCurrentIndex(zone->findData(QByteArray("UTC")));
    QCOMPARE(total->text(), "0");
    QCOMPARE(preferences.value("planning/timeZone").toByteArray(), QByteArray("UTC"));
    date->setCurrentIndex(0);
    QCOMPARE(total->text(), "2");
    QCOMPARE(updates->item(0)->data(Qt::UserRole + 1).toString(), utcObservation.date().toString(Qt::ISODate));
    QVERIFY(updates->item(1)->text().contains(utcObservation.toString("HH:mm")));
    zone->setCurrentIndex(zone->findData(QByteArray("Asia/Ho_Chi_Minh")));
    options->click();
    QCOMPARE(bytes(ledgerPath), originalLedger);
    QCOMPARE(updates->horizontalScrollBar()->maximum(), 0);

    updates->setFocus();
    QTest::keyClick(updates, Qt::Key_Down);
    QCOMPARE(updates->currentRow(), 3);
    QTest::keyClick(updates, Qt::Key_Up);
    QCOMPARE(updates->currentRow(), 1);
    const auto clickUpdate = [updates] {
        QTest::mouseClick(updates->viewport(), Qt::LeftButton, Qt::NoModifier,
                          updates->visualItemRect(updates->item(1)).center());
    };
    QVERIFY(repository->findData("ac08-neighbor") > 0);
    repository->setCurrentIndex(repository->findData("ac08-neighbor"));
    QCOMPARE(total->text(), "1");
    clickUpdate();
    QVERIFY(progressBack->isVisible());
    QVERIFY(hasVisibleText(*progress, "Fixture approval pending"));
    progressBack->click();
    QCOMPARE(repository->currentData().toString(), "ac08-neighbor");
    repository->setCurrentIndex(0);
    plan->setCurrentIndex(plan->findData("ac08-core-plan"));
    QCOMPARE(total->text(), "1");
    plan->setCurrentIndex(0);
    status->setCurrentIndex(status->findData("blocked"));
    QCOMPARE(total->text(), "1");
    QVERIFY(updates->item(1)->text().contains("ac08-other-plan"));
    status->setCurrentIndex(0);
    date->setCurrentIndex(date->findData(7));
    QCOMPARE(total->text(), "1");
    search->setText("pinned source artifact");
    QCOMPARE(total->text(), "1");
    QVERIFY(screenshot(window, output, "progress-filtered.png"));
    clickUpdate();
    QVERIFY(progressBack->isVisible());
    for (const auto *section : {"Changes", "Decisions", "Blockers", "Reviewed the reported scope"})
        QVERIFY(hasVisibleText(*progress, section));
    QVERIFY(screenshot(window, output, "progress-overview.png"));

    tabs->setCurrentIndex(1);
    auto *observation = progress->findChild<QToolButton *>("progressEvidenceToggle");
    QVERIFY(observation && observation->isVisible());
    QCOMPARE(observation->text(), "a-01  ·  PASS");
    QVERIFY(!hasVisibleText(*progress, "Read the pinned source artifact"));
    observation->click();
    for (const auto &value : {QString("Read the pinned source artifact"), QString("README.md"), digest,
                             QString("Matches current criterion basis"), QString("Reported by contributor"), connection.revision})
        QVERIFY(hasVisibleText(*progress, value));
    QPushButton *copySha = nullptr;
    for (auto *copy : progress->findChildren<QPushButton *>("progressCopy"))
        if (copy->accessibleName() == "Copy SHA-256") copySha = copy;
    QVERIFY(copySha && copySha->isVisible());
    copySha->click();
    QCOMPARE(QApplication::clipboard()->text(), digest);
    QVERIFY(screenshot(window, output, "progress-evidence.png"));
    tabs->setCurrentIndex(2);
    QVERIFY(hasVisibleText(*progress, currentEvent.value("recordedAt").toString()));
    QVERIFY(hasVisibleText(*progress, connection.revision));
    progressBack->click();
    QCOMPARE(search->text(), "pinned source artifact");
    QCOMPARE(date->currentData().toInt(), 7);
    QCOMPARE(updates->currentRow(), 1);
    QCOMPARE(bytes(ledgerPath), originalLedger);

    // A failed refresh must leave the previous timeline and filters usable.
    auto broken = fixtureLedger;
    broken.insert("schemaVersion", -1);
    QVERIFY(saveJson(ledgerPath, broken));
    refreshProgress->click();
    QVERIFY(!refreshProgress->isEnabled());
    QCOMPARE(total->text(), "1");
    QTRY_VERIFY_WITH_TIMEOUT(refreshProgress->isEnabled(), 35000);
    QVERIFY(hasVisibleText(*progress, "Showing previous updates"));
    QVERIFY(saveJson(ledgerPath, fixtureLedger));
    refreshProgress->click();
    QTRY_VERIFY_WITH_TIMEOUT(refreshProgress->isEnabled(), 35000);
    QVERIFY(!hasVisibleText(*progress, "Showing previous updates"));
    QCOMPARE(total->text(), "1");
    search->setText("no fixture matches this query");
    QCOMPARE(updates->count(), 0);
    QVERIFY(hasVisibleText(*progress, "No matching development updates."));

    navigation->setCurrentRow(5);
    const auto selection = [&window]() -> QComboBox * {
        for (auto *control : window.findChildren<QComboBox *>())
            if (control->isVisible() && control->accessibleName() == "Eligible checkpoint task")
                return control;
        return nullptr;
    };
    const auto claude = fixture.value("checkpointIds").toObject().value("ac08-claude").toString();
    QTRY_VERIFY_WITH_TIMEOUT(selection() && selection()->count() == (claude.isEmpty() ? 2 : 3), 45000);
    const auto expected = fixture.value("checkpointIds").toObject().value("ac08-checkpoint").toString();
    QVERIFY(!expected.isEmpty());
    const auto index = selection()->findData("codex@ac08-checkpoint@" + expected);
    QVERIFY(index >= 0);
    selection()->setCurrentIndex(index);
    QPushButton *verify = nullptr;
    for (auto *button : window.findChildren<QPushButton *>())
        if (button->isVisible() && button->text().startsWith("Verify selected checkpoint"))
            verify = button;
    QVERIFY(verify && verify->isEnabled());
    verify->click();
    QTRY_VERIFY_WITH_TIMEOUT(hasVisibleText(window, expected), 45000);
    QVERIFY(hasVisibleText(window, "Saved fixture progress for AC-08 checkpoint review"));
    QVERIFY(hasVisibleText(window, "Continuation unavailable from this checkpoint"));
    QVERIFY(hasVisibleText(window, "Current implementation authorization has not been confirmed"));
    QVERIFY(screenshot(window, output, "04-checkpoint-inspection.png"));
    if (!claude.isEmpty()) {
        auto family = [&] {
            for (auto *filter : window.findChildren<QComboBox *>("checkpointAgentFamily"))
                if (filter->isVisible()) return filter;
            return static_cast<QComboBox *>(nullptr);
        };
        QVERIFY(family());
        family()->setCurrentIndex(family()->findData("claude-code"));
        QCOMPARE(selection()->count(), 1);
        QCOMPARE(selection()->currentData().toString(), "claude-code@ac08-claude@" + claude);
        QPushButton *inspect = nullptr;
        for (auto *candidate : window.findChildren<QPushButton *>("verifyCheckpointCandidate"))
            if (candidate->isVisible()) inspect = candidate;
        QVERIFY(inspect && inspect->isEnabled());
        inspect->click();
        QTRY_VERIFY_WITH_TIMEOUT(hasVisibleText(window, claude), 45000);
        QVERIFY(hasVisibleText(window, "claude-code"));
        QVERIFY(screenshot(window, output, "04-claude-checkpoint-inspection.png"));
    }

    navigation->setCurrentRow(10);
    auto *archiveTabs = window.findChild<QTabWidget *>("archiveTabs");
    QVERIFY(archiveTabs);
    archiveTabs->setCurrentIndex(3);
    auto *documents = window.findChild<QListWidget *>("documents");
    auto *archiveSearch = window.findChild<QLineEdit *>("filter");
    auto *archiveDetail = window.findChild<QTextBrowser *>("detail");
    auto *openDocument = window.findChild<QPushButton *>("related");
    QVERIFY(documents && archiveSearch && archiveDetail && openDocument);
    QTRY_VERIFY_WITH_TIMEOUT(documents->count() > 0, 45000);
    archiveSearch->setText("dec-008.md");
    QCOMPARE(documents->count(), 1);
    openDocument->click();
    QTRY_VERIFY_WITH_TIMEOUT(archiveDetail->toPlainText().contains("Explicit Context persistence gate"), 45000);
    QVERIFY(screenshot(window, output, "06-historical-document.png"));
}

void DashboardSupportTest::nativePlanningLifecycle()
{
    const auto input = qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_FIXTURE");
    if (input.isEmpty()) QSKIP("No isolated roadmap fixture selected.");
    QVERIFY(QGuiApplication::platformName() == "windows");
    const auto fixture = QJsonDocument::fromJson(bytes(input)).object();
    const QDir output(qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_OUTPUT"));
    QVERIFY(output.exists());
    const DashboardConnection connection{fixture.value("repository").toString(), fixture.value("revision").toString(),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"),
        fixture.value("profile").toString(), false, false, true, output.filePath("isolated-runs")};
    QCOMPARE(gitHead(connection), connection.revision.toLatin1());
    auto basis = planAction(connection, "List").value("basis").toString();
    const QList<QJsonObject> records{
        {{"id", "life-roadmap"}, {"title", "Lifecycle roadmap"}, {"kind", "roadmap"}},
        {{"id", "life-milestone"}, {"title", "Lifecycle milestone"}, {"kind", "milestone"}, {"parentId", "life-roadmap"}},
        {{"id", "life-plan"}, {"title", "Lifecycle plan"}, {"kind", "plan"}, {"parentId", "life-milestone"}},
        {{"id", "life-disposable-a"}, {"title", "Disposable A"}, {"kind", "plan"}},
        {{"id", "life-disposable-b"}, {"title", "Disposable B"}, {"kind", "plan"}}
    };
    for (const auto &record : records) {
        QVERIFY(!basis.isEmpty());
        basis = planAction(connection, "Save", {{"record", record}, {"basis", basis}, {"confirmOwner", true}})
            .value("basis").toString();
    }
    QVERIFY(!basis.isEmpty());

    QSettings preferences(output.filePath("support-lifecycle.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", false);
    preferences.setValue("light", true);
    Dashboard window(connection, preferences);
    window.resize(1250, 840);
    window.findChild<QListWidget *>("navigation")->setCurrentRow(2);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *list = window.findChild<QTreeWidget *>("planGroupedList");
    auto *filter = window.findChild<QComboBox *>("planTypeFilter");
    auto *status = window.findChild<QLabel *>("planStatus");
    auto *approval = window.findChild<QComboBox *>("planApprovalFilter");
    QVERIFY(list && filter && status && approval);
    auto *more = window.findChild<QToolButton *>("planMoreFilters");
    QVERIFY(more && !approval->isVisible());
    more->click();
    QVERIFY(approval->isVisible());
    QCOMPARE(filter->count(), 4);
    const auto find = [&list](const QString &id) { return planningRow(list, id); };
    QTRY_VERIFY_WITH_TIMEOUT(find("life-plan"), 30000);
    const auto invokeAction = [&](const QString &id, const char *action, QMessageBox::StandardButton answer,
                                  const QString &detail = {}) {
        const auto *refresh = list->parentWidget()->findChild<QPushButton *>("planReload");
        if (!refresh || !QTest::qWaitFor([&] { return list->isVisible() && refresh->isEnabled() && find(id); }, 30000))
            return false;
        auto *item = find(id);
        list->scrollToItem(item);
        const auto point = list->visualItemRect(item).center();
        bool acted = false, observed = false;
        QTimer interact;
        connect(&interact, &QTimer::timeout, &window, [&] {
            if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget()); menu && !acted) {
                auto *choice = menu->findChild<QAction *>(action);
                if (!choice) { menu->close(); return; }
                acted = true;
                menu->close();
                choice->trigger();
            }
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "roadmapLifecycleConfirmation") return;
            observed = dialog->text().contains(id) && dialog->detailedText().contains(detail);
            if (answer == QMessageBox::Ok)
                screenshot(*dialog, output, "roadmap-lifecycle-blocked.png");
            if (auto *button = dialog->button(answer)) button->click();
            else dialog->reject();
        });
        interact.start(25);
        list->customContextMenuRequested(point);
        QElapsedTimer wait;
        wait.start();
        while (!observed && wait.elapsed() < 15000) QTest::qWait(25);
        return acted && observed;
    };
    openPlanningRow(list, find("life-plan"));
    auto *edit = window.findChild<QPushButton *>("planEdit");
    QTRY_VERIFY_WITH_TIMEOUT(edit->isVisible() && edit->isEnabled(), 30000);
    edit->click();
    auto *title = window.findChild<QLineEdit *>("planTitle");
    auto *save = window.findChild<QPushButton *>("planSave");
    QVERIFY(title && save && title->isVisible());
    title->setText("Lifecycle plan revised");
    confirmSave(save);
    QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith("Saved"), 30000);
    const auto edited = planAction(connection, "Read", {{"id", "life-plan"}});
    QCOMPARE(edited.value("record").toObject().value("title").toString(), "Lifecycle plan revised");
    QCOMPARE(edited.value("history").toArray().size(), 1);
    auto *root = window.findChild<QPushButton *>("planBackToList");
    QTRY_VERIFY_WITH_TIMEOUT(root && root->isVisible() && root->isEnabled(), 45000);
    root->click();
    QTRY_VERIFY(list->isVisible());
    QVERIFY(invokeAction("life-roadmap", "roadmapDelete", QMessageBox::Ok, "life-milestone"));
    QVERIFY(status->text().contains("block"));
    const auto beforeCancel = planAction(connection, "Read", {{"id", "life-plan"}});
    QVERIFY(invokeAction("life-plan", "roadmapDelete", QMessageBox::Cancel));
    QCOMPARE(status->text(), "Lifecycle change cancelled.");
    const auto afterCancel = planAction(connection, "Read", {{"id", "life-plan"}});
    QCOMPARE(afterCancel.value("lifecycle").toString(), "active");
    QCOMPARE(afterCancel.value("basis"), beforeCancel.value("basis"));
    QVERIFY(invokeAction("life-plan", "roadmapDelete", QMessageBox::Yes));
    QTRY_VERIFY_WITH_TIMEOUT(!find("life-plan"), 15000);
    QVERIFY(invokeAction("life-milestone", "roadmapArchive", QMessageBox::Yes));
    QTRY_VERIFY_WITH_TIMEOUT(!find("life-milestone"), 15000);
    auto *nav = window.findChild<QListWidget *>("navigation");
    auto *activeList = list;
    nav->setCurrentRow(10);
    auto *archive = window.findChild<QTabWidget *>("archiveTabs");
    QVERIFY(archive);
    QCOMPARE(archive->count(), 4);
    list = archive->findChild<QTreeWidget *>("planGroupedList");
    QTRY_VERIFY_WITH_TIMEOUT(!find("life-plan") && find("life-milestone"), 15000);
    QCOMPARE(find("life-milestone")->text(2), "Archived");
    archive->setCurrentIndex(1);
    QTRY_VERIFY(find("life-plan") && !find("life-milestone"));
    QCOMPARE(find("life-plan")->text(2), "Deleted");
    QVERIFY(screenshot(window, output, "roadmap-lifecycle-recovery.png"));
    QVERIFY(invokeAction("life-plan", "roadmapRestore", QMessageBox::Ok, "life-milestone"));
    archive->setCurrentIndex(0);
    QVERIFY(invokeAction("life-milestone", "roadmapRestore", QMessageBox::Yes));
    QTRY_VERIFY_WITH_TIMEOUT(!find("life-milestone"), 15000);
    archive->setCurrentIndex(1);
    QVERIFY(invokeAction("life-plan", "roadmapRestore", QMessageBox::Yes));
    QTRY_VERIFY_WITH_TIMEOUT(!find("life-plan"), 15000);
    nav->setCurrentRow(2);
    list = activeList;
    QTRY_VERIFY(find("life-plan") && find("life-milestone"));
    QCOMPARE(planAction(connection, "Read", {{"id", "life-plan"}}).value("lifecycle").toString(), "active");
    QVERIFY(invokeAction("life-disposable-a", "roadmapDelete", QMessageBox::Yes));
    QTRY_VERIFY_WITH_TIMEOUT(!find("life-disposable-a"), 15000);
    QVERIFY(invokeAction("life-disposable-b", "roadmapDelete", QMessageBox::Yes));
    QTRY_VERIFY_WITH_TIMEOUT(!find("life-disposable-b"), 15000);
    nav->setCurrentRow(10);
    list = archive->findChild<QTreeWidget *>("planGroupedList");
    archive->setCurrentIndex(1);
    QTRY_VERIFY_WITH_TIMEOUT(find("life-disposable-a") && find("life-disposable-b"), 15000);
    find("life-disposable-a")->setSelected(true);
    find("life-disposable-b")->setSelected(true);
    auto *purge = archive->findChild<QPushButton *>("planPermanentDelete");
    QVERIFY(purge && purge->isVisible() && purge->isEnabled());
    const auto confirmPurge = [&](QMessageBox::StandardButton choice) {
        bool reviewed = false;
        QTimer answer;
        connect(&answer, &QTimer::timeout, &window, [&] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "planningPermanentDeleteConfirmation") return;
            reviewed = dialog->detailedText().contains("life-disposable-a") && dialog->detailedText().contains("life-disposable-b");
            if (auto *button = dialog->button(choice)) button->click();
            else dialog->reject();
        });
        answer.start(25);
        purge->click();
        QElapsedTimer deadline;
        deadline.start();
        while (!reviewed && deadline.elapsed() < 15000) QTest::qWait(25);
        return reviewed;
    };
    QVERIFY(confirmPurge(QMessageBox::Cancel));
    QVERIFY(find("life-disposable-a") && find("life-disposable-b"));
    QVERIFY(confirmPurge(QMessageBox::Yes));
    QTRY_VERIFY_WITH_TIMEOUT(!find("life-disposable-a") && !find("life-disposable-b"), 15000);
    const auto remaining = planAction(connection, "List", {{"includeInactive", true}}).value("records").toArray();
    QCOMPARE(remaining.size(), 3);
    QCOMPARE(gitHead(connection), connection.revision.toLatin1());
    window.findChild<QListWidget *>("navigation")->setCurrentRow(11);
    auto *language = window.findChild<QComboBox *>("settingsLanguage");
    QVERIFY(language && language->count() == 2);
    language->setCurrentIndex(1);
    QTRY_COMPARE(archive->tabText(1), QString::fromUtf8("Thùng rác"));
}

void DashboardSupportTest::nativePlanningLayouts()
{
    const auto repository = qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY");
    if (repository.isEmpty()) QSKIP("No native planning catalog selected.");
    QCOMPARE(QGuiApplication::platformName(), QString("windows"));
    const QDir output(qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_OUTPUT"));
    const DashboardConnection connection{repository, qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL")};
    QVERIFY(output.exists());
    bool fontOverride = false;
    const auto interfaceSize = qEnvironmentVariableIntValue("CIRNET_DASHBOARD_PLANNING_FONT_SIZE", &fontOverride);

    for (const bool vietnamese : {false, true}) {
        for (const bool light : {true, false}) {
            const auto tag = (vietnamese ? QString("vi") : QString("en")) + (light ? "-light" : "-dark");
            QSettings preferences(output.filePath("layout-" + tag + ".ini"), QSettings::IniFormat);
            preferences.setValue("autoRefresh", false);
            preferences.setValue("vietnamese", vietnamese);
            preferences.setValue("light", light);
            preferences.setValue("appearance/mode", light ? "light" : "dark");
            preferences.setValue("fontSize", fontOverride ? interfaceSize : 12);
            Dashboard window(connection, preferences);
            window.resize(1080, 720);
            window.findChild<QListWidget *>("navigation")->setCurrentRow(2);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            auto *list = window.findChild<QTreeWidget *>("planGroupedList");
            auto *search = window.findChild<QLineEdit *>("planSearch");
            auto *status = window.findChild<QComboBox *>("planApprovalFilter");
            auto *kind = window.findChild<QComboBox *>("planTypeFilter");
            auto *more = window.findChild<QToolButton *>("planMoreFilters");
            auto *detail = window.findChild<QWidget *>("planDetailView");
            auto *development = window.findChild<QComboBox *>("planStatusFilter");
            QVERIFY(list && search && status && development && kind && detail && more);
            QVERIFY(!status->isVisible());
            more->click();
            QVERIFY(!window.findChild<QWidget *>("planEditorView"));
            QVERIFY(!window.findChild<QDialog *>("planGitDialog"));
            QCOMPARE(status->itemText(0), vietnamese ? QString("Trạng thái kế hoạch") : QString("Planning state"));
            QCOMPARE(development->itemText(0), vietnamese ? QString("Trạng thái phát triển") : QString("Development status"));
            const auto row = [list](const QString &id) { return planningRow(list, id); };
            QTRY_VERIFY_WITH_TIMEOUT(row("nv-005") && list->visualItemRect(row("nv-005")).isValid(), 30000);
            QVERIFY(!detail->isVisible());
            QVERIFY(screenshot(window, output, "list-" + tag + "-compact.png"));
            QVERIFY(search->geometry().isValid());
            auto *roadmap = row("cirnet-development");
            QVERIFY(roadmap && roadmap->data(0, Qt::AccessibleTextRole).toString().contains("cirnet-development"));
            QVERIFY(roadmap->data(0, Qt::AccessibleTextRole).toString().contains(vietnamese ? "1 mốc" : "1 milestone"));
            const auto fitsCombo = [](const QComboBox *combo) {
                QStyleOptionComboBox option;
                option.initFrom(combo);
                option.rect = combo->rect();
                option.currentText = combo->currentText();
                const auto field = combo->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, combo);
                return field.width() >= combo->fontMetrics().horizontalAdvance(option.currentText);
            };
            auto *sort = window.findChild<QComboBox *>("planSort");
            QVERIFY(fitsCombo(status));
            QVERIFY(fitsCombo(sort));
            QVERIFY(fitsCombo(window.findChild<QComboBox *>("planRepositoryFilter")));
            const auto *header = list->header();
            QTRY_VERIFY(header->sectionSize(2) >=
                header->fontMetrics().horizontalAdvance(list->headerItem()->text(2)) + 12);
            const auto verifiedRow = row("development-management-cutover");
            QVERIFY(verifiedRow);
            QVERIFY(list->visualItemRect(verifiedRow).height() >= list->fontMetrics().height() * 2);
            QVERIFY(!verifiedRow->text(2).isEmpty());
            list->setCurrentItem(verifiedRow);
            list->scrollToItem(verifiedRow);
            QCOMPARE(kind->currentIndex(), 0);
            QVERIFY(screenshot(window, output, "interaction-" + tag + ".png"));
            auto *reload = window.findChild<QPushButton *>("planReload");
            reload->click();
            QVERIFY(list->isEnabled());
            QVERIFY(search->isEnabled());
            QTRY_VERIFY_WITH_TIMEOUT(reload->isEnabled(), 30000);
            QCOMPARE(list->horizontalScrollBar()->maximum(), 0);
            status->setCurrentIndex(status->findData("approved"));
            QTRY_VERIFY(row("nv-005") && !row("nv-003"));
            status->setCurrentIndex(0);
            search->setText("NV-005");
            QTRY_VERIFY(row("nv-005") && row("cirnet-development") && !row("nv-004"));
            search->setText("no-such-plan");
            QTRY_VERIFY(!row("nv-005"));
            search->clear();
            QTRY_VERIFY(row("nv-005") && row("nv-004"));
            sort->setCurrentIndex(sort->findData("title"));
            QVERIFY(list->visualItemRect(row("development-management-cutover")).y()
                    < list->visualItemRect(row("nv-004")).y());
            sort->setCurrentIndex(0);
            development->setCurrentIndex(development->findData("verified"));
            kind->setCurrentIndex(1);
            QVERIFY(!status->isVisible() && !development->isVisible());
            QVERIFY(row("cirnet-development") && !row("nv-005"));
            kind->setCurrentIndex(kind->findData("milestone"));
            QVERIFY(!status->isVisible() && !development->isVisible());
            QVERIFY(row("open-context-records") && row("open-context-records")->parent() == row("cirnet-development"));
            kind->setCurrentIndex(0);
            QVERIFY(status->isVisible() && development->isVisible());
            QCOMPARE(development->currentData().toString(), "verified");
            development->setCurrentIndex(0);
            window.resize(1680, 850);
            QTRY_VERIFY(list->width() > 900);
            QTRY_VERIFY(row("nv-005") && list->visualItemRect(row("nv-005")).isValid());
            QVERIFY(screenshot(window, output, "list-" + tag + "-wide.png"));
            auto *backToList = detail->findChild<QPushButton *>("planBackToList");
            QVERIFY(backToList);
            for (const auto &size : {QSize(1080, 720), QSize(1680, 850)}) {
                window.resize(size);
                QCoreApplication::processEvents();
                for (const auto &id : {"cirnet-development", "open-context-records"}) {
                    auto *group = row(id);
                    QVERIFY(group && group->isExpanded());
                    list->scrollToItem(group);
                    const auto bounds = list->visualItemRect(group);
                    const QPoint arrow(bounds.left() - list->indentation() / 2, bounds.center().y());
                    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, arrow);
                    QVERIFY(!group->isExpanded() && !detail->isVisible());
                    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, arrow);
                    QVERIFY(group->isExpanded() && !detail->isVisible());
                }
            }
            for (const auto &id : {"cirnet-development", "open-context-records", "development-management-cutover"}) {
                auto *record = row(id);
                QVERIFY(record);
                list->scrollToItem(record);
                const auto bounds = list->visualItemRect(record);
                const QPoint title(bounds.left() + 55, bounds.center().y());
                QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, title);
                QTRY_VERIFY_WITH_TIMEOUT(detail->isVisible() && backToList->isEnabled(), 30000);
                const auto *recordTitle = detail->findChild<QLabel *>("planRecordTitle");
                QVERIFY(recordTitle && recordTitle->isVisible());
                QCOMPARE(recordTitle->toolTip(), QString::fromLatin1(id));
                QVERIFY(!recordTitle->text().isEmpty());
                auto *recordTabs = detail->findChild<QTabWidget *>("planDetailTabs");
                QVERIFY(recordTabs);
                QCOMPARE(recordTabs->count(), 3);
                const auto recordId = QString::fromLatin1(id);
                QVERIFY(screenshot(window, output, "overview-" + recordId + "-" + tag + ".png"));
                recordTabs->setCurrentIndex(1);
                if (recordId == "open-context-records") {
                    const auto arrowsHidden = [recordTabs] {
                        for (auto *arrow : recordTabs->tabBar()->findChildren<QToolButton *>())
                            if (arrow->isVisible()) return false;
                        return true;
                    };
                    QTRY_VERIFY(arrowsHidden());
                    QVERIFY(screenshot(window, output, "children-" + tag + ".png"));
                }
                if (QString::fromLatin1(id) == "cirnet-development")
                    QVERIFY(recordTabs->tabText(1).startsWith(vietnamese ? "Mốc" : "Milestones"));
                if (QString::fromLatin1(id) == "open-context-records")
                    QVERIFY(recordTabs->tabText(1).startsWith(vietnamese ? "Kế hoạch phát triển" : "Development plans"));
                QVERIFY(row("cirnet-development")->isExpanded() && row("open-context-records")->isExpanded());
                if (QString::fromLatin1(id) != "development-management-cutover") backToList->click();
            }
            QVERIFY(!window.findChild<QWidget *>("planEditorView"));
            QVERIFY(screenshot(window, output, "detail-" + tag + ".png"));
            auto *tabs = detail->findChild<QTabWidget *>("planDetailTabs");
            tabs->setCurrentIndex(2);
            QVERIFY(hasVisibleText(*detail, vietnamese ? "Phiên bản hiện tại" : "Current revision"));
            QVERIFY(!hasVisibleText(*detail, "Verified the active Development Management authority"));
            QVERIFY(screenshot(window, output, "revision-history-" + tag + ".png"));
            tabs->setCurrentIndex(0);
            auto *update = detail->findChild<QPushButton *>("planProgressLink");
            QVERIFY(update && update->isVisible());
            update->click();
            auto *progressPlan = window.findChild<QComboBox *>("progressPlan");
            QVERIFY(progressPlan);
            QTRY_VERIFY_WITH_TIMEOUT(progressPlan->isVisible() && progressPlan->currentData() == "development-management-cutover", 30000);
            auto *timeline = window.findChild<QListWidget *>("progressUpdates");
            QTRY_VERIFY_WITH_TIMEOUT(timeline && timeline->isVisible() && timeline->count() > 0, 30000);
            QVERIFY(screenshot(window, output, "linked-progress-" + tag + ".png"));
            progressPlan->setCurrentIndex(0);
            window.findChild<QListWidget *>("navigation")->setCurrentRow(2);
            QVERIFY(detail->isVisible());

            tabs->setCurrentIndex(0);
            const auto referenceFiles = detail->findChildren<QToolButton *>("planReferenceDetails");
            QSet<QString> paths;
            for (auto *file : referenceFiles) {
                const auto path = file->property("planDisclosureKey").toString();
                QVERIFY(!path.isEmpty() && !paths.contains(path));
                paths.insert(path);
            }
            QVERIFY(!referenceFiles.isEmpty());
            referenceFiles.first()->click();
            QVERIFY(hasVisibleText(*detail, vietnamese ? "Nguồn" : "Source"));
            tabs->setCurrentIndex(1);
            QVERIFY(hasVisibleText(window, "Resolve NV-003"));
            for (auto *label : tabs->currentWidget()->findChildren<QLabel *>("planDetailValue")) {
                if (label->text().contains("Resolve NV-003"))
                    QTRY_VERIFY(label->height() >= label->heightForWidth(label->width()));
            }
            QVERIFY(screenshot(window, output, "criteria-" + tag + ".png"));
            detail->findChild<QPushButton *>("planBackToList")->click();
            window.findChild<QPushButton *>("planNew")->click();
            auto *form = window.findChild<QWidget *>("planEditorView");
            QVERIFY(form && form->isVisible());
            QVERIFY(!window.findChild<QToolButton *>("planAdvancedDisclosure")->isChecked());
            QVERIFY(screenshot(window, output, "editor-" + tag + ".png"));
            window.findChild<QPushButton *>("planCancel")->click();
            QVERIFY(list->isVisible());

            auto *gitOpen = window.findChild<QPushButton *>("planGit");
            gitOpen->click();
            auto *git = window.findChild<QDialog *>("planGitDialog");
            auto *gitRefresh = git->findChild<QPushButton *>("planningSyncRefresh");
            QTRY_VERIFY_WITH_TIMEOUT(git->isVisible() && gitRefresh->isEnabled(), 30000);
            const int compact = git->height();
            QVERIFY(compact < 480);
            QVERIFY(git->findChild<QLabel *>("planningSyncCount")->isVisible());
            auto *details = git->findChild<QToolButton *>("planningGitDetails");
            QVERIFY(details && !details->isChecked());
            details->click();
            QTRY_VERIFY(git->height() > compact);
            details->click();
            QTRY_COMPARE(git->height(), compact);
            QVERIFY(screenshot(*git, output, "git-" + tag + ".png"));
            git->reject();

            window.resize(1080, 720);
            QVERIFY(!window.findChild<QPushButton *>("legacyTaskRecords"));
            window.findChild<QListWidget *>("navigation")->setCurrentRow(10);
            auto *archive = window.findChild<QTabWidget *>("archiveTabs");
            QVERIFY(archive);
            QVERIFY(!archive->findChild<QWidget *>("planEditorView"));
            QVERIFY(!archive->findChild<QDialog *>("planGitDialog"));
            archive->setCurrentIndex(2);
            auto *tasks = window.findChild<QTableView *>("records");
            QTRY_VERIFY_WITH_TIMEOUT(tasks && tasks->isVisible() && tasks->model()->rowCount() > 0, 30000);
            QVERIFY(tasks->editTriggers() == QAbstractItemView::NoEditTriggers);
            QTRY_COMPARE(tasks->horizontalScrollBar()->maximum(), 0);
            QVERIFY(screenshot(window, output, "history-" + tag + ".png"));
            archive->setCurrentIndex(3);
            auto *documents = archive->findChild<QListWidget *>("documents");
            QTRY_VERIFY_WITH_TIMEOUT(documents && documents->isVisible() && documents->count() > 0, 30000);
            archive->setCurrentIndex(2);
            QTRY_VERIFY(tasks->isVisible() && tasks->model()->rowCount() > 0);
            window.findChild<QListWidget *>("navigation")->setCurrentRow(4);
            auto *updates = window.findChild<QListWidget *>("progressUpdates");
            QTRY_VERIFY_WITH_TIMEOUT(updates && updates->isVisible() && updates->count() > 0, 30000);
            QVERIFY(updates->horizontalScrollBar()->maximum() == 0);
            QVERIFY(updates->item(0)->data(Qt::UserRole + 1).isValid());
            QVERIFY(screenshot(window, output, "progress-" + tag + ".png"));
            QVERIFY(window.close());
        }
    }
}


void DashboardSupportTest::nativeProgressTimeline()
{
    const auto repository = qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY");
    if (repository.isEmpty()) QSKIP("No native progress catalog selected.");
    QCOMPARE(QGuiApplication::platformName(), QString("windows"));
    const QDir output(qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_OUTPUT"));
    const DashboardConnection connection{repository, qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL")};
    QVERIFY(output.exists());

    for (const bool vietnamese : {false, true}) {
        for (const bool light : {true, false}) {
            const auto tag = (vietnamese ? QString("vi") : QString("en")) + (light ? "-light" : "-dark");
            QSettings preferences(output.filePath("progress-" + tag + ".ini"), QSettings::IniFormat);
            preferences.setValue("autoRefresh", false);
            preferences.setValue("vietnamese", vietnamese);
            preferences.setValue("appearance/mode", light ? "light" : "dark");
            preferences.setValue("fontSize", 12);
            Dashboard window(connection, preferences);
            window.resize(1080, 720);
            window.findChild<QListWidget *>("navigation")->setCurrentRow(4);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            auto *view = window.findChild<QWidget *>("progressView");
            auto *updates = view->findChild<QListWidget *>("progressUpdates");
            auto *detail = view->findChild<QWidget *>("progressDetails");
            auto *scroll = view->findChild<QScrollArea *>("progressDetailScroll");
            auto *search = view->findChild<QLineEdit *>("progressSearch");
            auto *repo = view->findChild<QComboBox *>("progressRepository");
            auto *back = view->findChild<QPushButton *>("progressBack");
            auto *total = view->findChild<QLabel *>("progressTotalCount");
            auto *verified = view->findChild<QLabel *>("progressVerifiedCount");
            auto *implemented = view->findChild<QLabel *>("progressImplementedCount");
            QVERIFY(updates && detail && scroll && search && repo && back && total && verified && implemented);
            QTRY_VERIFY_WITH_TIMEOUT(updates->isVisible() && updates->count() > 3, 35000);
            const auto readCounts = [updates] {
                int all = 0, passed = 0, built = 0;
                for (int i = 0; i < updates->count(); ++i) {
                    const auto row = updates->item(i)->data(Qt::UserRole).toJsonObject();
                    if (row.isEmpty()) continue;
                    const auto state = row.value("entry").toObject().value("status").toString();
                    ++all;
                    if (state == "verified") ++passed;
                    if (state == "implemented") ++built;
                }
                return QList<int>{all, passed, built};
            };
            QCOMPARE(QList<int>({total->text().toInt(), verified->text().toInt(), implemented->text().toInt()}), readCounts());
            QVERIFY(view->parentWidget()->inherits("QStackedWidget"));
            QVERIFY(!detail->isVisible());
            QCOMPARE(updates->horizontalScrollBar()->maximum(), 0);
            for (const auto *id : {"progressRepository", "progressPlan", "progressPeriod", "progressStatusFilter"}) {
                const auto *combo = view->findChild<QComboBox *>(id);
                QVERIFY(combo);
                QStyleOptionComboBox option;
                option.initFrom(combo);
                option.rect = combo->rect();
                const auto field = combo->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, combo);
                QVERIFY(field.width() >= combo->fontMetrics().horizontalAdvance(combo->currentText()));
            }
            QVERIFY(screenshot(window, output, "timeline-" + tag + "-compact.png"));
            const auto summaries = view->findChildren<QFrame *>("progressSummary");
            auto *status = view->findChild<QLabel *>("progressStatus");
            auto *verdict = view->findChild<QComboBox *>("progressStatusFilter");
            auto *refresh = view->findChild<QPushButton *>("progressRefresh");
            QVERIFY(summaries.size() == 3 && status && verdict && refresh);
            const int height = summaries[0]->height();
            const int searchTop = search->geometry().top();
            const int originalCount = total->text().toInt();
            for (const auto *state : {"in-progress", "blocked"}) {
                verdict->setCurrentIndex(verdict->findData(state));
                search->setText("no-such-progress-issue-78765");
                QCoreApplication::processEvents();
                QCOMPARE(total->text(), "0");
                QCOMPARE(verified->text(), "0");
                QCOMPARE(implemented->text(), "0");
                QCOMPARE(updates->count(), 0);
                for (const auto *card : summaries)
                    QCOMPARE(card->height(), height);
                QCOMPARE(search->geometry().top(), searchTop);
                QVERIFY(status->isVisible());
                QVERIFY(status->text().contains(vietnamese ? "Không có cập nhật" : "No matching development updates"));
                QVERIFY(status->geometry().top() - verdict->geometry().bottom() < 65);
                QVERIFY(updates->isVisible());
                QCOMPARE(updates->verticalScrollBar()->maximum(), 0);
                QCOMPARE(updates->horizontalScrollBar()->maximum(), 0);
            }
            window.resize(1610, 1000);
            QCoreApplication::processEvents();
            QCOMPARE(summaries[0]->height(), height);
            QVERIFY(screenshot(window, output, "empty-" + tag + ".png"));
            refresh->click();
            QTRY_VERIFY_WITH_TIMEOUT(refresh->isEnabled(), 35000);
            QCOMPARE(total->text(), "0");
            QCOMPARE(summaries[0]->height(), height);
            QCOMPARE(updates->count(), 0);
            window.resize(1080, 720);
            verdict->setCurrentIndex(0);
            search->clear();
            QCOMPARE(total->text().toInt(), originalCount);
            auto *options = view->findChild<QPushButton *>("progressFilterOptions");
            auto *zone = view->findChild<QComboBox *>("progressTimeZone");
            QVERIFY(options && zone && !zone->isVisible());
            options->click();
            QVERIFY(zone->isVisible());
            for (const auto *id : {"UTC", "Asia/Ho_Chi_Minh"}) {
                zone->setCurrentIndex(zone->findData(QByteArray(id)));
                const QTimeZone selected(id);
                QString group, previousUtc;
                for (int i = 0; i < updates->count(); ++i) {
                    const auto *item = updates->item(i);
                    const auto row = item->data(Qt::UserRole).toJsonObject();
                    if (row.isEmpty()) {
                        group = item->data(Qt::UserRole + 1).toString();
                        continue;
                    }
                    const auto raw = row.value("recordedAt").toString();
                    const auto local = QDateTime::fromString(raw, Qt::ISODateWithMs).toTimeZone(selected);
                    QCOMPARE(group, local.date().toString(Qt::ISODate));
                    QVERIFY(previousUtc.isEmpty() || previousUtc >= raw);
                    previousUtc = raw;
                }
            }
            options->click();
            search->setText("cirnet");
            QVERIFY(total->text().toInt() > 0);
            repo->setCurrentIndex(repo->findData("cirnetlab/cirnet-testing"));
            QVERIFY(total->text().toInt() > 0);
            // The filter options collapse schedules a layout before pointer input.
            QCoreApplication::processEvents();
            auto *last = updates->item(updates->count() - 1);
            QVERIFY(last && last->data(Qt::UserRole).isValid());
            updates->setCurrentItem(last);
            updates->scrollToItem(last, QAbstractItemView::PositionAtBottom);
            const auto oldScroll = updates->verticalScrollBar()->value();
            QVERIFY(oldScroll > 0);
            const auto record = last->data(Qt::UserRole).toJsonObject();
            QTest::mouseClick(updates->viewport(), Qt::LeftButton, Qt::NoModifier, updates->visualItemRect(last).center());
            QVERIFY(detail->isVisible() && scroll->isVisible() && !updates->isVisible());
            const auto backIcon = [light](QPushButton *control) {
                if (!control || !control->isVisible() || control->icon().isNull()) return false;
                const auto name = light ? ":/cirnet/icons/chevron-left-light.svg" : ":/cirnet/icons/chevron-left-dark.svg";
                const auto size = control->iconSize();
                const auto normal = control->icon().pixmap(size, 1.0).toImage();
                const auto scaled = control->icon().pixmap(size, 2.0).toImage();
                const QIcon expected(name);
                return !normal.isNull() && !scaled.isNull()
                    && normal == expected.pixmap(size, 1.0).toImage()
                    && scaled == expected.pixmap(size, 2.0).toImage();
            };
            QVERIFY(backIcon(back));
            QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
            auto *tabs = view->findChild<QTabBar *>("progressDetailTabs");
            QVERIFY(tabs && tabs->isVisible());
            const auto image = tabs->grab().toImage();
            QCOMPARE(image.pixelColor(image.width() - 12, image.height() / 2).lightness() > 128, light);
            QVERIFY(hasVisibleText(*view, record.value("entry").toObject().value("summary").toString()));
            QVERIFY(screenshot(window, output, "detail-" + tag + "-compact.png"));
            back->click();
            QVERIFY(updates->isVisible() && !detail->isVisible());
            QCOMPARE(updates->currentItem(), last);
            QCOMPARE(updates->verticalScrollBar()->value(), oldScroll);
            QCOMPARE(search->text(), "cirnet");
            QCOMPARE(repo->currentData().toString(), "cirnetlab/cirnet-testing");
            QVERIFY(updates->hasFocus());

            search->clear();
            repo->setCurrentIndex(0);
            window.resize(1680, 850);
            updates->scrollToTop();
            QVERIFY(screenshot(window, output, "timeline-" + tag + "-wide.png"));
            updates->setCurrentRow(1);
            QTest::keyClick(updates, Qt::Key_Return);
            QVERIFY(detail->isVisible());
            QVERIFY(screenshot(window, output, "detail-" + tag + "-wide.png"));
            tabs->setCurrentIndex(1);
            auto *criterion = view->findChild<QToolButton *>("progressEvidenceToggle");
            QVERIFY(criterion && criterion->isVisible());
            criterion->click();
            QVERIFY(criterion->isChecked());
            QTRY_VERIFY(criterion->height() >= criterion->sizeHint().height());
            QCoreApplication::processEvents();
            QVERIFY(screenshot(window, output, "evidence-" + tag + "-wide.png"));

            window.findChild<QListWidget *>("navigation")->setCurrentRow(2);
            auto *tree = window.findChild<QTreeWidget *>("planGroupedList");
            auto findPlan = [tree] { return planningRow(tree, "development-management-cutover"); };
            QTRY_VERIFY_WITH_TIMEOUT(findPlan() && tree->isVisible(), 30000);
            openPlanningRow(tree, findPlan());
            auto *roadmapBack = window.findChild<QPushButton *>("planBackToList");
            QTRY_VERIFY_WITH_TIMEOUT(roadmapBack && roadmapBack->isVisible() && roadmapBack->isEnabled(), 30000);
            QVERIFY(backIcon(roadmapBack));
            QVERIFY(screenshot(window, output, "roadmap-back-" + tag + ".png"));
            QTest::keyClick(roadmapBack, Qt::Key_Space);
            QTRY_VERIFY(findPlan() && tree->isVisible());
            QCOMPARE(tree->currentItem(), findPlan());
            QCOMPARE(window.focusWidget(), tree);
            if (window.isActiveWindow()) QVERIFY(tree->hasFocus());
            QVERIFY(window.close());
        }
    }
}


void DashboardSupportTest::nativeProductReportInspection()
{
    const auto path = qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_REAL_REPORT");
    if (path.isEmpty())
        QSKIP("No existing product report selected for read-only native inspection.");
    QVERIFY(QGuiApplication::platformName() == "windows");
    const auto priorBytes = bytes(path);
    const auto report = QJsonDocument::fromJson(priorBytes).object();
    QVERIFY(!report.isEmpty());
    const auto runId = report.value("runId").toString();
    const auto checkId = report.value("checkId").toString();
    const auto repository = report.value("repository").toString();
    const auto revision = report.value("revision").toString();
    const auto status = report.value("status").toString();
    QVERIFY(!runId.isEmpty() && !checkId.isEmpty() && !repository.isEmpty() && !revision.isEmpty() && !status.isEmpty());
    const QDir output(qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_OUTPUT"));
    QSettings preferences(output.filePath("support-reports.ini"), QSettings::IniFormat);
    QDir storage(QFileInfo(path).absolutePath());
    QVERIFY(storage.cdUp());
    const DashboardConnection source{qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY"),
        qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"), qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"),
        qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"), {}, false, false, false, storage.absolutePath()};
    DashboardActivity library(source, preferences, false, DashboardActivity::Mode::Reports, nullptr);
    library.setRepository(repository, revision);
    library.resize(1130, 760);
    library.show();
    QVERIFY(QTest::qWaitForWindowExposed(&library));

    auto *search = library.findChild<QLineEdit *>("activitySearch");
    auto *table = library.findChild<QTableView *>("activityRuns");
    auto *detail = library.findChild<QPlainTextEdit *>("activityDetail");
    auto *inspect = library.findChild<QPushButton *>("activityInspect");
    QVERIFY(search && table && detail && inspect);
    search->setText(runId);
    library.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(table->model()->rowCount(), 1, 45000);
    QCOMPARE(table->model()->index(0, 0).data().toString(), checkId);
    QCOMPARE(table->model()->index(0, 1).data().toString(), status);
    table->setCurrentIndex(table->model()->index(0, 0));
    QTRY_VERIFY_WITH_TIMEOUT(inspect->isEnabled(), 15000);
    inspect->click();
    QTRY_VERIFY_WITH_TIMEOUT(detail->toPlainText().contains(runId) && detail->toPlainText().contains(revision)
                                 && detail->toPlainText().contains("provenance"), 35000);
    QCOMPARE(bytes(path), priorBytes);
    const auto content = QJsonDocument::fromJson(detail->toPlainText().toUtf8()).object();
    QVERIFY(!content.isEmpty());
    QVERIFY(saveJson(output.filePath("inspected-product-report.json"), content));
    QVERIFY(screenshot(library, output, "05-report-inspection.png"));
}

QTEST_MAIN(DashboardSupportTest)
#include "dashboard_support_test.moc"
