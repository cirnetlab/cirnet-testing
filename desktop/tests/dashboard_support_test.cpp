#include "dashboard.h"
#include "dashboard_activity.h"
#include "dashboard_workflow.h"
#include "dashboard_typography.h"
#include "dashboard_settings.h"
#include "dashboard_pages.h"

#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QTimeZone>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QDateEdit>
#include <QCursor>
#include <QFrame>
#include <QHeaderView>
#include <QScrollArea>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QScrollBar>
#include <QScreen>
#include <QStyleOptionComboBox>
#include <QSplitter>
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
#include <QToolButton>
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
    void nativeArchive();
    void nativePlanningLayouts();
    void nativeProgressTimeline();
    void nativeProductReportInspection();
    void nativeReports();
    void nativeQualityEvidence();
    void nativeUnifiedTabBar();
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
    QCOMPARE(updates->item(1)->data(Qt::UserRole).toJsonObject().value("planId").toString(), "ac08-core-plan");
    QCOMPARE(updates->item(3)->data(Qt::UserRole).toJsonObject().value("planId").toString(), "ac08-other-plan");
    auto *repository = progress->findChild<QComboBox *>("progressRepository");
    auto *plan = progress->findChild<QComboBox *>("progressPlan");
    auto *date = progress->findChild<QComboBox *>("progressPeriod");
    auto *status = progress->findChild<QComboBox *>("progressStatusFilter");
    auto *search = progress->findChild<QLineEdit *>("progressSearch");
    auto *zone = progress->findChild<QComboBox *>("progressTimeZone");
    auto *progressDetail = progress->findChild<QWidget *>("progressDetails");
    QVERIFY(repository && plan && date && status && search && zone && progressDetail);
    const auto total = [updates] {
        int count = 0;
        for (int i = 0; i < updates->count(); ++i)
            if (updates->item(i)->data(Qt::UserRole).isValid()) ++count;
        return count;
    };
    QCOMPARE(total(), 2);
    QCOMPARE(zone->currentData().toByteArray(), QByteArray("Asia/Ho_Chi_Minh"));
    QVERIFY(zone->isVisible());
    date->setCurrentIndex(date->findData(1));
    QCOMPARE(total(), 1);
    QVERIFY(updates->item(1)->text().contains(localObservation.toString("HH:mm")));
    zone->setCurrentIndex(zone->findData(QByteArray("UTC")));
    QCOMPARE(total(), 0);
    QCOMPARE(preferences.value("planning/timeZone").toByteArray(), QByteArray("UTC"));
    date->setCurrentIndex(0);
    QCOMPARE(total(), 2);
    QCOMPARE(updates->item(0)->data(Qt::UserRole + 1).toString(), utcObservation.date().toString(Qt::ISODate));
    QVERIFY(updates->item(1)->text().contains(utcObservation.toString("HH:mm")));
    zone->setCurrentIndex(zone->findData(QByteArray("Asia/Ho_Chi_Minh")));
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
    QVERIFY(repository->findData("cirnetlab/ac08-neighbor") > 0);
    repository->setCurrentIndex(repository->findData("cirnetlab/ac08-neighbor"));
    QCOMPARE(total(), 1);
    clickUpdate();
    QVERIFY(progressDetail->isVisible() && updates->isVisible());
    QVERIFY(hasVisibleText(*progress, "Fixture approval pending"));
    QCOMPARE(repository->currentData().toString(), "cirnetlab/ac08-neighbor");
    repository->setCurrentIndex(0);
    plan->setCurrentIndex(plan->findData("ac08-core-plan"));
    QCOMPARE(total(), 1);
    plan->setCurrentIndex(0);
    status->setCurrentIndex(status->findData("blocked"));
    QCOMPARE(total(), 1);
    QCOMPARE(updates->item(1)->data(Qt::UserRole).toJsonObject().value("planId").toString(), "ac08-other-plan");
    status->setCurrentIndex(0);
    date->setCurrentIndex(date->findData(7));
    QCOMPARE(total(), 1);
    search->setText("pinned source artifact");
    QCOMPARE(total(), 1);
    QVERIFY(screenshot(window, output, "progress-filtered.png"));
    clickUpdate();
    QVERIFY(progressDetail->isVisible() && updates->isVisible());
    for (const auto *section : {"Changes", "Decisions", "Blockers", "Reviewed the reported scope"})
        QVERIFY(hasVisibleText(*progress, section));
    QVERIFY(screenshot(window, output, "progress-overview.png"));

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
    auto *technical = progress->findChild<QToolButton *>("progressTechnical");
    QVERIFY(technical && !technical->isChecked());
    technical->click();
    QVERIFY(hasVisibleText(*progress, currentEvent.value("recordedAt").toString()));
    QVERIFY(hasVisibleText(*progress, connection.revision));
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
    QCOMPARE(total(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(refreshProgress->isEnabled(), 35000);
    QVERIFY(hasVisibleText(*progress, "Showing previous updates"));
    QVERIFY(saveJson(ledgerPath, fixtureLedger));
    refreshProgress->click();
    QTRY_VERIFY_WITH_TIMEOUT(refreshProgress->isEnabled(), 35000);
    QVERIFY(!hasVisibleText(*progress, "Showing previous updates"));
    QCOMPARE(total(), 1);
    search->setText("no fixture matches this query");
    QTRY_COMPARE(updates->count(), 0);
    QVERIFY(hasVisibleText(*progress, "No matching development updates."));

    navigation->setCurrentRow(5);
    auto *workspace = window.findChild<QWidget *>("checkpointWorkspace");
    QVERIFY(workspace);
    auto *selection = workspace->findChild<QListWidget *>("checkpointList");
    auto *family = workspace->findChild<QComboBox *>("checkpointAgentFamily");
    QVERIFY(selection && family);
    const auto claude = fixture.value("checkpointIds").toObject().value("ac08-claude").toString();
    QTRY_COMPARE_WITH_TIMEOUT(selection->count(), claude.isEmpty() ? 2 : 3, 45000);
    const auto expected = fixture.value("checkpointIds").toObject().value("ac08-checkpoint").toString();
    QVERIFY(!expected.isEmpty());
    QListWidgetItem *candidate = nullptr;
    for (int i = 0; i < selection->count(); ++i)
        if (selection->item(i)->data(Qt::UserRole) == "codex@ac08-checkpoint@" + expected) candidate = selection->item(i);
    QVERIFY(candidate);
    selection->setCurrentItem(candidate);
    const auto verify = [workspace] { return workspace->findChild<QPushButton *>("verifyCheckpointCandidate"); };
    QVERIFY(verify() && verify()->isEnabled());
    verify()->click();
    QTRY_VERIFY_WITH_TIMEOUT(hasVisibleText(window, "Saved fixture progress for AC-08 checkpoint review"), 45000);
    QVERIFY(hasVisibleText(window, "Not authorized"));
    auto *checkpointTechnical = workspace->findChild<QToolButton *>("checkpointTechnical");
    QVERIFY(checkpointTechnical && !checkpointTechnical->isChecked());
    checkpointTechnical->click();
    QVERIFY(hasVisibleText(window, expected));
    QVERIFY(screenshot(window, output, "04-checkpoint-inspection.png"));
    if (!claude.isEmpty()) {
        family->setCurrentIndex(family->findData("claude-code"));
        QCOMPARE(selection->count(), 1);
        QCOMPARE(selection->currentItem()->data(Qt::UserRole).toString(), "claude-code@ac08-claude@" + claude);
        QVERIFY(verify() && verify()->isEnabled());
        verify()->click();
        QTRY_VERIFY_WITH_TIMEOUT(hasVisibleText(window, "Not authorized")
                                && !selection->currentItem()->text().contains("Verifying"), 45000);
        checkpointTechnical = workspace->findChild<QToolButton *>("checkpointTechnical");
        QVERIFY(checkpointTechnical);
        checkpointTechnical->click();
        QVERIFY(hasVisibleText(window, claude));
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
    QVERIFY(!window.findChild<QToolButton *>("planMoreFilters"));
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
    QVERIFY(QDateTime::fromString(find("life-milestone")->text(2), "yyyy-MM-dd HH:mm").isValid());
    archive->setCurrentIndex(1);
    QTRY_VERIFY(find("life-plan") && !find("life-milestone"));
    QVERIFY(QDateTime::fromString(find("life-plan")->text(2), "yyyy-MM-dd HH:mm").isValid());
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

void DashboardSupportTest::nativeArchive()
{
    const auto input = qEnvironmentVariable("CIRNET_DASHBOARD_ARCHIVE_FIXTURE");
    if (input.isEmpty()) QSKIP("No disposable Archive fixture selected.");
    QCOMPARE(QGuiApplication::platformName(), "windows");
    const auto fixture = QJsonDocument::fromJson(bytes(input)).object();
    const QDir output(QFileInfo(input).absolutePath());
    QCOMPARE(fixture.value("repository").toString(), output.filePath("repository"));
    const DashboardConnection connection{fixture.value("repository").toString(), fixture.value("revision").toString(),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"),
        {}, false, false, true, output.filePath("isolated-runs")};
    QCOMPARE(gitHead(connection), connection.revision.toLatin1());
    auto basis = planAction(connection, "List").value("basis").toString();
    QVERIFY(!basis.isEmpty());
    const auto save = [&](const QJsonObject &record) {
        basis = planAction(connection, "Save", {{"record", record}, {"basis", basis}, {"confirmOwner", true}}).value("basis").toString();
        return !basis.isEmpty();
    };
    QVERIFY(save({{"id", "archive-root"}, {"title", "Archive parent"}, {"kind", "roadmap"}}));
    QVERIFY(save({{"id", "archive-milestone"}, {"title", "Retained milestone"}, {"kind", "milestone"}, {"parentId", "archive-root"}}));
    QVERIFY(save({{"id", "archive-child"}, {"title", "Retained child"}, {"kind", "plan"}, {"parentId", "archive-milestone"}}));
    QVERIFY(save({{"id", "archive-a"}, {"title", "Disposable A"}, {"kind", "plan"}, {"repository", "cirnetlab/cirnet-testing"}}));
    QVERIFY(save({{"id", "archive-b"}, {"title", "Disposable B"}, {"kind", "plan"}}));
    const auto transition = [&](const QString &id, const QString &operation) {
        basis = planAction(connection, operation, {{"id", id}, {"basis", basis}, {"confirmOwner", true}}).value("basis").toString();
        return !basis.isEmpty();
    };
    QVERIFY(transition("archive-child", "Delete"));
    QVERIFY(transition("archive-milestone", "Archive"));
    QVERIFY(transition("archive-a", "Delete"));
    QVERIFY(transition("archive-b", "Archive"));

    const bool vi = qEnvironmentVariableIsSet("CIRNET_DASHBOARD_ARCHIVE_VI");
    QSettings preferences(output.filePath("archive.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", vi);
    preferences.setValue("light", !vi);
    preferences.setValue("appearance/mode", vi ? "dark" : "light");
    preferences.setValue("fontSize", vi ? 13 : 12);
    Dashboard window(connection, preferences);
    window.resize(1320, 820);
    auto *nav = window.findChild<QListWidget *>("navigation");
    QVERIFY(nav);
    QElapsedTimer catalogTime;
    catalogTime.start();
    nav->setCurrentRow(10);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *tabs = window.findChild<QTabWidget *>("archiveTabs");
    QVERIFY(tabs);
    QCOMPARE(tabs->count(), 4);
    for (int i = 0; i < tabs->count(); ++i) QVERIFY(!tabs->tabIcon(i).isNull());
    QCOMPARE(tabs->tabText(1), vi ? QString::fromUtf8("Thùng rác") : QStringLiteral("Trash"));
    auto *tree = tabs->findChild<QTreeWidget *>("planGroupedList");
    auto *search = tabs->findChild<QLineEdit *>("planSearch");
    auto *repo = tabs->findChild<QComboBox *>("planRepositoryFilter");
    auto *type = tabs->findChild<QComboBox *>("planRecoveryKind");
    auto *sort = tabs->findChild<QComboBox *>("planSort");
    auto *empty = tabs->findChild<QLabel *>("archiveEmpty");
    auto *status = tabs->findChild<QLabel *>("planStatus");
    auto *refresh = window.findChild<QPushButton *>("refresh");
    QVERIFY(tree && search && repo && type && sort && empty && status && refresh);
    const auto row = [tree](const QString &id) { return planningRow(tree, id); };
    QTRY_VERIFY_WITH_TIMEOUT(row("archive-milestone") && row("archive-b"), 30000);
    qInfo() << "Archive catalog ready in" << catalogTime.elapsed() << "ms, DPI" << window.devicePixelRatio();
    QCOMPARE(sort->currentData().toString(), "latest");
    const auto firstId = [&] {
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            if (const auto *item = tree->topLevelItem(i); !item->isHidden()) return item->data(0, Qt::UserRole).toString();
        return QString{};
    };
    QCOMPARE(firstId(), "archive-b");
    sort->setCurrentIndex(sort->findData("oldest"));
    QCOMPARE(firstId(), "archive-milestone");
    type->setCurrentIndex(type->findData("milestone"));
    QVERIFY(row("archive-milestone") && !row("archive-b"));
    type->setCurrentIndex(0);
    QCOMPARE(tree->headerItem()->text(2), vi ? QString::fromUtf8("Ngày lưu trữ") : QStringLiteral("Archived at"));
    QVERIFY(QDateTime::fromString(row("archive-milestone")->text(2), "yyyy-MM-dd HH:mm").isValid());
    const auto checkToolbar = [&] {
        const QList<QWidget *> filters{search, repo, type, sort};
        for (auto *widget : filters) {
            const QRect bounds(widget->mapTo(tabs, QPoint{}), widget->size());
            if (!widget->isVisible() || !tabs->rect().contains(bounds)) return false;
            for (auto *other : filters)
                if (widget != other && bounds.intersects(QRect(other->mapTo(tabs, QPoint{}), other->size()))) return false;
        }
        return search->width() >= 160 && search->width() <= 280;
    };
    QTRY_VERIFY(checkToolbar());
    window.resize(850, 650);
    QTRY_VERIFY(checkToolbar());
    QTRY_COMPARE(type->mapTo(tabs, QPoint{}).y(), sort->mapTo(tabs, QPoint{}).y());
    const auto tabSurface = [&] {
        auto *bar = tabs->tabBar();
        const auto activeTab = bar->tabRect(tabs->currentIndex()).intersected(bar->rect());
        const auto capture = bar->grab().toImage();
        return capture.pixelColor(qRound(activeTab.center().x() * capture.devicePixelRatio()),
                                  qRound((activeTab.top() + 3) * capture.devicePixelRatio()));
    };
    QTRY_COMPARE(tabSurface().lightness() < 128, vi);
    QTRY_VERIFY(tree->columnWidth(0) > tree->columnWidth(2));
    QVERIFY(screenshot(window, output, "archive-narrow.png"));
    window.resize(1320, 820);
    search->setText("no such record");
    QTRY_VERIFY(empty->isVisible());
    QVERIFY(empty->text().contains(vi ? QString::fromUtf8("khớp bộ lọc") : QStringLiteral("match these filters")));
    search->setText("Retained");
    QTRY_VERIFY(row("archive-milestone") && !row("archive-b"));
    tree->setCurrentItem(row("archive-milestone"));
    tabs->setCurrentIndex(1);
    QVERIFY(search->text().isEmpty());
    QVERIFY(row("archive-child") && row("archive-a"));
    const int repository = repo->findData("cirnetlab/cirnet-testing");
    QVERIFY(repository >= 0);
    repo->setCurrentIndex(repository);
    QVERIFY(!row("archive-child") && row("archive-a"));
    repo->setCurrentIndex(0);
    tabs->setCurrentIndex(0);
    QCOMPARE(search->text(), "Retained");
    QCOMPARE(tree->currentItem(), row("archive-milestone"));
    catalogTime.restart();
    refresh->click();
    auto *reload = tabs->findChild<QPushButton *>("planReload");
    QVERIFY(reload);
    QTRY_VERIFY_WITH_TIMEOUT(reload->isEnabled(), 30000);
    QCOMPARE(tree->currentItem(), row("archive-milestone"));
    QCOMPARE(search->text(), "Retained");
    qInfo() << "Archive catalog refreshed in" << catalogTime.elapsed() << "ms";
    auto *detail = tabs->findChild<QTabWidget *>("planDetailTabs");
    QVERIFY(detail);
    catalogTime.restart();
    openPlanningRow(tree, row("archive-milestone"));
    QTRY_VERIFY_WITH_TIMEOUT(detail->isVisible(), 30000);
    qInfo() << "Archive detail loaded in" << catalogTime.elapsed() << "ms";
    detail->setCurrentIndex(1);
    QTRY_VERIFY(hasVisibleText(window, "Retained child"));
    QVERIFY(hasVisibleText(window, vi ? QString::fromUtf8("Trong Thùng rác") : QStringLiteral("In Trash")));
    QVERIFY(!tabs->findChild<QPushButton *>("planEdit")->isVisible());
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    QTRY_VERIFY(detail->isVisible());
    QCOMPARE(detail->currentIndex(), 1);
    QVERIFY(screenshot(window, output, "archive-detail.png"));
    QPushButton *child = nullptr;
    for (auto *link : tabs->findChildren<QPushButton *>("planRelatedRecord"))
        if (link->isVisible() && link->property("recordId") == "archive-child") child = link;
    QVERIFY(child);
    child->click();
    QTRY_VERIFY_WITH_TIMEOUT(detail->tabText(1).contains(vi ? QString::fromUtf8("tiêu chí") : QStringLiteral("criteria")), 30000);
    tabs->findChild<QPushButton *>("planBack")->click();
    QTRY_COMPARE_WITH_TIMEOUT(detail->currentIndex(), 1, 30000);
    QTRY_VERIFY(hasVisibleText(window, "Retained child"));
    QPushButton *parent = nullptr;
    for (auto *crumb : tabs->findChildren<QPushButton *>("planBreadcrumbAncestor"))
        if (crumb->property("recordId") == "archive-root") parent = crumb;
    QVERIFY(parent && parent->isVisible());
    parent->click();
    QCOMPARE(nav->currentRow(), 2);
    nav->setCurrentRow(10);
    tabs->findChild<QPushButton *>("planBackToList")->click();
    search->clear();
    QTRY_VERIFY(row("archive-b"));

    for (int tab : {2, 3}) {
        tabs->setCurrentIndex(tab);
        auto *reader = tabs->findChild<QTextBrowser *>("detail");
        auto *open = tabs->findChild<QPushButton *>("related");
        QVERIFY(reader && reader->isReadOnly() && open);
        QTRY_VERIFY_WITH_TIMEOUT(open->isVisible(), 30000);
        open->click();
        const auto pin = vi ? QString::fromUtf8("Revision đã ghim") : QStringLiteral("Pinned revision");
        QTRY_VERIFY_WITH_TIMEOUT(hasVisibleText(window, pin), 30000);
        QVERIFY(!reader->toPlainText().isEmpty());
    }
    tabs->setCurrentIndex(0);
    if (vi) {
        QCOMPARE(gitHead(connection), connection.revision.toLatin1());
        return;
    }
    const auto inspectDialog = [&](const char *dialogName, QMessageBox::StandardButton answer,
                                   const QStringList &expected, const std::function<void()> &start,
                                   const std::function<bool()> &beforeConfirm = {}) {
        bool handled = false, matched = false;
        QTimer timer;
        connect(&timer, &QTimer::timeout, &window, [&] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != dialogName) return;
            timer.stop();
            const auto text = dialog->text() + dialog->informativeText() + dialog->detailedText();
            matched = std::all_of(expected.begin(), expected.end(), [&](const auto &part) { return text.contains(part); });
            matched &= dialog->defaultButton() != dialog->button(QMessageBox::Yes) || answer == QMessageBox::Ok;
            if (beforeConfirm) matched &= beforeConfirm();
            handled = true;
            if (auto *choice = dialog->button(answer)) choice->click();
            else dialog->reject();
        });
        timer.start(20);
        start();
        return QTest::qWaitFor([&] { return handled; }, 30000) && matched;
    };
    const auto contextAction = [&](const QString &id, const char *name) {
        if (auto *item = row(id)) {
            tree->scrollToItem(item);
            QTimer::singleShot(0, &window, [name] {
                if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                    auto *action = menu->findChild<QAction *>(name);
                    menu->close();
                    if (action && !action->icon().isNull() && !menu->findChild<QAction *>("roadmapEdit")) action->trigger();
                }
            });
            tree->customContextMenuRequested(tree->visualItemRect(item).center());
        }
    };
    tabs->setCurrentIndex(1);
    QVERIFY(inspectDialog("roadmapLifecycleConfirmation", QMessageBox::Ok, {"archive-child", "archive-milestone"},
                         [&] { contextAction("archive-child", "roadmapRestore"); }));
    QVERIFY(row("archive-child"));
    tabs->setCurrentIndex(0);
    QTRY_VERIFY(row("archive-b") && row("archive-milestone"));
    QVERIFY(inspectDialog("planningPermanentDeleteConfirmation", QMessageBox::Ok, {"archive-milestone", "archive-child"},
                         [&] { contextAction("archive-milestone", "roadmapPermanentDelete"); }));
    QVERIFY(inspectDialog("roadmapLifecycleConfirmation", QMessageBox::Yes, {"archive-milestone", QString::fromUtf8("→")},
                         [&] { contextAction("archive-milestone", "roadmapRestore"); }));
    QTRY_VERIFY_WITH_TIMEOUT(!row("archive-milestone") && reload->isEnabled(), 30000);
    QVERIFY(inspectDialog("roadmapLifecycleConfirmation", QMessageBox::Yes, {"archive-b", QString::fromUtf8("→")},
                         [&] { contextAction("archive-b", "roadmapDelete"); }));
    QTRY_VERIFY_WITH_TIMEOUT(!row("archive-b") && reload->isEnabled(), 30000);
    QTRY_VERIFY(empty->isVisible());
    tabs->setCurrentIndex(1);
    QVERIFY(inspectDialog("roadmapLifecycleConfirmation", QMessageBox::Yes, {"archive-child"},
                         [&] { contextAction("archive-child", "roadmapRestore"); }));
    QTRY_VERIFY_WITH_TIMEOUT(!row("archive-child") && reload->isEnabled(), 30000);
    const auto selectBatch = [&] {
        for (const auto &id : {"archive-a", "archive-b"}) {
            if (!row(id)) return false;
            row(id)->setSelected(true);
        }
        return true;
    };
    QVERIFY(selectBatch());
    auto *purge = tabs->findChild<QPushButton *>("planPermanentDelete");
    QVERIFY(purge && purge->isEnabled() && purge->isVisible());
    const QStringList batch{"archive-a", "archive-b", QString::fromUtf8("→")};
    QVERIFY(inspectDialog("planningPermanentDeleteConfirmation", QMessageBox::Cancel, batch, [&] { purge->click(); }));
    QVERIFY(row("archive-a") && row("archive-b"));
    QVERIFY(inspectDialog("planningPermanentDeleteConfirmation", QMessageBox::Yes, batch, [&] { purge->click(); }, [&] {
        basis = planAction(connection, "List").value("basis").toString();
        return save({{"id", "archive-concurrent"}, {"title", "Concurrent fixture record"}, {"kind", "plan"}});
    }));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().contains("basis changed", Qt::CaseInsensitive) && reload->isEnabled(), 30000);
    QVERIFY(row("archive-a") && row("archive-b"));
    refresh->click();
    QTRY_VERIFY_WITH_TIMEOUT(reload->isEnabled(), 30000);
    QCOMPARE(tree->selectedItems().size(), 2);
    QVERIFY(inspectDialog("planningPermanentDeleteConfirmation", QMessageBox::Yes, batch, [&] { purge->click(); }));
    QTRY_VERIFY_WITH_TIMEOUT(!row("archive-a") && !row("archive-b") && reload->isEnabled(), 30000);
    const auto catalog = planAction(connection, "List", {{"includeInactive", true}}).value("records").toArray();
    QCOMPARE(catalog.size(), 4);
    for (const auto &entry : catalog) QCOMPARE(entry.toObject().value("lifecycle").toString(), "active");
    const auto ledger = QDir(connection.repository).filePath("management/development-plans.json");
    const auto savedLedger = bytes(ledger);
    QVERIFY(!savedLedger.isEmpty() && saveJson(ledger, {{"schemaVersion", 0}}));
    refresh->click();
    const auto unavailable = vi ? QString::fromUtf8("Không thể tải hồ sơ lưu trữ") : QStringLiteral("Could not load archive records");
    QTRY_VERIFY_WITH_TIMEOUT(empty->isVisible() && empty->text().contains(unavailable), 30000);
    const auto restoreFixture = [&] {
        QFile file(ledger);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
            file.write(savedLedger) == savedLedger.size() && file.flush();
    };
    QTRY_VERIFY_WITH_TIMEOUT(restoreFixture(), 5000);
    refresh->click();
    const auto emptyTrash = vi ? QString::fromUtf8("Thùng rác trống") : QStringLiteral("Trash is empty");
    QTRY_VERIFY_WITH_TIMEOUT(empty->isVisible() && empty->text().contains(emptyTrash), 30000);
    QCOMPARE(gitHead(connection), connection.revision.toLatin1());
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
            auto *detail = window.findChild<QWidget *>("planDetailView");
            auto *development = window.findChild<QComboBox *>("planStatusFilter");
            QVERIFY(list && search && status && development && kind && detail);
            QVERIFY(!window.findChild<QToolButton *>("planMoreFilters"));
            QVERIFY(status->isVisible() && development->isVisible());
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
            const auto resizeProgress = [&window](int width, int height) {
                window.resize(QSize(width, height).boundedTo(window.screen()->availableGeometry().size() - QSize(48, 56)));
            };
            resizeProgress(1080, 720);
            window.findChild<QListWidget *>("navigation")->setCurrentRow(4);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            auto *view = window.findChild<QWidget *>("progressView");
            auto *updates = view->findChild<QListWidget *>("progressUpdates");
            auto *detail = view->findChild<QWidget *>("progressDetails");
            auto *scroll = view->findChild<QScrollArea *>("progressDetailScroll");
            auto *search = view->findChild<QLineEdit *>("progressSearch");
            auto *repo = view->findChild<QComboBox *>("progressRepository");
            auto *status = view->findChild<QLabel *>("progressStatus");
            auto *zone = view->findChild<QComboBox *>("progressTimeZone");
            QVERIFY(updates && detail && scroll && search && repo && status && zone);
            QTRY_VERIFY_WITH_TIMEOUT(updates->isVisible() && updates->count() > 3, 35000);
            QVERIFY(detail->isVisible() && scroll->isVisible());
            QCOMPARE(updates->horizontalScrollBar()->maximum(), 0);
            QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
            QVERIFY(screenshot(window, output, "timeline-" + tag + "-compact.png"));

            search->setText("no-such-progress-issue-78765");
            QTRY_COMPARE(updates->count(), 0);
            QVERIFY(status->text().contains(vietnamese ? "Không có cập nhật" : "No matching development updates"));
            QVERIFY(screenshot(window, output, "empty-" + tag + ".png"));
            search->clear();
            QTRY_VERIFY(updates->count() > 3);

            QVERIFY(zone->isVisible());
            QVERIFY(view->findChild<QComboBox *>("progressPlan")->isVisible());
            QVERIFY(view->findChild<QComboBox *>("progressStatusFilter")->isVisible());
            QVERIFY(!view->findChild<QMenu *>("progressFilterMenu"));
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
            repo->setCurrentIndex(repo->findData("cirnetlab/cirnet-testing"));
            QVERIFY(updates->count() > 0);
            auto *last = updates->item(updates->count() - 1);
            updates->scrollToItem(last, QAbstractItemView::PositionAtBottom);
            const auto oldScroll = updates->verticalScrollBar()->value();
            const auto record = last->data(Qt::UserRole).toJsonObject();
            QVERIFY(!record.isEmpty());
            QTest::mouseClick(updates->viewport(), Qt::LeftButton, Qt::NoModifier, updates->visualItemRect(last).center());
            QCOMPARE(updates->currentItem(), last);
            QCOMPARE(updates->verticalScrollBar()->value(), oldScroll);
            QVERIFY(hasVisibleText(*view, record.value("entry").toObject().value("summary").toString()));

            resizeProgress(1680, 850);
            for (int i = 0; i < updates->count(); ++i) {
                auto *item = updates->item(i);
                if (!item->data(Qt::UserRole).toJsonObject().value("evidence").toArray().isEmpty()) {
                    updates->setCurrentItem(item);
                    break;
                }
            }
            auto *criterion = view->findChild<QToolButton *>("progressEvidenceToggle");
            QVERIFY(criterion && criterion->isVisible());
            auto *content = view->findChild<QWidget *>("progressEvidenceContent");
            QVERIFY(content && !content->isVisible());
            QVERIFY(!content->isAncestorOf(criterion));
            criterion->click();
            QVERIFY(criterion->isChecked() && content->isVisible());
            criterion->click();
            QVERIFY(!content->isVisible());
            criterion->click();
            const auto fieldsFit = [scroll] {
                for (const auto *label : scroll->widget()->findChildren<QLabel *>("progressFieldLabel"))
                    if (label->isVisible() && label->height() < label->fontMetrics().height()) return false;
                return true;
            };
            QTRY_VERIFY(fieldsFit());
            QVERIFY(screenshot(window, output, "progress-adaptive-" + tag + "-wide.png"));

            scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum() / 2);
            const int detailPosition = scroll->verticalScrollBar()->value();
            QVERIFY(detailPosition > 0);
            auto *modes = window.findChild<QTabBar *>("progressModeTabs");
            QVERIFY(modes);
            modes->setCurrentIndex(1);
            modes->setCurrentIndex(0);
            auto *restored = view->findChild<QToolButton *>("progressEvidenceToggle");
            QVERIFY(restored && restored->isChecked());
            QTRY_COMPARE(scroll->verticalScrollBar()->value(), detailPosition);
            QJsonObject target;
            for (int i = updates->count() - 1; i >= 0 && target.isEmpty(); --i)
                target = updates->item(i)->data(Qt::UserRole).toJsonObject();
            const auto progressId = target.value("entry").toObject().value("id").toString();
            QVERIFY(!progressId.isEmpty());
            focusProgressPlan(view, target.value("planId").toString(), progressId);
            QCOMPARE(updates->currentItem()->data(Qt::UserRole).toJsonObject().value("entry").toObject().value("id").toString(),
                progressId);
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

void DashboardSupportTest::nativeReports()
{
    const QDir output(qEnvironmentVariable("CIRNET_DASHBOARD_REPORTS_FIXTURE"));
    if (!qEnvironmentVariableIsSet("CIRNET_DASHBOARD_REPORTS_FIXTURE"))
        QSKIP("No isolated Reports & Evidence fixture selected.");
    QCOMPARE(QGuiApplication::platformName(), "windows");
    const auto repository = QDir::toNativeSeparators(qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY"));
    const auto revision = qEnvironmentVariable("CIRNET_DASHBOARD_REVISION");
    QVERIFY(QDir(repository).exists() && revision.size() == 40);
    const QString candidate(32, 'a'), baseline(32, 'b'), incompatible(32, 'c'), interrupted(32, 'd'), secondBaseline(32, 'e');
    const QString storage = output.filePath("runs");
    const auto makeRun = [&](const QString &id, const QString &check, const QString &stamp, const QJsonObject &measurement,
                             bool complete = true) {
        const QString folder = storage + '/' + id;
        if (!QDir().mkpath(folder)) return false;
        return saveJson(folder + (complete ? "/report.json" : "/status.json"),
            {{"schemaVersion", 1}, {"runId", id}, {"repository", repository}, {"revision", revision},
             {"kind", measurement.isEmpty() ? "test" : "software-benchmark"}, {"checkId", check},
             {"status", complete ? "PASS" : "NOT_RUN"}, {"state", complete ? "Finished" : "Running"},
             {"startedAt", stamp}, {"completedAt", stamp}, {"durationMs", 37},
             {"reportPath", folder + "/report.json"}, {"logPath", folder + "/events.jsonl"},
             {"reason", "=1+1"}, {"ownerPid", 0}, {"ownerIdentity", "fixture"},
             {"provenance", QJsonObject{{"sourceMode", "fixture"}, {"profile", QJsonObject{{"sha256", QString(64, 'e')}}}}},
             {"benchmark", measurement}});
    };
    const auto measure = [](const QString &key, int median) {
        return QJsonObject{{"measurementStatus", "MEASURED"}, {"compatibilityKey", key}, {"medianMs", median},
                           {"p90Ms", median + 1}, {"p95Ms", median + 2}, {"varianceMs2", 2.5},
                           {"throughput", 90}, {"throughputUnit", key == "compatible" && median == 9 ? "bytes/s" : "workload runs/s"},
                           {"sampleCount", 3}, {"samplesMs", QJsonArray{median - 1, median, median + 2}}};
    };
    QVERIFY(makeRun(candidate, "fixture-benchmark", "2025-04-01T23:59:59.9999999Z", measure("compatible", 11)));
    QVERIFY(makeRun(baseline, "fixture-benchmark", "2025-01-02T00:00:00Z", measure("compatible", 10)));
    QVERIFY(makeRun(secondBaseline, "fixture-benchmark", "2025-01-01T00:00:00Z", measure("compatible", 9)));
    QVERIFY(makeRun(incompatible, "fixture-benchmark", "2025-01-03T00:00:00Z", measure("different", 8)));
    QVERIFY(makeRun(interrupted, "interrupted", "2025-04-02T00:00:00Z", {}, false));
    for (int i = 1; i <= 40; ++i)
        QVERIFY(makeRun(QStringLiteral("%1").arg(i, 32, 16, QChar('0')), QStringLiteral("fixture-test-%1").arg(i, 2, 10, QChar('0')),
            "2025-03-01T00:00:00Z", {}));
    const auto sourcePath = storage + '/' + candidate + "/report.json";
    const auto sourceBytes = bytes(sourcePath);
    const bool vi = qEnvironmentVariableIsSet("CIRNET_DASHBOARD_REPORTS_VI");
    QSettings preferences(output.filePath("reports.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", vi);
    preferences.setValue("appearance/mode", vi ? "dark" : "light");
    preferences.setValue("fontSize", vi ? 13 : 12);
    const DashboardConnection source{repository, revision, qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"),
        qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"), {}, false, false, false, storage};
    Dashboard window(source, preferences);
    auto *nav = window.findChild<QListWidget *>("navigation");
    QVERIFY(nav);
    window.resize(1230, 700);
    nav->setCurrentRow(8);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *tabs = window.findChild<QTabWidget *>("reportTabs");
    QVERIFY(tabs && tabs->count() == 3);
    QCOMPARE(tabs->tabText(0), vi ? QString::fromUtf8("Báo cáo lượt chạy") : QStringLiteral("Run reports"));
    for (int i = 0; i < tabs->count(); ++i) QVERIFY(!tabs->tabIcon(i).isNull());
    auto *reports = tabs->widget(0);
    auto *table = reports->findChild<QTableView *>("activityRuns");
    auto *search = reports->findChild<QLineEdit *>("activitySearch");
    auto *inspect = reports->findChild<QPushButton *>("activityInspect");
    auto *pagination = reports->findChild<QLabel *>("activityPageCount");
    auto *selection = reports->findChild<QLabel *>("activitySelectionCount");
    QVERIFY(table && search && inspect && pagination && selection);
    QVERIFY(!selection->isVisible());
    auto *model = table->model();
    const auto runIdAt = [model](int row) { return model->index(row, 0).data(Qt::UserRole).toJsonObject().value("runId").toString(); };
    QElapsedTimer elapsed;
    elapsed.start();
    QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 40, 45000);
    QVERIFY(table->isColumnHidden(2) && table->isColumnHidden(6));
    auto *columns = reports->findChild<QPushButton *>("activityColumns");
    QVERIFY(columns);
    bool sawColumns = false;
    bool removedColumnOffered = false;
    QTimer::singleShot(0, &window, [&] {
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            sawColumns = true;
            for (auto *action : menu->actions()) {
                if (action->isCheckable() && (action->text() == model->headerData(2, Qt::Horizontal).toString()
                    || action->text() == model->headerData(6, Qt::Horizontal).toString()))
                    removedColumnOffered = true;
            }
            menu->close();
        }
    });
    columns->click();
    QVERIFY(sawColumns && !removedColumnOffered);
    qInfo() << "Initial 44-report page rendered in" << elapsed.elapsed() << "ms, DPR" << window.devicePixelRatio();
    QCOMPARE(runIdAt(0), candidate);
    QCOMPARE(model->index(0, 6).data().toString(), candidate.left(12));
    QCOMPARE(model->index(0, 6).data(Qt::ToolTipRole).toString(), candidate);
    QCOMPARE(model->index(0, 3).data().toString(), "2025-04-01 23:59");
    QCOMPARE(pagination->text(), "1 / 2");
    auto *next = reports->findChild<QPushButton *>("activityNextPage");
    auto *previous = reports->findChild<QPushButton *>("activityPreviousPage");
    QVERIFY(next && previous && next->isEnabled());
    table->selectRow(0);
    next->click();
    QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 4, 45000);
    QVERIFY(runIdAt(2) == baseline || runIdAt(3) == baseline);
    QCOMPARE(pagination->text(), "2 / 2");
    previous->click();
    QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 40, 45000);
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    window.resize(850, 575);
    QTRY_VERIFY(search->width() >= 180 && search->width() <= 280);
    auto *period = reports->findChild<QComboBox *>("activityPeriod");
    auto *repositoryFilter = reports->findChild<QComboBox *>("activityRepositoryFilter");
    auto *verdict = reports->findChild<QComboBox *>("activityVerdict");
    auto *kind = reports->findChild<QComboBox *>("activityKind");
    QVERIFY(period && repositoryFilter && verdict && kind);
    QVERIFY(repositoryFilter->currentText().contains(QDir(repository).dirName()));
    const auto bounds = [reports](QWidget *widget) { return QRect(widget->mapTo(reports, QPoint{}), widget->size()); };
    QTRY_VERIFY(!bounds(search).intersects(bounds(repositoryFilter)) && !bounds(verdict).intersects(bounds(period)));
    QTRY_VERIFY(!bounds(kind).intersects(bounds(verdict)) && !bounds(kind).intersects(bounds(period)));
    auto *refresh = reports->findChild<QPushButton *>("activityRefresh");
    QVERIFY(refresh);
    QTRY_VERIFY(qAbs(bounds(search).center().y() - bounds(refresh).center().y()) <= 2);
    auto *filters = reports->findChild<QPushButton *>("activitySavedFilters");
    QVERIFY(filters && !reports->findChild<QLineEdit *>("activityWorkloadId"));
    QCOMPARE(bounds(filters).center().y(), bounds(refresh).center().y());
    QVERIFY(screenshot(window, output, "reports-narrow.png"));
    const auto setExactWorkload = [&](const QString &id) {
        bool edited = false;
        QTimer::singleShot(0, &window, [&] {
            if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                if (auto *field = menu->findChild<QLineEdit *>("activityWorkloadId")) {
                    field->setText(id);
                    edited = true;
                }
                menu->close();
            }
        });
        filters->click();
        return edited;
    };
    QVERIFY(setExactWorkload("fixture-benchmark"));
    QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 4, 45000);
    QVERIFY(filters->accessibleName().contains("1"));
    QVERIFY(!pagination->isVisible() && !selection->isVisible());
    QVERIFY(setExactWorkload({}));
    QVERIFY(!filters->accessibleName().contains("1"));
    QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 40, 45000);

    table->horizontalHeader()->setSortIndicator(0, Qt::DescendingOrder);
    QTRY_COMPARE_WITH_TIMEOUT(model->index(0, 0).data().toString(), "fixture-test-40", 45000);
    table->horizontalHeader()->setSortIndicator(3, Qt::DescendingOrder);
    QTRY_COMPARE_WITH_TIMEOUT(runIdAt(0), candidate, 45000);
    table->selectRow(0);
    QTRY_VERIFY(inspect->isEnabled());
    inspect->click();
    auto *viewer = reports->findChild<QTabWidget *>("activityReportSections");
    auto *raw = reports->findChild<QPlainTextEdit *>("activityDetail");
    QVERIFY(viewer && viewer->isVisible() && viewer->count() == 5);
    QTRY_VERIFY_WITH_TIMEOUT(raw && raw->toPlainText().contains("provenance") && raw->toPlainText().contains(candidate), 45000);
    viewer->setCurrentIndex(1);
    auto *find = viewer->findChild<QPushButton *>("activityFindBaselines");
    auto *choices = viewer->findChild<QComboBox *>("activityBaseline");
    auto *compare = viewer->findChild<QPushButton *>("activityCompare");
    QVERIFY(find && choices && compare);
    QVERIFY(find->isEnabled());
    elapsed.restart();
    find->click();
    QTRY_COMPARE_WITH_TIMEOUT(choices->count(), 2, 45000);
    QVERIFY(choices->findData(incompatible) < 0);
    choices->setCurrentIndex(choices->findData(baseline));
    qInfo() << "Off-page baseline discovery in" << elapsed.elapsed() << "ms";
    compare->click();
    auto *results = viewer->widget(1)->findChild<QTextBrowser *>();
    QTRY_VERIFY_WITH_TIMEOUT(results && results->toPlainText().contains(baseline)
        && results->toPlainText().contains("11, 13"), 45000);
    QVERIFY(!results->toPlainText().contains(incompatible));
    QVERIFY(results->toPlainText().contains("ms²") && results->toPlainText().contains("p90"));
    QVERIFY(results->toPlainText().contains(vi ? QString::fromUtf8("Phương sai") : QStringLiteral("Variance")));
    const auto throughputLabel = vi ? QString::fromUtf8("Thông lượng") : QStringLiteral("Throughput");
    QCOMPARE(results->toPlainText().count(throughputLabel), 2);
    QVERIFY(!results->toPlainText().contains("p99"));
    QVERIFY(screenshot(window, output, "report-comparison.png"));
    choices->setCurrentIndex(choices->findData(secondBaseline));
    QVERIFY(!results->toPlainText().contains(baseline));
    compare->click();
    QTRY_VERIFY_WITH_TIMEOUT(results->toPlainText().contains(secondBaseline), 45000);
    QCOMPARE(results->toPlainText().count(throughputLabel), 1);
    QVERIFY(!results->toPlainText().contains("bytes/s"));
    reports->findChild<QPushButton *>("activityBackToReports")->click();
    QCOMPARE(table->selectionModel()->selectedRows().size(), 1);
    QCOMPARE(pagination->text(), "1 / 2");

    qInfo() << "Report viewer and navigation checked";
    tabs->setCurrentIndex(1);
    auto *quality = qobject_cast<QScrollArea *>(tabs->widget(1));
    QVERIFY(quality);
    QTRY_VERIFY_WITH_TIMEOUT(quality->widget() && hasVisibleText(*quality,
        vi ? QString::fromUtf8("Chưa cấu hình") : QStringLiteral("Not configured")), 45000);
    QVERIFY(!quality->findChild<QComboBox *>("qualityEvidenceSourceSelector"));
    QTRY_VERIFY_WITH_TIMEOUT(quality->findChild<QPushButton *>("qualityProgressUpdates"), 15000);
    QVERIFY(!quality->findChild<QToolButton *>("qualityEvidenceSourceToggle"));
    const auto *sourceInfo = quality->findChild<QLabel *>("qualityEvidenceSource");
    const auto *observed = quality->findChild<QLabel *>("qualityEvidenceStatus");
    QVERIFY(sourceInfo && sourceInfo->isVisible() && sourceInfo->text().contains(revision));
    QVERIFY(sourceInfo->textInteractionFlags().testFlag(Qt::TextSelectableByMouse));
    QVERIFY(observed && observed->isVisible() && !observed->text().isEmpty());
    QVERIFY(screenshot(window, output, "quality-evidence-source.png"));

    const auto brokenRun = storage + '/' + QString(32, 'f');
    QVERIFY(QDir().mkpath(brokenRun));
    QFile unreadable(brokenRun + "/report.json");
    QVERIFY(unreadable.open(QIODevice::WriteOnly));
    QCOMPARE(unreadable.write("invalid JSON"), 12);
    unreadable.close();
    tabs->setCurrentIndex(2);
    auto *monitorPage = tabs->widget(2);
    auto *monitor = monitorPage->findChild<QTableView *>("activityRuns");
    auto *lifecycle = monitorPage->findChild<QComboBox *>("activityLifecycle");
    auto *monitorFilters = monitorPage->findChild<QPushButton *>("activitySavedFilters");
    auto *monitorSearch = monitorPage->findChild<QLineEdit *>("activitySearch");
    auto *monitorKind = monitorPage->findChild<QComboBox *>("activityKind");
    auto *monitorColumns = monitorPage->findChild<QPushButton *>("activityColumns");
    QVERIFY(monitor && lifecycle && monitorFilters && monitorSearch && monitorKind && monitorColumns);
    QTRY_COMPARE_WITH_TIMEOUT(monitor->model()->rowCount(), 1, 45000);
    QCOMPARE(monitor->model()->index(0, 2).data().toString(),
        vi ? QString::fromUtf8("Bị gián đoạn") : QStringLiteral("Interrupted"));
    QVERIFY(!monitor->isColumnHidden(2));
    QVERIFY(!monitorPage->findChild<QLabel *>("activityPageCount")->isVisible());
    QVERIFY(!monitorPage->findChild<QLabel *>("activitySelectionCount")->isVisible());
    auto *monitorPeriod = monitorPage->findChild<QComboBox *>("activityPeriod");
    QVERIFY(monitorPeriod && monitorPeriod->isVisible());
    QVERIFY(monitorSearch->width() >= 180 && monitorSearch->width() <= 280);
    QVERIFY(hasVisibleText(*monitorPage, vi ? QString::fromUtf8("Chỉ quét một phần") : QStringLiteral("Partial scan")));
    const auto lifecycleSummary = monitorPage->findChild<QLabel *>("activitySummary");
    QVERIFY(lifecycleSummary->isVisible() && !lifecycleSummary->text().contains("0"));
    qInfo() << "Partial lifecycle counts checked";
    QVERIFY(unreadable.remove());
    lifecycle->setCurrentIndex(lifecycle->findData("Running"));
    QTRY_COMPARE_WITH_TIMEOUT(monitor->model()->rowCount(), 0, 45000);
    QVERIFY(!monitorColumns->isVisible());
    QVERIFY(monitorSearch->isVisible() && monitorFilters->isVisible());
    lifecycle->setCurrentIndex(lifecycle->findData("Interrupted"));
    QTRY_COMPARE_WITH_TIMEOUT(monitor->model()->rowCount(), 1, 45000);

    auto *first = monitorPage->findChild<QDateEdit *>("activityDateFrom");
    auto *last = monitorPage->findChild<QDateEdit *>("activityDateTo");
    QVERIFY(first && last && !first->isVisible() && !last->isVisible());
    first->setDate(QDate(2025, 4, 3));
    last->setDate(QDate(2025, 4, 3));
    monitorPeriod->setCurrentIndex(monitorPeriod->findData("custom"));
    QVERIFY(first->isVisible() && last->isVisible());
    for (const auto *page : {reports, monitorPage}) {
        const auto *dateFilter = page->findChild<QComboBox *>("activityPeriod");
        QVERIFY(dateFilter);
        for (int index = 0; index < dateFilter->count(); ++index)
            QVERIFY(dateFilter->itemIcon(index).isNull());
        QVERIFY(!page->findChild<QLabel *>("activityDateRangeTitle"));
        const auto *toLabel = page->findChild<QLabel *>("activityDateToLabel");
        QVERIFY(toLabel);
        QCOMPARE(toLabel->text(), vi ? QString::fromUtf8("Đến ngày") : QStringLiteral("To"));
    }
    QVERIFY(!monitorFilters->accessibleName().contains("1"));
    QTRY_COMPARE_WITH_TIMEOUT(monitor->model()->rowCount(), 0, 45000);
    QVERIFY(screenshot(window, output, "run-monitoring-date-range.png"));

    preferences.setValue("runWorkspace/activity/savedFilters", QVariantMap{{"verdict", "BLOCKED"}, {"period", "any"}});
    QTimer::singleShot(0, &window, [&] {
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            const auto apply = vi ? QString::fromUtf8("Áp dụng bộ lọc đã lưu") : QStringLiteral("Apply saved filters");
            for (auto *action : menu->actions()) {
                if (action->text() == apply) {
                    menu->setActiveAction(action);
                    QTest::keyClick(menu, Qt::Key_Return);
                    if (menu->isVisible()) menu->close();
                    return;
                }
            }
            menu->close();
        }
    });
    monitorFilters->click();
    QCOMPARE(lifecycle->currentData().toString(), QString{});
    QVERIFY(monitorFilters->accessibleName().contains("1"));
    QTRY_COMPARE_WITH_TIMEOUT(monitor->model()->rowCount(), 1, 45000);

    const auto statusPath = storage + '/' + interrupted + "/status.json";
    QVERIFY(QFile::remove(statusPath));
    preferences.setValue("runWorkspace/activity/savedFilters", QVariantMap{{"period", "any"}});
    QTimer::singleShot(0, &window, [&] {
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            const auto clear = vi ? QString::fromUtf8("Xóa bộ lọc") : QStringLiteral("Clear filters");
            for (auto *action : menu->actions()) {
                if (action->text() != clear) continue;
                menu->setActiveAction(action);
                QTest::keyClick(menu, Qt::Key_Return);
                break;
            }
            if (menu->isVisible()) menu->close();
        }
    });
    monitorFilters->click();
    const auto emptyMonitor = vi ? QString::fromUtf8("Không có lượt chạy cần theo dõi") : QStringLiteral("No runs to monitor");
    QTRY_VERIFY_WITH_TIMEOUT(monitor->model()->rowCount() == 0 && hasVisibleText(*monitorPage, emptyMonitor), 45000);
    QVERIFY(monitorSearch->isVisible() && monitorFilters->isVisible() && lifecycle->isVisible() && monitorKind->isVisible());
    QVERIFY(monitorPage->findChild<QComboBox *>("activityRepositoryFilter")->isVisible());
    auto *monitorRefresh = monitorPage->findChild<QPushButton *>("activityRefresh");
    QVERIFY(monitorRefresh->isVisible());
    QVERIFY(screenshot(window, output, "run-monitoring-empty.png"));
    QVERIFY(makeRun(interrupted, "interrupted", "2025-04-02T00:00:00Z", {}, false));
    monitorRefresh->click();
    QTRY_COMPARE_WITH_TIMEOUT(monitor->model()->rowCount(), 1, 45000);
    QVERIFY(monitorSearch->isVisible() && monitorFilters->isVisible() && lifecycle->isVisible());
    tabs->setCurrentIndex(0);
    auto *from = reports->findChild<QDateEdit *>("activityDateFrom");
    auto *to = reports->findChild<QDateEdit *>("activityDateTo");
    from->setDate(QDate(2025, 4, 1));
    to->setDate(QDate(2025, 4, 1));
    period->setCurrentIndex(period->findData("custom"));
    QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 1, 45000);
    QCOMPARE(runIdAt(0), candidate);
    QVERIFY(!pagination->isVisible());
    QVERIFY(from->isVisible() && to->isVisible());
    QVERIFY(screenshot(window, output, "run-reports-date-range.png"));
    from->setDate(QDate(2025, 4, 2));
    QTRY_VERIFY(hasVisibleText(window, vi ? QString::fromUtf8("Ngày bắt đầu phải") : QStringLiteral("From must be")));
    from->setDate(QDate(2025, 4, 1));
    QTRY_VERIFY_WITH_TIMEOUT(!hasVisibleText(window, vi ? QString::fromUtf8("Ngày bắt đầu phải") : QStringLiteral("From must be")), 45000);

    qInfo() << "Quality evidence, monitoring, and the UTC date boundary checked";
    if (!vi) {
        auto *exportRun = reports->findChild<QPushButton *>("activityExport");
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
        const auto exportTo = [&](const QString &menuItem, const QString &path) {
            bool picked = false, saved = false;
            QTimer interact;
            QElapsedTimer dialogTime;
            connect(&interact, &QTimer::timeout, &window, [&] {
                if (dialogTime.elapsed() > 10000) {
                    if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) dialog->reject();
                    if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) menu->close();
                    return;
                }
                if (!picked) {
                    auto *menu = reports->findChild<QMenu *>("activityExportMenu");
                    if (!menu || !menu->isVisible()) return;
                    for (auto *action : menu->actions()) {
                        if (!action->isEnabled() || action->text() != menuItem) continue;
                        picked = true;
                        QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(action).center());
                        return;
                    }
                    menu->close();
                } else {
                    for (auto *widget : QApplication::topLevelWidgets()) {
                        auto *dialog = qobject_cast<QFileDialog *>(widget);
                        if (!dialog || !dialog->isVisible() || dialog->objectName() != "reportExportPath") continue;
                        const QFileInfo destination(path);
                        dialog->setDirectory(destination.absolutePath());
                        if (auto *name = dialog->findChild<QLineEdit *>("fileNameEdit")) name->setText(destination.fileName());
                        else dialog->selectFile(destination.fileName());
                        saved = dialog->selectedFiles().size() == 1 && QDir::cleanPath(dialog->selectedFiles().constFirst()) == QDir::cleanPath(path);
                        if (saved) QMetaObject::invokeMethod(dialog, "done", Q_ARG(int, int(QDialog::Accepted)));
                        else qWarning() << "File picker did not select the fixture destination" << dialog->selectedFiles();
                        break;
                    }
                }
            });
            if (!QTest::qWaitFor([&] { return model->rowCount() > 0; }, 20000)) return false;
            if (!QTest::qWaitFor([&] {
                if (!table->selectionModel()->isRowSelected(0)) table->selectRow(0);
                return exportRun->isEnabled();
            }, 20000)) {
                qWarning() << "Export disabled" << reports->findChild<QLabel *>("activityState")->text();
                return false;
            }
            dialogTime.start();
            interact.start(25);
            exportRun->click();
            const bool available = picked && saved && QTest::qWaitFor([&] { return !bytes(path).isEmpty(); }, 15000);
            if (!available) qWarning() << "Export fixture" << menuItem << picked << saved
                                      << reports->findChild<QLabel *>("activityState")->text();
            return available;
        };
        QVERIFY(exportTo("Run summaries (CSV)", output.filePath("summary.csv")));
        QVERIFY(exportTo("Run summaries (JSON)", output.filePath("summary.json")));
        QVERIFY(exportTo("Run summaries (Excel XML)", output.filePath("summary.xml")));
        QVERIFY(exportTo("Run summaries (PDF)", output.filePath("summary.pdf")));
        QVERIFY(exportTo("Full run report (JSON)", output.filePath("full.json")));
        const auto csv = bytes(output.filePath("summary.csv"));
        QVERIFY(csv.contains("durationMs,repository,revision,reportPath,profile,reason"));
        QVERIFY(csv.contains("'=1+1") && csv.contains(revision.toUtf8()));
        QCOMPARE(QJsonDocument::fromJson(bytes(output.filePath("summary.json"))).array().first().toObject().value("durationMs").toInt(), 37);
        QVERIFY(bytes(output.filePath("summary.xml")).contains(revision.toUtf8()));
        QVERIFY(bytes(output.filePath("summary.pdf")).startsWith("%PDF-"));
        QCOMPARE(QJsonDocument::fromJson(bytes(output.filePath("full.json"))).object().value("runId").toString(), candidate);
        QVERIFY(reportExportOverwritesSource(sourcePath, {}));
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, false);
    }
    QCOMPARE(bytes(sourcePath), sourceBytes);

}

void DashboardSupportTest::nativeQualityEvidence()
{
    if (!qEnvironmentVariableIsSet("CIRNET_DASHBOARD_EVIDENCE_OUTPUT"))
        QSKIP("No isolated Quality evidence output selected.");
    QCOMPARE(QGuiApplication::platformName(), "windows");
    const QDir output(qEnvironmentVariable("CIRNET_DASHBOARD_EVIDENCE_OUTPUT"));
    QVERIFY(output.exists());
    const bool vi = qEnvironmentVariableIsSet("CIRNET_DASHBOARD_REPORTS_VI");
    QSettings preferences(output.filePath("evidence.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", vi);
    preferences.setValue("appearance/mode", vi ? "dark" : "light");
    preferences.setValue("fontSize", vi ? 13 : 12);
    Dashboard theme({}, preferences);
    const QJsonObject recorded{{"criterionId", "ac-render"}, {"result", "PASS"}, {"basisStatus", "stale"},
        {"applicable", false}, {"artifact", "fixture-quality.log"}, {"sha256", QString(64, 'c')},
        {"basisReason", "Fixture reference changed"}};
    const QJsonObject other{{"criterionId", "ac-render"}, {"result", "FAIL"}, {"applicable", true}};
    const QJsonObject event{{"planId", "fixture-plan"}, {"progressId", "recent"}, {"planRevision", 3},
        {"recordedAt", "2026-12-15T09:57:00Z"}, {"evidence", QJsonArray{recorded}}};
    const QJsonObject earlier{{"planId", "fixture-plan"}, {"progressId", "earlier"}, {"planRevision", 2},
        {"recordedAt", "2026-11-11T11:00:00Z"}, {"evidence", QJsonArray{other}}};
    const auto working = [](const QJsonArray &events) {
        return QJsonObject{{"id", "Working plans"}, {"status", "PASS"},
            {"data", QJsonObject{{"progress", events}, {"progressTruncated", true}}}};
    };
    const QJsonObject missingBaseline{{"id", "Evidence report"}, {"status", "NOT_RUN"}, {"availability", "not-configured"}};
    QString route, record, progress;
    auto makeEvidence = [&](const QJsonArray &sections) {
        auto *page = makeDashboardPage("Evidence", {{"Evidence", QJsonObject{{"sections", sections}}}}, vi,
            [&](const QString &target) { route = target; },
            [&](const QString &target, const QString &plan) { route = target; record = plan; },
            [&](const QString &plan, const QString &id) { route = "Progress"; record = plan; progress = id; });
        page->setObjectName("dashboardContent");
        page->setAttribute(Qt::WA_StyledBackground);
        return page;
    };
    QScrollArea window;
    window.setFrameShape(QFrame::NoFrame);
    window.setWidgetResizable(true);
    window.setPalette(theme.palette());
    window.setFont(theme.font());
    window.setStyleSheet(theme.styleSheet());
    auto *evidence = makeEvidence({working({event, earlier}), missingBaseline});
    window.setWidget(evidence);
    const auto area = QGuiApplication::primaryScreen()->availableGeometry();
    window.move(area.topLeft() + QPoint(10, 18));
    window.resize(qMin(1120, area.width() - 32), qMin(650, area.height() - 60));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!evidence->findChild<QListWidget *>("qualityEvidenceList"));
    QVERIFY(!evidence->findChild<QComboBox *>("qualityEvidenceSourceSelector"));
    QVERIFY(hasVisibleText(*evidence, vi ? QString::fromUtf8("Chưa cấu hình") : QStringLiteral("Not configured")));
    QVERIFY(!hasVisibleText(*evidence, "fixture-quality.log"));
    auto *updates = evidence->findChild<QPushButton *>("qualityProgressUpdates");
    QVERIFY(updates && updates->menu() && updates->menu()->actions().size() == 2);
    QVERIFY(updates->menu()->actions().at(1)->text().contains("2026-11-11"));
    updates->menu()->actions().at(1)->trigger();
    QCOMPARE(route, "Progress");
    QCOMPARE(record, "fixture-plan");
    QCOMPARE(progress, "earlier");
    for (auto *button : evidence->findChildren<QPushButton *>("textAction"))
        if (button->isVisible()) button->click();
    QCOMPARE(route, "Settings");
    QVERIFY(screenshot(window, output, "quality-evidence-wide.png"));

    const QJsonObject bound{{"id", "bound-native-check"}, {"originalVerdict", "PASS"}, {"applicability", "applicable"},
        {"criterionIds", QJsonArray{"ac-render"}}, {"sourceRevision", QString(40, 'a')}};
    const QJsonObject report{{"id", "Evidence report"}, {"status", "PASS"},
        {"data", QJsonObject{{"checks", QJsonArray{bound}}, {"baseline", QString(40, 'a')}, {"candidate", QString(40, 'b')}}}};
    auto *comparison = makeEvidence({working({event}), report});
    window.setWidget(comparison);
    window.resize(525, qMin(610, area.height() - 60));
    auto *split = comparison->findChild<QSplitter *>("qualityComparisonSplit");
    QVERIFY(split);
    QTRY_COMPARE(split->orientation(), Qt::Vertical);
    QVERIFY(screenshot(window, output, "quality-evidence-narrow.png"));
    auto *boundList = window.findChild<QListWidget *>("qualityComparisonList");
    QVERIFY(boundList && boundList->count() == 1);
    QCOMPARE(boundList->currentRow(), 0);
    QVERIFY(hasVisibleText(*window.widget(), "bound-native-check"));
    auto *boundMetadata = boundList->parentWidget()->parentWidget()->findChild<QToolButton *>("qualityEvidenceTechnical");
    QVERIFY(boundMetadata && boundMetadata->isVisible());
    boundMetadata->click();
    QVERIFY(hasVisibleText(*window.widget(), QString(40, 'a')));

    window.setWidget(makeEvidence({missingBaseline}));
    QVERIFY(!window.findChild<QListWidget *>("qualityEvidenceList"));
    QVERIFY(hasVisibleText(*window.widget(), vi ? QString::fromUtf8("Chưa cấu hình") : QStringLiteral("Not configured")));
    qInfo() << "Quality evidence checked at DPR" << window.devicePixelRatio();
}

void DashboardSupportTest::nativeUnifiedTabBar()
{
    const auto repository = qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY");
    if (repository.isEmpty()) QSKIP("No local Dashboard connection selected.");
    QCOMPARE(QGuiApplication::platformName(), QStringLiteral("windows"));
    const QDir output(qEnvironmentVariable("CIRNET_DASHBOARD_SUPPORT_OUTPUT"));
    QVERIFY(output.exists());
    const DashboardConnection connection{repository, qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL")};
    struct Appearance {
        const char *mode;
        const char *density;
        int height, textSize;
        bool vietnamese;
        QString accent;
    };
    const QList<Appearance> cases{
        {"light", "standard", 42, 12, false, {}},
        {"dark", "comfortable", 46, 16, true, "#e2a5fb"},
        {"system", "compact", 38, 10, false, {}}
    };
    for (const auto &appearance : cases) {
        QSettings preferences(output.filePath(QStringLiteral("tabs-%1.ini").arg(appearance.mode)), QSettings::IniFormat);
        preferences.setValue("appearance/mode", appearance.mode);
        preferences.setValue("appearance/density", appearance.density);
        preferences.setValue("appearance/accent", appearance.accent);
        preferences.setValue("autoRefresh", false);
        preferences.setValue("vietnamese", appearance.vietnamese);
        preferences.setValue("fontSize", appearance.textSize);
        Dashboard window(connection, preferences);
        window.resize(QSize(1300, 760).boundedTo(window.screen()->availableGeometry().size() - QSize(28, 52)));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *nav = window.findChild<QListWidget *>("navigation");
        qInfo() << "Tab configuration" << appearance.mode << appearance.density << "DPR" << window.devicePixelRatio();
        const auto colorAt = [](const QImage &image, const QPoint &point) {
            return image.pixelColor(QPointF(point.x() * image.devicePixelRatio(), point.y() * image.devicePixelRatio()).toPoint());
        };
        const auto fullWidth = [](const DashboardTabBar *bar) {
            return bar->pos().x() == bar->parentWidget()->contentsRect().left()
                && bar->width() == bar->parentWidget()->contentsRect().width();
        };
        for (const int page : {4, 8, 10}) {
            nav->setCurrentRow(page);
            auto *workspace = page == 4 ? window.findChild<QWidget *>("progressView")
                : window.findChild<QWidget *>(page == 8 ? "reportTabs" : "archiveTabs");
            QVERIFY(workspace);
            auto *bar = workspace->findChild<DashboardTabBar *>();
            QVERIFY(bar && bar->isVisible());
            QTRY_VERIFY(fullWidth(bar));
            QTRY_COMPARE(bar->height(), qMax(appearance.height, bar->fontMetrics().height() + 12));
            QCOMPARE(bar->font().pointSize(), appearance.textSize);
            QCOMPARE(bar->count(), page == 4 ? 2 : page == 8 ? 3 : 4);
            QCOMPARE(bar->iconSize(), QSize(16, 16));
            QVERIFY(!bar->expanding() && bar->usesScrollButtons() && bar->elideMode() == Qt::ElideNone);
            for (int i = 0; i < bar->count(); ++i)
                QVERIFY(!bar->tabIcon(i).isNull() && !bar->tabText(i).isEmpty());

            const auto palette = window.palette();
            const bool hasRoom = bar->tabRect(bar->count() - 1).right() + 12 < bar->width();
            if (hasRoom) {
                const auto capture = bar->grab().toImage();
                const int spare = bar->width() - 9;
                QCOMPARE(colorAt(capture, QPoint(spare, bar->height() / 2)), palette.color(QPalette::AlternateBase));
                QCOMPARE(colorAt(capture, QPoint(spare, bar->height() - 1)), palette.color(QPalette::Mid));
                QVERIFY(colorAt(capture, QPoint(spare, bar->height() / 2)) != palette.color(QPalette::Window));
            }
            const auto &selected = bar->tabRect(bar->currentIndex());
            QCOMPARE(colorAt(bar->grab().toImage(), QPoint(selected.center().x(), bar->height() - 1)),
                     palette.color(QPalette::Highlight));
            if (!appearance.accent.isEmpty()) QCOMPARE(palette.color(QPalette::Highlight), QColor(appearance.accent));

            auto *search = workspace->findChild<QLineEdit *>(page == 4 ? "progressSearch" : page == 8 ? "activitySearch" : "planSearch");
            QVERIFY(search);
            search->setText("tab-retained-filter");
            const int initial = bar->currentIndex();
            const auto second = bar->tabRect(1).size();
            const auto anchor = bar->mapTo(&window, QPoint{});
            QTest::mouseClick(bar, Qt::LeftButton, Qt::NoModifier, bar->tabRect(1).center());
            QTRY_COMPARE(bar->currentIndex(), 1);
            QTest::mouseClick(bar, Qt::LeftButton, Qt::NoModifier, bar->tabRect(initial).center());
            QTRY_COMPARE(bar->currentIndex(), initial);
            const auto mouseTab = bar->tabRect(initial);
            const auto clickedImage = bar->grab().toImage();
            QVERIFY(colorAt(clickedImage, QPoint(mouseTab.center().x(), 2)) != palette.color(QPalette::Highlight));
            QCOMPARE(colorAt(clickedImage, QPoint(mouseTab.center().x(), bar->height() - 1)), palette.color(QPalette::Highlight));
            QCOMPARE(search->text(), "tab-retained-filter");
            QCursor::setPos(bar->mapToGlobal(QPoint(8, bar->height() + 12)));
            QTRY_VERIFY(!bar->underMouse());
            bar->clearFocus();
            bar->setFocus(Qt::TabFocusReason);
            QTRY_VERIFY(bar->hasFocus());
            const auto focusTab = bar->tabRect(initial);
            const auto focusedImage = bar->grab().toImage();
            QCOMPARE(colorAt(focusedImage, QPoint(focusTab.center().x(), 2)), palette.color(QPalette::AlternateBase));
            QCOMPARE(colorAt(focusedImage, QPoint(focusTab.center().x(), bar->height() - 3)), palette.color(QPalette::Highlight));
            QTest::mouseClick(bar, Qt::LeftButton, Qt::NoModifier, focusTab.center());
            const auto pointerImage = bar->grab().toImage();
            const auto accent = palette.color(QPalette::Highlight);
            for (const auto &point : {QPoint(focusTab.center().x(), 2), QPoint(focusTab.left() + 2, focusTab.center().y()),
                                      QPoint(focusTab.right() - 2, focusTab.center().y()),
                                      QPoint(focusTab.center().x(), bar->height() - 4)})
                QVERIFY(colorAt(pointerImage, point) != accent);
            QCOMPARE(colorAt(pointerImage, QPoint(focusTab.center().x(), bar->height() - 1)), accent);
            QTest::keyClick(bar, Qt::Key_Right);
            QTRY_COMPARE(bar->currentIndex(), initial + 1);
            QCOMPARE(bar->tabRect(1).size(), second);
            QCOMPARE(bar->mapTo(&window, QPoint{}), anchor);
            QTest::keyClick(bar, Qt::Key_Left);
            QTRY_COMPARE(bar->currentIndex(), initial);
            QCOMPARE(search->text(), "tab-retained-filter");
            const int barHeight = bar->height();
            window.resize(QSize(800, 600).boundedTo(window.screen()->availableGeometry().size() - QSize(28, 52)));
            QTRY_VERIFY(fullWidth(bar));
            QCOMPARE(bar->height(), barHeight);
            QCOMPARE(bar->tabRect(1).size(), second);
            QVERIFY(screenshot(window, output, QStringLiteral("tabs-%1-%2.png").arg(appearance.mode).arg(page)));
            window.resize(QSize(1300, 760).boundedTo(window.screen()->availableGeometry().size() - QSize(28, 52)));
        }

        auto *archive = window.findChild<DashboardTabWidget *>("archiveTabs");
        auto *bar = archive->navigationBar();
        nav->setCurrentRow(11);
        auto *density = window.findChild<QComboBox *>("settingsDensity");
        auto *size = window.findChild<QComboBox *>("settingsTextSize");
        QVERIFY(density && size);
        density->setCurrentIndex(density->findData(static_cast<int>(DashboardAppearance::Density::Standard)));
        size->setCurrentIndex(size->findData(12));
        nav->setCurrentRow(10);
        QTRY_COMPARE(bar->height(), 42);
        QCOMPARE(bar->font().pointSize(), 12);

        DashboardTabWidget overflow;
        overflow.setPalette(window.palette());
        overflow.setStyleSheet(window.styleSheet());
        overflow.resize(340, 130);
        for (int i = 0; i < 4; ++i)
            overflow.addNavigationTab(new QWidget, QString::fromUtf8("Tài liệu và báo cáo đã lưu trữ %1").arg(i), DashboardGlyph::Evidence);
        overflow.show();
        QVERIFY(QTest::qWaitForWindowExposed(&overflow));
        auto *overflowBar = overflow.navigationBar();
        QTRY_COMPARE(overflowBar->width(), overflow.contentsRect().width());
        const auto arrows = overflowBar->findChildren<QToolButton *>();
        QVERIFY(std::any_of(arrows.begin(), arrows.end(), [](const auto *arrow) { return arrow->isVisible() && arrow->isEnabled(); }));
        overflowBar->setFocus();
        for (int i = 1; i <= 3; ++i) {
            QTest::keyClick(overflowBar, Qt::Key_Right);
            QCOMPARE(overflow.currentIndex(), i);
        }
        QRegion visibleTabs(overflowBar->rect());
        for (const auto *arrow : arrows)
            if (arrow->isVisible()) visibleTabs -= arrow->geometry();
        QVERIFY(QRegion(overflowBar->tabRect(3)).subtracted(visibleTabs).isEmpty());
    }
}

QTEST_MAIN(DashboardSupportTest)
#include "dashboard_support_test.moc"
