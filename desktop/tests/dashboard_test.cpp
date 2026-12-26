#include "dashboard_settings.h"
#include <QScopeGuard>
#include <limits>
#include <QTabBar>
#include "dashboard.h"
#include "dashboard_columns.h"
#include "dashboard_color_contrast.h"
#include "dashboard_pages.h"
#include "dashboard_revision_picker.h"
#include "dashboard_process.h"
#include "dashboard_table_rows.h"
#include "dashboard_typography.h"
#include "dashboard_workflow.h"
#include "dashboard_telemetry.h"
#include "dashboard_tools.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QEnterEvent>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDialog>
#include <QCalendarWidget>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QUrl>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListView>
#include <QMessageBox>
#include <QMenu>
#include <array>
#include <QMouseEvent>
#include <QHeaderView>
#include <QProcess>
#include <QPlainTextEdit>
#include <QTextBrowser>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QStyleOptionHeader>
#include <QStyleOptionComboBox>
#include <QTextBlock>
#include <QTextDocument>
#include <QSpinBox>
#include <QToolTip>
#include <QTableWidget>
#include <QTreeWidget>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTableView>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <memory>

class StorageUrlProbe final : public QObject {
    Q_OBJECT
public:
    QUrl opened;

public slots:
    void reveal(const QUrl &target) { opened = target; }
};

class DashboardTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void backendFailures_data();
    void backendFailures();
    void supersededRequest();
    void navigationAndFiltering();
    void itemFocusRendering();
    void documentFullTextSearch();
    void failedSectionClearsCounts();
    void homeDoesNotReuseFailedEvidence();
    void workspaceSettingsAndResize();
    void presentationPolish();
    void adaptiveColumnWidths();
    void sharedColumnResizing_data();
    void sharedColumnResizing();
    void styledColumnResizing_data();
    void styledColumnResizing();
    void incrementalTableRows();
    void backgroundPreloadAndRefresh();
    void loadingPolicyMeasurement();
    void nativeSession();
    void nativeStorageWorkspace();
    void storageLoadingStates_data();
    void storageLoadingStates();
    void storagePreflightDeadline();
    void nativeAppearance();
    void nativeColorPicker();
    void independentWorkflow();
    void operationalControls();
    void telemetryCharts();
    void popupAndSingleObservationTheme();
    void benchmarkWorkspaceLayout();
    void verificationConfigurationChoices();
    void revisionPickerHistory();
    void testingListAndDetail();
    void nativeTestingListAndDetail();
    void developmentOverview();
    void developmentOverviewProjection();
    void developmentOverviewRepositoryScope();
    void planningToolbar_data();
    void planningToolbar();
    void planningTree();
    void repositoryRegistry();
    void projectCatalog();
    void toolsWorkspaceLayout();
    void managedToolchainsRevision();
    void shellAndMonitoring();
    void localizedTextLayout_data();
    void localizedTextLayout();
    void progressActivity();
    void checkpointWorkspace_data();
    void checkpointWorkspace();
    void checkpointExpiry();
    void referenceLibrary_data();
    void referenceLibrary();
    void nativeReferenceLibrary();
    void responsiveWhileBackendBusy();
    void loadingIndicatorTracksOperations();
    void boundedProcessQueue();
    void concurrentVerificationWorkspaces();
    void nativeOperationalProduct();
    void taskOperationPreviews();

private:
    QTemporaryDir root_;
    DashboardConnection connection_;
};

void DashboardTest::initTestCase()
{
    QApplication::setStyle("Fusion");
    QVERIFY(root_.isValid());
    const auto root = root_.filePath("Rules with spaces");
    QVERIFY(QDir().mkpath(QDir(root).filePath("desktop")));
    QFile script(QDir(root).filePath("desktop/read-core.ps1"));
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.close();
    auto fixture = QCoreApplication::applicationDirPath() + "/dashboard_ipc_fixture";
#ifdef Q_OS_WIN
    fixture += ".exe";
#endif
    connection_ = {root, QString(40, 'a'), fixture, fixture, {}, false};
}

void DashboardTest::backendFailures_data()
{
    QTest::addColumn<QString>("query");
    QTest::newRow("unsupported") << "Unsupported";
    QTest::newRow("mismatch") << "Mismatch";
    QTest::newRow("malformed") << "Malformed";
    QTest::newRow("oversized") << "Large";
    QTest::newRow("exit") << "Crash";
    QTest::newRow("timeout") << "Slow";
    QTest::newRow("missing shell") << "Missing";
    QTest::newRow("missing installed manifest") << "MissingManifest";
}

void DashboardTest::backendFailures()
{
    QFETCH(QString, query);
    CoreClient client(nullptr, 1200);
    QSignalSpy results(&client, &CoreClient::completed);
    auto settings = connection_;
    if (query == "Missing")
        settings.shell += "-missing";
    if (query == "MissingManifest")
        settings.installed = true;
    client.request(settings, query);
    QTRY_COMPARE(results.size(), 1);
    QVERIFY(results.at(0).at(0).toJsonObject().isEmpty());
    QVERIFY(!results.at(0).at(1).toString().isEmpty());
    if (query == "MissingManifest")
        QVERIFY(results.at(0).at(1).toString().contains("installed Dashboard manifest"));
}

void DashboardTest::supersededRequest()
{
    CoreClient client(nullptr, 1500);
    QSignalSpy results(&client, &CoreClient::completed);
    client.request(connection_, "Slow");
    auto settings = connection_;
    settings.fixture = true;
    client.request(settings, "Overview");
    QTRY_COMPARE(results.size(), 1);
    const auto reply = results.at(0).at(0).toJsonObject();
    QCOMPARE(reply.value("mode").toString(), "fixture");
    QCOMPARE(reply.value("query").toString(), "Overview");
    QVERIFY(results.at(0).at(1).toString().isEmpty());
    QTest::qWait(75);
    QCOMPARE(results.size(), 1);
    client.request(connection_, "Slow");
}

void DashboardTest::itemFocusRendering()
{
    const auto repository = qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY");
    if (repository.isEmpty()) QSKIP("No actual checkout selected for the native focus check.");
    const DashboardConnection actual{repository, qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL")};
    QSettings preferences(root_.filePath("item-focus.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("light", true);
    Dashboard window(actual, preferences);
    window.resize(1200, 780);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *navigation = window.findChild<QListWidget *>("navigation");
    QVERIFY(navigation);
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    const auto check = [&](QAbstractItemView *view, const char *capture) {
        QVERIFY(view && view->isVisible());
        const auto first = view->model()->index(0, 0);
        const auto second = view->model()->index(1, 0);
        QVERIFY(first.isValid() && second.isValid());
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(first).center());
        QCOMPARE(view->currentIndex(), first);
        QVERIFY(view->hasFocus());
        QTest::keyClick(view, Qt::Key_Down);
        QCOMPARE(view->currentIndex(), second);
        QVERIFY(view->selectionModel()->isSelected(second));
        const auto rect = view->visualRect(second);
        const auto pixels = view->viewport()->grab();
        const auto image = pixels.toImage();
        const qreal scale = pixels.devicePixelRatio();
        if (!evidence.isEmpty())
            QVERIFY(pixels.copy(QRect(qRound(rect.left() * scale), qRound((rect.top() - rect.height()) * scale),
                qRound(rect.width() * scale), qRound(2 * rect.height() * scale))).save(QDir(evidence).filePath(capture)));
        const int x = qRound((rect.right() - 16) * scale);
        const auto center = image.pixelColor(x, qRound(rect.center().y() * scale));
        const auto focus = window.palette().color(QPalette::Highlight);
        QVERIFY(center != focus);
        const auto distance = [](const QColor &first, const QColor &second) {
            return qAbs(first.red() - second.red()) + qAbs(first.green() - second.green())
                + qAbs(first.blue() - second.blue());
        };
        bool hasFocusStroke = false;
        for (int y = qFloor(rect.top() * scale); y <= qCeil((rect.top() + 2) * scale); ++y) {
            const auto pixel = image.pixelColor(x, y);
            hasFocusStroke |= distance(pixel, focus) < distance(pixel, center);
        }
        QVERIFY(hasFocusStroke);
        for (int y = qCeil((rect.top() + 3) * scale); y < qFloor((rect.bottom() - 3) * scale); ++y)
            QCOMPARE(image.pixelColor(x, y), center);

        QTest::keyClick(view, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(!view->hasFocus());
        QCOMPARE(view->currentIndex(), second);
    };

    navigation->setCurrentRow(12);
    auto *table = window.findChild<QTableView *>("toolTable");
    check(table, "table-focus.png");

    navigation->setCurrentRow(9);
    auto *documents = window.findChild<QListWidget *>("documents");
    QVERIFY(documents && documents->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(documents->count() >= 2, 15000);
    check(documents, "list-focus.png");
}

void DashboardTest::documentFullTextSearch()
{
    const auto repository = qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY");
    if (repository.isEmpty()) QSKIP("No committed document source selected.");
    const DashboardConnection actual{repository, qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL")};
    QSettings preferences(root_.filePath("document-search.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window(actual, preferences);
    window.resize(1280, 800);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!QPixmap(":/cirnet/icons/check-light.svg").isNull());
    QVERIFY(!QPixmap(":/cirnet/icons/check-dark.svg").isNull());
    auto *search = window.findChild<QPushButton *>("workspaceSearch");
    auto *query = window.findChild<QLineEdit *>("workspaceSearchInput");
    auto *results = window.findChild<QListWidget *>("workspaceSearchResults");
    auto *browser = window.findChild<QTextBrowser *>("detail");
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    const QList<QPair<QString, QString>> checks{
        {"container metadata can differ", "en/docs/distribution.md"},
        {QString::fromUtf8("metadata container ZIP có thể khác"), "vi/docs/distribution.md"}};
    for (const auto &[phrase, path] : checks) {
        search->click();
        query->setText(QStringLiteral("\"") + phrase + QStringLiteral("\""));
        QTRY_VERIFY_WITH_TIMEOUT(!results->findItems(path, Qt::MatchExactly).isEmpty(), 40000);
        auto *match = results->findItems(path, Qt::MatchExactly).first();
        QVERIFY(match->data(Qt::UserRole + 1).toString().contains(phrase, Qt::CaseInsensitive));
        QCOMPARE(match->data(Qt::UserRole + 2).toString(), phrase);
        if (!evidence.isEmpty() && path.startsWith("vi"))
            QVERIFY(window.grab().save(QDir(evidence).filePath("search-vietnamese.png")));
        results->setCurrentItem(match);
        QTest::keyClick(query, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(browser->textCursor().selectedText().compare(phrase, Qt::CaseInsensitive), 0, 20000);
    }
}

void DashboardTest::navigationAndFiltering()
{
    QSettings preferences(root_.filePath("preferences.ini"), QSettings::IniFormat);
    Dashboard window(connection_, preferences);
    window.show();
    auto *navigation = window.findChild<QListWidget *>("navigation");
    QVERIFY(navigation);
    QCOMPARE(navigation->count(), 13);
    QCOMPARE(navigation->item(4)->text(), "Progress & Changelog");
    QCOMPARE(window.findChild<QLabel *>("heading")->text(), "Development Overview");
    auto *status = window.findChild<QLabel *>("availability");
    QTRY_VERIFY(status->text().startsWith("Observed"));

    navigation->setCurrentRow(3);
    QVERIFY(status->text().contains("Loading"));
    auto *table = window.findChild<QTableView *>("records");
    QTRY_COMPARE(table->model()->rowCount(), 2);
    auto *filter = window.findChild<QLineEdit *>("filter");
    filter->setText("in-review");
    QCOMPARE(table->model()->rowCount(), 1);
    QCOMPARE(table->model()->index(0, 0).data().toString(), "Integration");
    QTRY_VERIFY(window.findChild<QLabel *>("taskTableStatus")->isHidden());
    const auto *toolbar = filter->parentWidget()->findChild<QLayout *>("recordToolbar");
    QVERIFY(toolbar);
    const auto gap = [&] {
        return table->mapTo(filter->parentWidget(), QPoint(0, 0)).y() - toolbar->geometry().bottom() - 1;
    };
    QTRY_VERIFY2(gap() >= 0 && gap() <= 16, qPrintable(QString::number(gap())));
    auto *detail = window.findChild<QTextBrowser *>("detail");
    QVERIFY(detail->isReadOnly());
    QVERIFY(detail->toPlainText().contains("in-review"));
    auto *related = window.findChild<QPushButton *>("related");
    QTest::mouseClick(related, Qt::LeftButton);
    QTRY_VERIFY(detail->toPlainText().contains("Requirements from test snapshot"));
    QImage localImage(6, 7, QImage::Format_ARGB32);
    localImage.fill(Qt::red);
    const auto imagePath = root_.filePath("local.png");
    QVERIFY(localImage.save(imagePath));
    const auto url = QUrl::fromLocalFile(imagePath);
    QCOMPARE(detail->document()->resource(QTextDocument::ImageResource, url).value<QImage>().size(), QSize(1, 1));
    QVERIFY(window.findChild<QPushButton *>("taskOperations")->isVisible());
    window.findChild<QPushButton *>("taskOperations")->click();
    QTRY_VERIFY(detail->toPlainText().contains("TaskVerification selected task"));

    auto *refresh = window.findChild<QPushButton *>("refresh");
    QTest::mouseClick(refresh, Qt::LeftButton);
    QTRY_VERIFY(status->text().startsWith("Observed"));
    QTRY_VERIFY(detail->toPlainText().contains("TaskVerification selected task"));
    QCOMPARE(table->currentIndex().row(), 0);
    QCOMPARE(table->model()->index(0, 0).data().toString(), "Integration");
    auto *stateFilter = window.findChild<QComboBox *>("taskStateFilter");
    filter->clear();
    stateFilter->setCurrentIndex(stateFilter->findData("blocked"));
    QCOMPARE(table->model()->rowCount(), 1);
    QCOMPARE(table->model()->index(0, 0).data().toString(), "Preparation");
    QVERIFY(!detail->toPlainText().contains("TaskVerification selected task"));
    stateFilter->setCurrentIndex(0);
    auto *inspector = window.findChild<QPushButton *>("toggleInspector");
    inspector->click();
    QVERIFY(!detail->isVisible());
    inspector->click();
    QVERIFY(detail->isVisible());
    filter->setText("unknown");
    QCOMPARE(table->model()->rowCount(), 0);

    auto *collapse = window.findChild<QPushButton *>("collapse");
    QTest::mouseClick(collapse, Qt::LeftButton);
    QCOMPARE(navigation->item(3)->data(Qt::AccessibleTextRole).toString(), "Historical tasks");
    navigation->setCurrentRow(11);
    QVERIFY(!refresh->isVisible());
}



void DashboardTest::failedSectionClearsCounts()
{
    QTemporaryDir fixture(root_.filePath("overview-stale-XXXXXX"));
    QVERIFY(fixture.isValid());
    auto connection = connection_;
    connection.repository = fixture.path();
    const QDir checkout(fixture.path());
    QVERIFY(checkout.mkpath("desktop"));
    for (const auto *path : {"desktop/read-core.ps1", "large-catalog", "overview-fixture"}) {
        QFile marker(checkout.filePath(path));
        QVERIFY(marker.open(QIODevice::WriteOnly));
    }
    connection.profile = checkout.filePath("unavailable-ledger.json");
    QSettings preferences(checkout.filePath("preferences.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection, preferences);
    window.show();
    const auto verified = [&window] {
        for (const auto *value : window.findChildren<QLabel *>("overviewMetric"))
            if (value->isVisible() && value->accessibleName().startsWith("Currently verified plans")) return value->text();
        return QString{};
    };
    QTRY_COMPARE(verified(), "1");
    auto *refresh = window.findChild<QPushButton *>("refresh");
    QFile marker(connection.profile);
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.close();
    QTRY_COMPARE(refresh->text(), "Refresh");
    refresh->click();
    QTRY_COMPARE(verified(), QStringLiteral("—"));
    QTRY_COMPARE(refresh->text(), "Refresh");
}

void DashboardTest::homeDoesNotReuseFailedEvidence()
{
    QSettings preferences(root_.filePath("supporting-evidence.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    auto settings = connection_;
    settings.profile = root_.filePath("block-supporting-evidence.json");
    Dashboard window(settings, preferences);
    window.show();
    auto *nav = window.findChild<QListWidget *>("navigation");
    nav->setCurrentRow(8);
    window.findChild<QTabWidget *>("reportTabs")->setCurrentIndex(1);
    auto *refresh = window.findChild<QPushButton *>("refresh");
    const auto showsBoundReport = [&window] {
        const auto labels = window.findChildren<QLabel *>();
        return std::any_of(labels.cbegin(), labels.cend(), [](const QLabel *label) {
            return label->isVisible() && label->text().contains("Bound test report");
        });
    };
    QTRY_VERIFY(showsBoundReport());
    QTRY_COMPARE(refresh->text(), "Refresh");
    QFile marker(settings.profile);
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.close();
    refresh->click();
    auto *status = window.findChild<QLabel *>("availability");
    QTRY_VERIFY(status->text().startsWith("Stale observation"));
    QVERIFY(showsBoundReport());
    nav->setCurrentRow(0);
    QVERIFY(!showsBoundReport());
    QVERIFY(!window.findChild<QTabWidget *>("dashboardTabs"));
}

void DashboardTest::presentationPolish()
{
    QSettings preferences(root_.filePath("polish.ini"), QSettings::IniFormat);
    preferences.setValue("appearance/mode", "light");
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection_, preferences);
    const auto screen = window.screen()->availableGeometry().size();
    const QSize wide(1520, qMin(900, screen.height() - 50));
    window.resize(wide);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto *nav = window.findChild<QListWidget *>("navigation");
    auto *heading = window.findChild<QLabel *>("heading");
    const auto initialHeadingSize = heading->font().pointSizeF();
    QCOMPARE(nav->iconSize(), QSize(20, 20));
    for (const auto &theme : {"light", "dark"}) {
        for (const auto &glyph : {"chevron", "chevron-up", "chevron-left", "chevron-right", "check"}) {
            const auto path = QString(":/cirnet/icons/%1-%2.svg").arg(glyph, theme);
            const auto pixmap = QIcon(path).pixmap(QSize(20, 20), 2.0);
            QVERIFY2(!pixmap.isNull(), qPrintable(path));
            QCOMPARE(pixmap.devicePixelRatio(), 2.0);
        }
    }

    nav->setCurrentRow(3);
    auto *records = window.findChild<QTableView *>("records");
    auto *document = window.findChild<QTextBrowser *>("detail");
    QTRY_COMPARE(records->model()->rowCount(), 2);
    window.findChild<QPushButton *>("related")->click();
    QTRY_VERIFY(document->toPlainText().contains("Requirements from test snapshot"));
    const auto markdown = document->document()->toMarkdown();
    QCOMPARE(document->document()->firstBlock().blockFormat().headingLevel(), 2);
    auto *header = records->horizontalHeader();
    const auto sortArrow = [header] {
        QStyleOptionHeader option;
        option.initFrom(header);
        option.rect = QRect(0, 0, header->sectionSize(0), header->height());
        option.orientation = Qt::Horizontal;
        option.sortIndicator = QStyleOptionHeader::SortDown;
        option.section = 0;
        return header->style()->subElementRect(QStyle::SE_HeaderArrow, &option, header);
    };
    records->sortByColumn(0, Qt::DescendingOrder);
    QVERIFY(sortArrow().isValid());
    QVERIFY(qAbs(sortArrow().center().y() - header->height() / 2) <= 1);
    QVERIFY(qAbs(header->sectionSize(0) - sortArrow().right() - 1 - 9) <= 1);
    const auto output = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    if (!output.isEmpty())
        QVERIFY(header->grab().save(QDir(output).filePath("sort-arrow-light.png")));

    nav->setCurrentRow(6);
    auto *log = window.findChild<QPlainTextEdit *>("verificationOutput");
    QVERIFY(log);
    nav->setCurrentRow(11);
    window.findChild<QToolButton *>("settingsAdvanced")->click();
    const auto choose = [&window](const char *name, int value) {
        auto *option = window.findChild<QComboBox *>(name);
        option->setCurrentIndex(option->findData(value));
    };
    choose("settingsTextSize", 14);
    choose("settingsDetailSize", 17);
    choose("settingsCodeSize", 15);
    QVERIFY(heading->font().pointSizeF() > initialHeadingSize);
    QCOMPARE(nav->font().pointSize(), 14);
    QCOMPARE(document->document()->defaultFont().pointSize(), 17);
    QCOMPARE(document->document()->firstBlock().blockFormat().headingLevel(), 2);
    QCOMPARE(document->document()->toMarkdown(), markdown);
    QCOMPARE(log->document()->defaultFont().pointSize(), 15);
    window.findChild<QAbstractButton *>("settingsDark")->click();
    nav->setCurrentRow(7);
    QList<QPlainTextEdit *> outputs = window.findChildren<QPlainTextEdit *>("verificationOutput");
    QCOMPARE(outputs.size(), 2);
    for (auto *view : outputs) QCOMPARE(view->document()->defaultFont().pointSize(), 15);

    nav->setCurrentRow(2);
    auto *editor = window.findChild<QWidget *>("planningWorkspace");
    QVERIFY(editor);
    const auto source = QDir(connection_.repository).filePath("scripts/development-plan.ps1");
    QVERIFY(QDir().mkpath(QFileInfo(source).absolutePath()));
    QFile planScript(source);
    QVERIFY(planScript.open(QIODevice::WriteOnly));
    planScript.close();
    editor->findChild<QPushButton *>("planReload")->click();
    auto *create = editor->findChild<QPushButton *>("planNew");
    QTRY_VERIFY(create->isEnabled());
    create->click();
    editor->findChild<QToolButton *>("planScopeDisclosure")->click();
    editor->findChild<QToolButton *>("planCriteriaDisclosure")->click();
    auto *criteria = editor->findChild<QTableWidget *>("planCriteria");
    auto *requirements = editor->findChild<QTableWidget *>("planRequirements");
    auto *scope = editor->findChild<QScrollArea *>("planEditorScroll");
    QVERIFY(criteria && requirements && scope);
    scope->ensureWidgetVisible(criteria, 0, 0);
    auto *columns = criteria->horizontalHeader();
    QTRY_COMPARE(columns->length(), criteria->viewport()->width());
    QTRY_COMPARE(requirements->horizontalHeader()->length(), requirements->viewport()->width());
    const int startingWidth = columns->sectionSize(1);
    const QPoint edge(columns->sectionViewportPosition(1) + startingWidth - 1, columns->height() / 2);
    const QPoint target = edge + QPoint(-44, 0);
    QTest::mousePress(columns->viewport(), Qt::LeftButton, Qt::NoModifier, edge);
    QTest::mouseMove(columns->viewport(), target);
    QTest::mouseRelease(columns->viewport(), Qt::LeftButton, Qt::NoModifier, target);
    QTRY_COMPARE(columns->length(), criteria->viewport()->width());
    const int customWidth = columns->sectionSize(1);
    QVERIFY(customWidth < startingWidth);
    const QString widthKey = "workspace/columns/planCriteria";
    QCOMPARE(preferences.value(widthKey).toList().value(1).toInt(), customWidth);
    const auto originalViewport = criteria->viewport()->width();
    const auto originalSize = window.size();
    window.resize(originalSize.width() - 70, originalSize.height());
    QTRY_VERIFY(criteria->viewport()->width() < originalViewport);
    QTRY_COMPARE(columns->length(), criteria->viewport()->width());
    QCOMPARE(columns->sectionSize(1), customWidth);
    window.resize(originalSize);
    QTRY_COMPARE(criteria->viewport()->width(), originalViewport);
    QTRY_COMPARE(columns->length(), criteria->viewport()->width());
    scope->ensureWidgetVisible(criteria, 0, 0);
    if (!output.isEmpty())
        QVERIFY(window.grab().save(QDir(output).filePath("planning-fill-dark.png")));

    window.close();
    QSettings saved(preferences.fileName(), QSettings::IniFormat);
    Dashboard reopened(connection_, saved);
    reopened.resize(wide);
    reopened.show();
    reopened.findChild<QListWidget *>("navigation")->setCurrentRow(2);
    auto *newEditor = reopened.findChild<QWidget *>("planningWorkspace");
    QVERIFY(newEditor);
    auto *reopenCreate = newEditor->findChild<QPushButton *>("planNew");
    QTRY_VERIFY(reopenCreate->isEnabled());
    reopenCreate->click();
    newEditor->findChild<QToolButton *>("planCriteriaDisclosure")->click();
    auto *reopenedCriteria = newEditor->findChild<QTableWidget *>("planCriteria");
    QVERIFY(reopenedCriteria);
    QTRY_COMPARE(reopenedCriteria->columnWidth(1), customWidth);
    reopened.findChild<QListWidget *>("navigation")->setCurrentRow(3);
    auto *newDocument = reopened.findChild<QTextBrowser *>("detail");
    auto *newRecords = reopened.findChild<QTableView *>("records");
    QTRY_COMPARE(newRecords->model()->rowCount(), 2);
    reopened.findChild<QPushButton *>("related")->click();
    QTRY_VERIFY(newDocument->toPlainText().contains("Requirements from test snapshot"));
    QCOMPARE(newDocument->document()->defaultFont().pointSize(), 17);
    QCOMPARE(newDocument->document()->firstBlock().blockFormat().headingLevel(), 2);
    if (!output.isEmpty())
        QVERIFY(newRecords->horizontalHeader()->grab().save(QDir(output).filePath("sort-arrow-dark.png")));
}

void DashboardTest::workspaceSettingsAndResize()
{
    QSettings preferences(root_.filePath("first-launch.ini"), QSettings::IniFormat);
    Dashboard window({}, preferences);
    window.show();
    auto *navigation = window.findChild<QListWidget *>("navigation");
    QCOMPARE(navigation->currentRow(), 0);
    auto *configure = window.findChild<QPushButton *>("configureWorkspace");
    QVERIFY(configure && configure->isVisible());
    configure->click();
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const QStringList pickers{"workspaceBrowseRepository", "workspaceBrowseEngine",
                              "workspaceBrowsePowerShell", "workspaceBrowseProfile"};
    for (const auto &picker : pickers) {
        bool opened = false;
        QTimer::singleShot(50, &window, [&opened] {
            if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                opened = true;
                dialog->reject();
            }
        });
        auto *button = window.findChild<QPushButton *>(picker);
        QVERIFY(button);
        button->click();
        QVERIFY2(opened, qPrintable(picker));
    }
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, false);
    auto *suggest = window.findChild<QPushButton *>("workspaceUseSuggestions");
    QVERIFY(suggest);
    if (suggest->isEnabled())
        suggest->click();
    QCOMPARE(navigation->currentRow(), 11);

    auto *repo = window.findChild<QLineEdit *>("workspaceRepository");
    QVERIFY(!window.findChild<QPushButton *>("settingsApply"));
    repo->setText("https://invalid.example/");
    QTest::keyClick(repo, Qt::Key_Return);
    QTRY_VERIFY(window.findChild<QLabel *>("workspaceStatus")->text().contains("existing local CIRNET Testing"));
    QVERIFY(!preferences.contains("repository"));
    for (const auto &name : {"workspaceRevision", "workspaceEngine", "workspacePowerShell", "workspaceProfile"})
        window.findChild<QLineEdit *>(name)->clear();
    window.findChild<QPushButton *>("settingsDark")->click();
    window.findChild<QComboBox *>("settingsLanguage")->setCurrentIndex(1);
    auto *size = window.findChild<QComboBox *>("settingsTextSize");
    size->setCurrentIndex(size->findData(11));
    window.findChild<QCheckBox *>("settingsAutoRefresh")->setChecked(false);
    QVERIFY(!preferences.contains("repository"));
    QCOMPARE(repo->text(), "https://invalid.example/");
    QCOMPARE(preferences.value("light").toBool(), false);
    QCOMPARE(preferences.value("vietnamese").toBool(), true);
    QCOMPARE(preferences.value("fontSize").toInt(), 11);
    QCOMPARE(preferences.value("autoRefresh").toBool(), false);
    const QSettings reopened(preferences.fileName(), QSettings::IniFormat);
    QCOMPARE(reopened.value("vietnamese").toBool(), true);
    QCOMPARE(reopened.value("fontSize").toInt(), 11);
    QVERIFY(!reopened.contains("repository"));
    QCOMPARE(window.findChild<QLabel *>("heading")->text(), QString::fromUtf8("Cài đặt"));

    window.resize(770, 550);
    QCoreApplication::processEvents();
    QVERIFY(window.width() <= 800);
    auto *scroller = window.findChild<QScrollArea *>("settingsScroll");
    QVERIFY(scroller);
    QVERIFY(scroller->widget()->minimumWidth() <= scroller->viewport()->width());
    auto *bar = scroller->verticalScrollBar();
    QTRY_VERIFY(bar->isVisible() && bar->maximum() > 0);
    bar->setValue(0);
    const auto thumbRect = [bar] {
        QStyleOptionSlider option;
        option.initFrom(bar);
        option.orientation = Qt::Vertical;
        option.minimum = bar->minimum();
        option.maximum = bar->maximum();
        option.pageStep = bar->pageStep();
        option.sliderPosition = bar->sliderPosition();
        option.sliderValue = bar->value();
        return bar->style()->subControlRect(QStyle::CC_ScrollBar, &option, QStyle::SC_ScrollBarSlider, bar);
    };
    const auto paintedThumbWidth = [&] {
        const auto image = bar->grab().toImage();
        const int y = qBound(0, qRound(thumbRect().center().y() * image.devicePixelRatio()), image.height() - 1);
        const auto fill = image.pixel(image.width() / 2, y);
        int width = 0;
        for (int x = 0; x < image.width(); ++x)
            if (image.pixel(x, y) == fill) ++width;
        return width;
    };
    const QPoint outside(20, scroller->viewport()->height() / 2);
    QTest::mouseMove(scroller->viewport(), outside);
    const int restingWidth = paintedThumbWidth();
    const auto thumbCenter = thumbRect().center();
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, thumbCenter);
    QVERIFY(bar->isSliderDown());
    QVERIFY(paintedThumbWidth() > restingWidth);
    const QPoint target(thumbCenter.x(), bar->height() - 1);
    QMouseEvent drag(QEvent::MouseMove, target, bar->mapToGlobal(target),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(bar, &drag);
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, target);
    QVERIFY(!bar->isSliderDown() && bar->value() > 0);
    QTest::mouseMove(scroller->viewport(), outside);
    QTRY_COMPARE(paintedThumbWidth(), restingWidth);
    navigation->setCurrentRow(0);
    QVERIFY(window.findChild<QPushButton *>("configureWorkspace")->isVisible());
}

void DashboardTest::backgroundPreloadAndRefresh()
{
    const QDir checkout(connection_.repository);
    QVERIFY(checkout.mkpath("scripts"));
    for (const auto *name : {"scripts/development-plan.ps1", "scripts/run-verification.ps1", "trace-background"}) {
        QFile marker(checkout.filePath(name));
        QVERIFY(marker.open(QIODevice::WriteOnly));
    }
    const auto trace = checkout.filePath("background-requests.log");
    QFile::remove(trace);
    QFile::remove(checkout.filePath("finish-live-test"));
    const auto cleanup = qScopeGuard([&] {
        QFile::remove(checkout.filePath("trace-background"));
        QFile::remove(checkout.filePath("finish-live-test"));
    });
    const auto requests = [&trace] {
        QFile log(trace);
        return log.open(QIODevice::ReadOnly) ? log.readAll() : QByteArray{};
    };
    QSettings preferences(root_.filePath("background.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", true);
    Dashboard window(connection_, preferences);
    window.resize(1180, 770);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *nav = window.findChild<QListWidget *>("navigation");
    QVERIFY(nav);
    QVERIFY(window.findChild<QScrollArea *>("developmentOverviewScroll"));
    nav->setCurrentRow(11);
    QTRY_VERIFY_WITH_TIMEOUT(requests().contains("query:Continuity"), 12000);
    QTRY_VERIFY(requests().count("action:List\n") >= 2);
    auto *preload = window.findChild<QTimer *>("workspacePreloadQueue");
    QVERIFY(preload);
    QTRY_VERIFY(!preload->isActive());
    auto *testing = window.findChild<QWidget *>("testingWorkspace");
    auto *benchmark = window.findChild<QWidget *>("benchmarkWorkspace");
    auto *reports = window.findChild<QWidget *>("reportLibrary");
    QVERIFY(testing && benchmark && reports);
    const auto *testChoice = testing->findChild<QComboBox *>("verificationCapability");
    const auto *benchmarkChoice = benchmark->findChild<QComboBox *>("verificationCapability");
    auto *testHistory = testing->findChild<QTableWidget *>("testingReportsTable");
    auto *benchmarkHistory = benchmark->findChild<QComboBox *>("verificationHistoryRun");
    QTRY_COMPARE(testChoice->currentData().toString(), "background-test");
    QTRY_COMPARE(benchmarkChoice->currentData().toString(), "background-benchmark");
    QVERIFY(testHistory);
    QCOMPARE(testHistory->rowCount(), 1);
    QVERIFY(!testHistory->currentItem() && !benchmarkHistory->currentData().toString().isEmpty());
    QCOMPARE(requests().count("action:History\n"), 1);
    QCOMPARE(requests().count("action:Discover\n"), 1);
    nav->setCurrentRow(6);
    testing->findChild<QTabWidget *>("testingWorkspaceTabs")->setCurrentIndex(1);
    QCOMPARE(testHistory->item(0, 1)->text(), "Running");
    testHistory->selectRow(0);
    QVERIFY(testHistory->currentItem());
    auto *exportReport = testing->findChild<QPushButton *>("verificationExport");
    QVERIFY(exportReport && !exportReport->isEnabled());
    const auto savedId = testHistory->currentItem()->data(Qt::UserRole).toString();
    QCOMPARE(savedId, QString(32, 'd'));
    nav->setCurrentRow(7);
    nav->setCurrentRow(8);
    QVERIFY(!reports->findChild<QLabel *>("activityState")->text().isEmpty());
    nav->setCurrentRow(6);
    QVERIFY(testHistory->currentItem());
    QCOMPARE(testHistory->currentItem()->data(Qt::UserRole).toString(), savedId);
    QCOMPARE(requests().count("action:History\n"), 1);

    QFile finished(checkout.filePath("finish-live-test"));
    QVERIFY(finished.open(QIODevice::WriteOnly));
    finished.close();
    auto *timer = window.findChild<QTimer *>("workspaceBackgroundRefresh");
    QVERIFY(timer && timer->isActive());
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout"));
    QTRY_VERIFY_WITH_TIMEOUT(testHistory->item(0, 1) && testHistory->item(0, 1)->text() == "PASS", 10000);
    QVERIFY(exportReport->isEnabled());
    QVERIFY(testHistory->currentItem());
    QCOMPARE(testHistory->currentItem()->data(Qt::UserRole).toString(), savedId);
    QCOMPARE(requests().count("action:History\n"), 2);
    QCOMPARE(requests().count("action:Discover\n"), 1);
}


void DashboardTest::loadingPolicyMeasurement()
{
    const QDir checkout(connection_.repository);
    QVERIFY(checkout.mkpath("scripts"));
    const QStringList markers{"trace-background", "slow-background-continuity"};
    for (const auto &name : QStringList{"scripts/development-plan.ps1", "scripts/run-verification.ps1"} + markers) {
        QFile marker(checkout.filePath(name));
        QVERIFY(marker.open(QIODevice::WriteOnly));
    }
    const auto trace = checkout.filePath("background-requests.log");
    QFile::remove(trace);
    const auto cleanup = qScopeGuard([&] {
        for (const auto &name : markers) QFile::remove(checkout.filePath(name));
    });
    const auto requests = [&trace] {
        QFile log(trace);
        return log.open(QIODevice::ReadOnly) ? log.readAll() : QByteArray{};
    };
    QSettings preferences(root_.filePath("loading-policy.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", true);
    Dashboard window(connection_, preferences);
    window.show();
    auto *nav = window.findChild<QListWidget *>("navigation");
    auto *indicator = window.findChild<QWidget *>("workspaceLoadingBar");
    auto *timer = window.findChild<QTimer *>("workspaceBackgroundRefresh");
    auto *records = window.findChild<QTableView *>("records");
    QVERIFY(nav && indicator && timer && records);
    nav->setCurrentRow(11);
    QTRY_VERIFY_WITH_TIMEOUT(requests().contains("query:Continuity\n"), 12000);
    QTest::qWait(300);
    const bool backgroundIndicator = indicator->isVisible();

    QElapsedTimer navigation;
    navigation.start();
    nav->setCurrentRow(3);
    QTRY_VERIFY_WITH_TIMEOUT(records->model()->rowCount() > 0, 6000);
    const auto ready = navigation.elapsed();
    QTRY_VERIFY(!requests().contains("query:Overview\n"));
    QTRY_VERIFY(requests().count("action:List\n") >= 2);
    const auto *preload = window.findChild<QTimer *>("workspacePreloadQueue");
    QVERIFY(preload);
    QTRY_VERIFY(!preload->isActive());
    const int originalLists = requests().count("action:List\n");
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout"));
    QTest::qWait(2400);
    const int repeatedLists = requests().count("action:List\n") - originalLists;
    const int taskReads = requests().count("query:Tasks\n");
    qInfo() << "Loading measurement: background bar" << backgroundIndicator << "foreground data ready (ms)" << ready
            << "additional planning reads with fresh cache" << repeatedLists << "Tasks reads" << taskReads;
    QCOMPARE(taskReads, 1);
    if (!qEnvironmentVariableIsSet("CIRNET_LOADING_BASELINE")) {
        QVERIFY(!backgroundIndicator);
        QVERIFY(ready < 1000);
        QCOMPARE(repeatedLists, 0);

        nav->setCurrentRow(11);
        auto *automatic = window.findChild<QCheckBox *>("settingsAutoRefresh");
        QVERIFY(automatic && automatic->isChecked());
        automatic->setChecked(false);
        QVERIFY(!timer->isActive());
        const auto beforeDisabledRefresh = requests().size();
        QVERIFY(QMetaObject::invokeMethod(timer, "timeout"));
        QTest::qWait(400);
        QCOMPARE(requests().size(), beforeDisabledRefresh);
    }
}

void DashboardTest::storageLoadingStates_data()
{
    QTest::addColumn<bool>("dark");
    QTest::newRow("light") << false;
    QTest::newRow("dark") << true;
}

void DashboardTest::storageLoadingStates()
{
    QFETCH(bool, dark);
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    auto connection = connection_;
    connection.repository = fixture.path();
    QVERIFY(QDir(fixture.path()).mkpath(".git"));
    QVERIFY(QDir(fixture.path()).mkpath("scripts/continuity"));
    QVERIFY(QDir(fixture.path()).mkpath("desktop"));
    const auto put = [&](const QString &name) {
        QFile file(fixture.filePath(name));
        return file.open(QIODevice::WriteOnly);
    };
    const auto state = [](const QLabel *label) { return label->property("statusState").toString(); };
    QVERIFY(put("scripts/continuity/storage.ps1"));
    QVERIFY(put("desktop/read-core.ps1"));
    QVERIFY(put("hold-storage-Inspect"));
    QVERIFY(put("hold-storage-Configure"));
    QVERIFY(put("hold-storage-List"));
    QSettings preferences(fixture.filePath("dashboard.ini"), QSettings::IniFormat);
    preferences.setValue("appearance/mode", dark ? "dark" : "light");
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection, preferences);
    window.resize(1024, 740);
    window.show();
    window.findChild<QListWidget *>("navigation")->setCurrentRow(11);
    auto *manage = window.findChild<QPushButton *>("manageStorage");
    QVERIFY(manage);
    manage->click();
    QPointer<QDialog> dialog = window.findChild<QDialog *>("storageManager");
    QVERIFY(dialog);
    auto *tabs = dialog->findChild<QTabWidget *>("storageTabs");
    auto *general = dialog->findChild<QLabel *>("storageGeneralStatus");
    auto *repositories = dialog->findChild<QLabel *>("storageRepositoryStatus");
    auto *catalog = dialog->findChild<QLabel *>("storageCatalogStatus");
    auto *search = dialog->findChild<QLineEdit *>("storageSearch");
    auto *root = dialog->findChild<QLineEdit *>("storageRoot");
    auto *refresh = dialog->findChild<QPushButton *>("storageInspect");
    auto *validate = dialog->findChild<QPushButton *>("storageValidate");
    auto *save = dialog->findChild<QPushButton *>("storageSave");
    auto *reload = dialog->findChild<QPushButton *>("storageReloadItems");
    auto *table = dialog->findChild<QTableWidget *>("storageRepositories");
    QVERIFY(tabs && general && repositories && catalog && search && root && refresh && validate && save && reload && table);
    const auto calls = [&] {
        QFile log(fixture.filePath("storage-calls.log"));
        return log.open(QIODevice::ReadOnly) ? log.readAll() : QByteArray{};
    };
    QTRY_COMPARE(state(general), QString("loading"));
    QVERIFY(!root->isEnabled());
    const auto captures = qEnvironmentVariable("CIRNET_DASHBOARD_STORAGE_LOADING_CAPTURES");
    const auto capture = [&](const QString &page) {
        if (captures.isEmpty()) return true;
        return dialog->grab().save(QDir(captures).filePath(page + (dark ? "-dark.png" : "-light.png")));
    };
    if (!captures.isEmpty()) {
        auto *structure = dialog->findChild<QPlainTextEdit *>("storageStructure");
        QVERIFY(structure);
        QTRY_VERIFY(structure->viewport()->findChild<QWidget *>("dashboardLoadingPlaceholder")->isVisible());
        QVERIFY(capture("general-loading"));
    }
    tabs->setCurrentIndex(1);
    QTRY_VERIFY(table->viewport()->findChild<QWidget *>("dashboardLoadingPlaceholder")->isVisible());
    const auto tabArrows = tabs->tabBar()->findChildren<QToolButton *>();
    QVERIFY(std::none_of(tabArrows.begin(), tabArrows.end(), [](QToolButton *arrow) { return arrow->isVisible(); }));
    QVERIFY(capture("repositories-loading"));
    QVERIFY(search->isEnabled() && !refresh->isEnabled());
    const auto tableGeometry = table->geometry();
    const auto statusGeometry = repositories->geometry();
    tabs->setCurrentIndex(2);
    QCOMPARE(state(catalog), QString("loading"));
    tabs->setCurrentIndex(1);
    QVERIFY(QFile::remove(fixture.filePath("hold-storage-Inspect")));
    QTRY_COMPARE(state(repositories), QString("success"));
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->geometry(), tableGeometry);
    QCOMPARE(repositories->geometry(), statusGeometry);
    QVERIFY(!table->viewport()->findChild<QWidget *>("dashboardLoadingPlaceholder")->isVisible());

    tabs->setCurrentIndex(0);
    QVERIFY(validate->isEnabled());
    validate->click();
    QTRY_VERIFY(calls().contains("Configure\n"));
    QCOMPARE(state(general), QString("loading"));
    tabs->setCurrentIndex(2);
    QTRY_VERIFY(calls().contains("List\n"));
    QVERIFY(!reload->isEnabled());
    if (!captures.isEmpty()) {
        const auto placeholders = dialog->findChild<QPlainTextEdit *>("storageDetails")->viewport()
            ->findChildren<QWidget *>("dashboardLoadingPlaceholder");
        QTRY_VERIFY(std::any_of(placeholders.begin(), placeholders.end(), [](QWidget *widget) { return widget->isVisible(); }));
        QVERIFY(capture("lifecycle-loading"));
    }
    reload->click();
    QCOMPARE(calls().count("List\n"), 1);
    QVERIFY(QFile::remove(fixture.filePath("hold-storage-Configure")));
    QTRY_COMPARE(state(general), QString("success"));
    QCOMPARE(state(catalog), QString("loading"));
    QVERIFY(!save->isEnabled());
    QVERIFY(put("fail-storage-List"));
    QVERIFY(QFile::remove(fixture.filePath("hold-storage-List")));
    QTRY_COMPARE(state(catalog), QString("error"));
    QVERIFY(catalog->text().contains("Fixture storage error."));
    QVERIFY(reload->isEnabled() && save->isEnabled());
    QCOMPARE(calls().count("List\n"), 1);
    QVERIFY(QFile::remove(fixture.filePath("fail-storage-List")));
    reload->click();
    QTRY_COMPARE(state(catalog), QString("empty"));
    QCOMPARE(calls().count("List\n"), 2);

    tabs->setCurrentIndex(1);
    QVERIFY(put("hold-storage-Inspect"));
    refresh->click();
    QTRY_COMPARE(calls().count("Inspect\n"), 2);
    QVERIFY(search->isEnabled());
    search->setText("missing");
    QTRY_COMPARE(table->rowCount(), 0);
    QCOMPARE(state(repositories), QString("loading"));
    dialog->reject();
    QTRY_VERIFY(!dialog);
}

void DashboardTest::storagePreflightDeadline()
{
    DashboardCommand request;
    request.timeoutMs = 30;
    request.preflight = [] {
        QThread::msleep(300);
        return QString{};
    };
    DashboardProcess process(std::move(request), this);
    QSignalSpy completed(&process, &DashboardProcess::completed);
    QTRY_COMPARE(completed.size(), 1);
    const auto answer = qvariant_cast<DashboardCommandResult>(completed.constFirst().constFirst());
    QCOMPARE(answer.failure, DashboardCommandResult::Failure::TimedOut);
    QTest::qWait(320);
    QCOMPARE(completed.size(), 1);
}

void DashboardTest::adaptiveColumnWidths()
{
    const auto preferencesFile = root_.filePath("adaptive-columns.ini");
    const QString key = "test/adaptiveColumns";
    QSettings preferences(preferencesFile, QSettings::IniFormat);
    const auto setup = [&](QTableWidget &table, QSettings &settings, int width) {
        table.resize(width, 260);
        table.setHorizontalHeaderLabels({"Fixed", "Label", "Detail"});
        table.setWordWrap(false);
        table.verticalHeader()->hide();
        new DashboardColumns(&table, settings, key, {96, 96, 96});
        table.show();
    };
    {
        QTableWidget table(1, 3);
        const QString longText = QStringLiteral("Repository with a much longer display name").repeated(2);
        const int textWidth = table.fontMetrics().horizontalAdvance(longText);
        table.setItem(0, 1, new QTableWidgetItem(longText));
        setup(table, preferences, textWidth + 520);
        const auto fitsViewport = [&] { return table.horizontalHeader()->length() == table.viewport()->width(); };
        QTRY_VERIFY(fitsViewport());
        QVERIFY(table.columnWidth(1) >= textWidth);
        QVERIFY(table.columnWidth(1) > table.columnWidth(0));
        table.resize(textWidth + 270, table.height());
        QTRY_VERIFY(fitsViewport());
        QVERIFY(table.columnWidth(1) >= textWidth);

        table.item(0, 1)->setText("Short");
        table.insertRow(1);
        table.setItem(1, 2, new QTableWidgetItem(longText));
        QTRY_VERIFY(table.columnWidth(2) >= textWidth && table.columnWidth(2) > table.columnWidth(1));
        QVERIFY(fitsViewport());
        table.removeRow(1);
        QTRY_VERIFY(table.columnWidth(2) < textWidth);
        QVERIFY(fitsViewport());
        QVERIFY(!preferences.contains(key));
    }

    int pickedWidth = 0;
    {
        // Widths saved before the adaptive layout was introduced.
        preferences.setValue(key, QVariantList{92, 116, 144});
        QTableWidget table(1, 3);
        setup(table, preferences, 820);
        auto *header = table.horizontalHeader();
        QTRY_COMPARE(header->length(), table.viewport()->width());
        QCOMPARE(table.columnWidth(0), 92);
        QCOMPARE(table.columnWidth(1), 116);
        QVERIFY(table.columnWidth(2) > 144);

        auto *surface = header->viewport();
        const QPoint from(surface->width() - 1, surface->height() / 2);
        const QPoint to = from - QPoint(58, 0);
        const auto mouse = [surface](QEvent::Type type, const QPoint &at,
                                     Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent event(type, QPointF(at), QPointF(surface->mapToGlobal(at)), button, buttons, Qt::NoModifier);
            QApplication::sendEvent(surface, &event);
        };
        pickedWidth = table.columnWidth(2) - 58;
        mouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        mouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        QTRY_COMPARE(header->length(), table.viewport()->width());
        QCOMPARE(table.columnWidth(2), pickedWidth);
        QCOMPARE(preferences.value(key).toList(), (QVariantList{92, 116, pickedWidth}));
    }
    preferences.sync();
    QSettings reopened(preferencesFile, QSettings::IniFormat);
    QTableWidget table(1, 3);
    setup(table, reopened, 1000);
    auto *header = table.horizontalHeader();
    QTRY_COMPARE(header->length(), table.viewport()->width());
    QCOMPARE(table.columnWidth(0), 92);
    QCOMPARE(table.columnWidth(2), pickedWidth);
    table.hideColumn(1);
    QTRY_COMPARE(header->length(), table.viewport()->width());
    QCOMPARE(table.columnWidth(2), pickedWidth);
    table.resize(350, table.height());
    QTRY_COMPARE(table.columnWidth(0), 92);
    QVERIFY(table.horizontalScrollBar()->maximum() > 0);
    QCOMPARE(table.columnWidth(2), pickedWidth);
}

void DashboardTest::sharedColumnResizing_data()
{
    QTest::addColumn<bool>("dark");
    QTest::newRow("en-light") << false;
    QTest::newRow("vi-dark") << true;
}

void DashboardTest::sharedColumnResizing()
{
    QFETCH(bool, dark);
    QSettings preferences(root_.filePath("shared-columns.ini"), QSettings::IniFormat);
    const QString key = "test/sharedColumns";
    preferences.remove(key);
    preferences.setValue("vietnamese", dark);
    QPalette colors = QApplication::palette();
    const QColor accent(dark ? "#76b8ff" : "#135ec0");
    colors.setColor(QPalette::Highlight, accent);
    if (dark) {
        colors.setColor(QPalette::Window, QColor("#172535"));
        colors.setColor(QPalette::Button, QColor("#1e3147"));
        colors.setColor(QPalette::Base, QColor("#172535"));
        colors.setColor(QPalette::AlternateBase, QColor("#1e3147"));
        colors.setColor(QPalette::Text, QColor("#e3edf8"));
        colors.setColor(QPalette::WindowText, QColor("#e3edf8"));
        colors.setColor(QPalette::ButtonText, QColor("#e3edf8"));
    }
    int manualWidth = 0;
    const auto mouse = [](QWidget *widget, QEvent::Type type, const QPoint &point,
                          Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent event(type, QPointF(point), QPointF(widget->mapToGlobal(point)), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(widget, &event);
    };
    const auto setup = [&](QTableWidget &table, const QString &settingsKey) {
        table.resize(760, 375);
        table.setPalette(colors);
        table.setAlternatingRowColors(true);
        table.setHorizontalHeaderLabels(dark ? QStringList{"Nhiệm vụ", "Tiến độ", "Kho mã", "Phiên bản"}
                                             : QStringList{"Task", "Progress", "Repository", "Revision"});
        table.setItem(0, 0, new QTableWidgetItem("A much longer task title for content fitting"));
        table.setItem(1, 1, new QTableWidgetItem("Editable cell"));
        table.setEditTriggers(QAbstractItemView::DoubleClicked);
        table.setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        table.horizontalHeader()->setSectionsMovable(true);
        new DashboardColumns(&table, preferences, settingsKey, {200, 170, 185, 170});
        table.show();
    };
    {
        QTableWidget table(18, 4);
        setup(table, key);
        auto *header = table.horizontalHeader();
        auto *viewport = table.viewport();
        auto *columns = table.findChild<DashboardColumns *>();
        QVERIFY(columns);
        QTRY_VERIFY(header->sectionSize(0) >= 185);
        QTRY_COMPARE(header->length(), viewport->width());
        const auto captureDirectory = qEnvironmentVariable("CIRNET_TABLE_CAPTURE_DIR");
        const auto edge = [&](int column) {
            return header->sectionViewportPosition(column) + header->sectionSize(column) - 1;
        };
        const auto verifyDivider = [&](int column, const QString &captureName = {}) {
            const QPixmap screenshot = table.grab();
            const QImage image = screenshot.toImage();
            const qreal scale = screenshot.devicePixelRatio();
            const int x = qFloor((viewport->mapTo(&table, QPoint(edge(column), 0)).x() + 0.5) * scale);
            const int top = header->viewport()->mapTo(&table, QPoint(0, 0)).y();
            const int bottom = viewport->mapTo(&table, QPoint(0, viewport->height())).y();
            for (int y = qCeil(top * scale); y < qFloor(bottom * scale); ++y)
                QCOMPARE(image.pixelColor(x, y), accent);
            if (!captureDirectory.isEmpty() && !captureName.isEmpty())
                QVERIFY(screenshot.save(QDir(captureDirectory).filePath(captureName)));
        };
        table.setCurrentCell(1, 1);
        const int previous = header->sectionSize(0);
        const QPoint from(edge(0), viewport->height() - 24);
        mouse(viewport, QEvent::MouseMove, from, Qt::NoButton, Qt::NoButton);
        QTRY_COMPARE(viewport->cursor().shape(), Qt::SplitHCursor);
        auto *guide = table.findChild<QWidget *>("dashboardColumnGuide");
        QTRY_VERIFY(guide && guide->isVisible());
        verifyDivider(0);
        mouse(viewport, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        verifyDivider(0);
        mouse(viewport, QEvent::MouseButtonRelease, from, Qt::LeftButton, Qt::NoButton);
        verifyDivider(0, dark ? "body-resize-vi-dark.png" : "body-resize-en-light.png");
        mouse(viewport, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        mouse(viewport, QEvent::MouseMove, from + QPoint(58, 0), Qt::NoButton, Qt::LeftButton);
        verifyDivider(0);
        mouse(viewport, QEvent::MouseButtonRelease, from + QPoint(58, 0), Qt::LeftButton, Qt::NoButton);
        QTRY_COMPARE(header->sectionSize(0), previous + 58);
        QCOMPARE(table.currentRow(), 1);
        QCOMPARE(table.currentColumn(), 1);
        QCOMPARE(preferences.value(key).toList().at(0).toInt(), previous + 58);
        table.hideColumn(1);
        header->moveSection(header->visualIndex(0), 2);
        table.resize(310, 330);
        QTRY_VERIFY(table.horizontalScrollBar()->maximum() > 0);
        table.horizontalScrollBar()->setValue(table.horizontalScrollBar()->maximum());
        QTRY_VERIFY(edge(0) > 0 && edge(0) < viewport->width());
        const auto narrowWidth = header->sectionSize(0);
        const QPoint scrolled(edge(0), 34);
        mouse(viewport, QEvent::MouseButtonDblClick, scrolled, Qt::LeftButton, Qt::LeftButton);
        QTRY_VERIFY(header->sectionSize(0) != narrowWidth);
        QVERIFY(header->sectionSize(0) >= table.fontMetrics().horizontalAdvance(table.item(0, 0)->text()));
        QVERIFY(table.isColumnHidden(1));
        table.resize(760, 375);
        QTRY_VERIFY(edge(0) > 0 && edge(0) < header->viewport()->width());
        const int beforeHeaderDrag = header->sectionSize(0);
        const QPoint headerEdge(edge(0), header->height() / 2);
        QVERIFY(headerEdge.x() > 0 && headerEdge.x() < header->viewport()->width());
        mouse(header->viewport(), QEvent::MouseMove, headerEdge, Qt::NoButton, Qt::NoButton);
        verifyDivider(0);
        mouse(header->viewport(), QEvent::MouseButtonPress, headerEdge, Qt::LeftButton, Qt::LeftButton);
        verifyDivider(0);
        mouse(header->viewport(), QEvent::MouseButtonRelease, headerEdge, Qt::LeftButton, Qt::NoButton);
        verifyDivider(0, dark ? "header-resize-vi-dark.png" : "header-resize-en-light.png");
        mouse(header->viewport(), QEvent::MouseButtonPress, headerEdge, Qt::LeftButton, Qt::LeftButton);
        mouse(header->viewport(), QEvent::MouseMove, headerEdge + QPoint(-26, 0), Qt::NoButton, Qt::LeftButton);
        verifyDivider(0);
        mouse(header->viewport(), QEvent::MouseButtonRelease, headerEdge + QPoint(-26, 0), Qt::LeftButton, Qt::NoButton);
        QTRY_VERIFY(header->sectionSize(0) < beforeHeaderDrag);
        manualWidth = header->sectionSize(0);
        QCOMPARE(preferences.value(key).toList().at(0).toInt(), manualWidth);
        mouse(header->viewport(), QEvent::MouseMove, QPoint(edge(0) - 12, headerEdge.y()), Qt::NoButton, Qt::NoButton);
        QVERIFY(!guide->isVisible());
    }
    {
        QTableWidget table(4, 4);
        const auto shortKey = key + "/short";
        preferences.remove(shortKey);
        setup(table, shortKey);
        auto *header = table.horizontalHeader();
        auto *body = table.viewport();
        auto *guide = table.findChild<QWidget *>("dashboardColumnGuide");
        QVERIFY(guide);
        QTRY_COMPARE(header->length(), body->width());
        const int x = header->sectionSize(0) - 1;
        const QPoint headerPoint(x, header->height() / 2);
        const int bodyTop = body->mapTo(&table, QPoint()).y();
        const auto rowEnd = [&](int row) {
            return table.rowViewportPosition(row) + table.rowHeight(row);
        };
        QVERIFY(rowEnd(3) + 24 < body->height());
        mouse(header->viewport(), QEvent::MouseMove, headerPoint, Qt::NoButton, Qt::NoButton);
        QVERIFY(guide->isVisible());
        QCOMPARE(guide->geometry().bottom() + 1, bodyTop + rowEnd(3));
        const auto captureDirectory = qEnvironmentVariable("CIRNET_TABLE_CAPTURE_DIR");
        if (!captureDirectory.isEmpty()) {
            const auto capture = dark ? "short-table-vi-dark.png" : "short-table-en-light.png";
            QVERIFY(table.grab().save(QDir(captureDirectory).filePath(capture)));
        }

        table.setRowHeight(3, table.rowHeight(3) + 8);
        QTRY_COMPARE(guide->geometry().bottom() + 1, bodyTop + rowEnd(3));
        table.hideRow(3);
        QTRY_COMPARE(guide->geometry().bottom() + 1, bodyTop + rowEnd(2));
        table.showRow(3);
        QTRY_COMPARE(guide->geometry().bottom() + 1, bodyTop + rowEnd(3));

        const QPoint rowPoint(x, rowEnd(2) + 2);
        const QPoint blankPoint(x, rowEnd(3) + 12);
        mouse(body, QEvent::MouseMove, blankPoint, Qt::NoButton, Qt::NoButton);
        QVERIFY(!guide->isVisible());
        QVERIFY(body->cursor().shape() != Qt::SplitHCursor);
        mouse(body, QEvent::MouseMove, rowPoint, Qt::NoButton, Qt::NoButton);
        QVERIFY(guide->isVisible());
        const int width = table.columnWidth(0);
        mouse(body, QEvent::MouseButtonPress, rowPoint, Qt::LeftButton, Qt::LeftButton);
        mouse(body, QEvent::MouseMove, blankPoint + QPoint(20, 0), Qt::NoButton, Qt::LeftButton);
        QVERIFY(guide->isVisible());
        QCOMPARE(guide->geometry().bottom() + 1, bodyTop + rowEnd(3));
        mouse(body, QEvent::MouseButtonRelease, blankPoint + QPoint(20, 0), Qt::LeftButton, Qt::NoButton);
        QCOMPARE(table.columnWidth(0), width + 20);
        QVERIFY(!guide->isVisible());

        const int resizedEdge = table.columnWidth(0) - 1;
        mouse(body, QEvent::MouseMove, QPoint(resizedEdge, rowPoint.y()), Qt::NoButton, Qt::NoButton);
        QVERIFY(guide->isVisible());
        table.setRowCount(3);
        QTRY_VERIFY(!guide->isVisible());
        QCOMPARE(body->cursor().shape(), Qt::ArrowCursor);
        mouse(header->viewport(), QEvent::MouseMove, QPoint(resizedEdge, headerPoint.y()), Qt::NoButton, Qt::NoButton);
        table.setRowCount(0);
        QTRY_COMPARE(guide->geometry().bottom() + 1, bodyTop);
        QVERIFY(guide->isVisible());
        table.setRowCount(4);
        QTRY_COMPARE(guide->geometry().bottom() + 1, bodyTop + rowEnd(3));
    }
    QTableWidget table(18, 4);
    setup(table, key);
    QTRY_COMPARE(table.columnWidth(0), manualWidth);
    auto *columns = table.findChild<DashboardColumns *>();
    table.hideColumn(2);
    table.horizontalHeader()->moveSection(0, 1);
    QMenu menu;
    columns->addSizingActions(menu);
    QCOMPARE(menu.actions().size(), 2);
    menu.actions().first()->trigger();
    QTRY_VERIFY(table.columnWidth(0) >= table.fontMetrics().horizontalAdvance(table.item(0, 0)->text()));
    menu.actions().last()->trigger();
    QVERIFY(!preferences.contains(key));
    QVERIFY(table.isColumnHidden(2));
    QCOMPARE(table.horizontalHeader()->visualIndex(0), 1);
    QTRY_COMPARE(table.horizontalHeader()->length(), table.viewport()->width());
    table.setCurrentCell(1, 1);
    const QPoint cell = table.visualItemRect(table.item(1, 1)).center();
    QVERIFY(table.viewport()->rect().contains(cell));
    QTest::mouseClick(table.viewport(), Qt::LeftButton, Qt::NoModifier, cell);
    QTest::mouseDClick(table.viewport(), Qt::LeftButton, Qt::NoModifier, cell);
    QTRY_VERIFY(table.viewport()->findChild<QLineEdit *>());
    auto *editor = table.viewport()->findChild<QLineEdit *>();
    editor->setText("Edited");
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(table.item(1, 1)->text(), QString("Edited"));
    table.setContextMenuPolicy(Qt::CustomContextMenu);
    QSignalSpy context(&table, &QWidget::customContextMenuRequested);
    QContextMenuEvent event(QContextMenuEvent::Mouse, cell, table.viewport()->mapToGlobal(cell));
    QApplication::sendEvent(table.viewport(), &event);
    QCOMPARE(context.size(), 1);
}

void DashboardTest::styledColumnResizing_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QString>("configuredAccent");
    QTest::newRow("default-light") << QString("light") << QString();
    QTest::newRow("custom-dark") << QString("dark") << QString("#dc76ba");
}

void DashboardTest::styledColumnResizing()
{
    QFETCH(QString, mode);
    QFETCH(QString, configuredAccent);
    QSettings preferences(root_.filePath("styled-columns-" + mode + ".ini"), QSettings::IniFormat);
    preferences.setValue("appearance/mode", mode);
    preferences.setValue("appearance/accent", configuredAccent);
    preferences.setValue("autoRefresh", false);
    const auto fixturePath = root_.filePath("cirnet-resize-fixture-" + mode);
    const QDir fixture(fixturePath);
    QVERIFY(fixture.mkpath(".git"));
    QVERIFY(fixture.mkpath("scripts/continuity"));
    QVERIFY(fixture.mkpath("desktop"));
    for (const auto &scriptPath : {"scripts/continuity/storage.ps1", "desktop/read-core.ps1"}) {
        QFile script(fixture.filePath(scriptPath));
        QVERIFY(script.open(QIODevice::WriteOnly));
    }
    preferences.setValue("workspace/repositories", QJsonDocument(QJsonArray{
        QJsonObject{{"path", fixturePath}}
    }).toJson(QJsonDocument::Compact));

    auto connection = connection_;
    connection.repository = fixturePath;
    Dashboard window(connection, preferences);
    window.resize(1190, 800);
    window.show();
    auto *navigation = window.findChild<QListWidget *>("navigation");
    QVERIFY(navigation);
    const QColor accent(configuredAccent.isEmpty() ? "#135ec0" : configuredAccent);
    const auto captures = qEnvironmentVariable("CIRNET_COLUMN_GUIDE_CAPTURES");
    const auto check = [&](QTableView *table, const QString &name) {
        QVERIFY(table && table->isVisible());
        auto *header = table->horizontalHeader();
        auto *body = table->viewport();
        auto *headerSurface = header->viewport();
        auto *guideWidget = table->findChild<QWidget *>("dashboardColumnGuide");
        QVERIFY(guideWidget);
        QCoreApplication::processEvents();
        const auto edge = [&] { return header->sectionViewportPosition(0) + header->sectionSize(0); };
        const auto nextColumnIsVisible = [&] {
            const auto next = header->logicalIndexAt(edge() + 2);
            return next >= 0 && next != 0 && header->sectionSize(next) > 30;
        };
        QTRY_VERIFY(header->sectionSize(0) > 30 && nextColumnIsVisible());
        QTRY_VERIFY(table->rowAt(0) >= 0);
        const int row = table->rowAt(0);
        const auto firstCell = table->model()->index(row, 0);
        const auto nextCell = table->model()->index(row, header->logicalIndexAt(edge() + 2));
        table->window()->activateWindow();
        table->setFocus(Qt::OtherFocusReason);
        QTRY_VERIFY(table->hasFocus());
        table->setCurrentIndex(firstCell);
        table->selectRow(row);
        const auto selectedRow = QRect(0, table->rowViewportPosition(row), body->width(), table->rowHeight(row));
        const auto before = body->grab(selectedRow).toImage();
        QVERIFY(table->selectionModel()->isRowSelected(row, {}));
        table->selectionModel()->setCurrentIndex(nextCell, QItemSelectionModel::NoUpdate);
        QCOMPARE(table->currentIndex(), nextCell);
        QVERIFY(table->selectionModel()->isRowSelected(row, {}));
        QCOMPARE(body->grab(selectedRow).toImage(), before);

        const auto verifyGuide = [&](const QString &capture = {}) {
            const auto shot = table->grab();
            const auto image = shot.toImage();
            const qreal scale = shot.devicePixelRatio();
            const int top = headerSurface->mapTo(table, QPoint()).y();
            const int lastRow = table->rowAt(body->height() - 1);
            const int end = lastRow >= 0 ? body->height()
                                          : table->rowViewportPosition(table->model()->rowCount() - 1)
                                                + table->rowHeight(table->model()->rowCount() - 1);
            const int bottom = body->mapTo(table, QPoint(0, end)).y();
            const int x = body->mapTo(table, QPoint(edge(), 0)).x();
            const int guide = qFloor((x - 0.5) * scale);
            if (!captures.isEmpty() && !capture.isEmpty())
                QVERIFY(shot.save(QDir(captures).filePath(name + "-" + mode + "-" + capture + ".png")));
            const int headerY = qFloor((top + 3) * scale);
            const int first = qCeil(headerSurface->mapTo(table, QPoint()).x() * scale);
            const int last = qFloor(headerSurface->mapTo(table, QPoint(headerSurface->width(), 0)).x() * scale);
            for (int column = first; column < last; ++column) {
                if (qAbs(column - guide) > qCeil(2 * scale))
                    QVERIFY2(image.pixelColor(column, headerY) != accent, "A second accent line is visible in the header");
            }
            for (int y = qCeil(top * scale); y < qFloor(bottom * scale); ++y)
                QCOMPARE(image.pixelColor(guide, y), accent);
            const int bodyBottom = body->mapTo(table, QPoint(0, body->height())).y();
            for (int y = qCeil(bottom * scale); y < qFloor(bodyBottom * scale); ++y)
                QVERIFY2(image.pixelColor(guide, y) != accent, "Resize guide extends below the last row");
        };

        const auto sendMouse = [](QWidget *surface, QEvent::Type type, const QPoint &point,
                                  Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent event(type, point, surface->mapToGlobal(point), button, buttons, Qt::NoModifier);
            QApplication::sendEvent(surface, &event);
        };
        const auto drag = [&](QWidget *surface, const QString &origin) {
            const int width = header->sectionSize(0);
            const QPoint start(edge() + 2, surface == body ? table->rowHeight(table->rowAt(0)) / 2
                                                          : surface->height() / 2);
            const QPoint end = start + QPoint(32, 0);
            QVERIFY(surface->rect().contains(end));
            sendMouse(surface, QEvent::MouseMove, start, Qt::NoButton, Qt::NoButton);
            QVERIFY(guideWidget->isVisible());
            verifyGuide();
            if (!table->toolTip().isEmpty()) {
                const auto global = surface->mapToGlobal(start);
                QHelpEvent event(QEvent::ToolTip, table->mapFromGlobal(global), global);
                QApplication::sendEvent(table, &event);
                QVERIFY(!QToolTip::isVisible());
            }
            sendMouse(surface, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
            sendMouse(surface, QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
            verifyGuide(origin);
            sendMouse(surface, QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
            QCOMPARE(header->sectionSize(0), width + 32);
            sendMouse(surface, QEvent::MouseMove, end + QPoint(16, 0), Qt::NoButton, Qt::NoButton);
            QVERIFY(!guideWidget->isVisible());
        };
        drag(headerSurface, "header");
        drag(body, "body");
    };

    navigation->setCurrentRow(1);
    check(window.findChild<QTableView *>("repositoryTable"), "repositories");
    navigation->setCurrentRow(11);
    auto *manage = window.findChild<QPushButton *>("manageStorage");
    QVERIFY(manage && manage->isVisible());
    manage->click();
    auto *dialog = window.findChild<QDialog *>("storageManager");
    QVERIFY(dialog);
    auto *tabs = dialog->findChild<QTabWidget *>("storageTabs");
    QVERIFY(tabs);
    tabs->setCurrentIndex(1);
    check(dialog->findChild<QTableWidget *>("storageRepositories"), "storage");
}

void DashboardTest::incrementalTableRows()
{
    DashboardTableRows model(0);
    model.setHeaders({"ID", "Value"});
    model.setRows({{"a", "first"}, {"b", "second"}, {"c", "third"}});
    QPersistentModelIndex selected(model.index(1, 0));
    QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    model.setRows({{"a", "changed"}, {"b", "second"}, {"c", "third"}});
    QCOMPARE(reset.size(), 0);
    QCOMPARE(changed.size(), 1);
    QCOMPARE(selected.data().toString(), QString("b"));
    model.setRows({{"new", "fourth"}, {"a", "changed"}, {"b", "second"}, {"c", "third"}});
    QCOMPARE(reset.size(), 0);
    QCOMPARE(selected.row(), 2);
    QCOMPARE(selected.data().toString(), QString("b"));
    model.setRows({{"a", "changed"}, {"b", "second"}, {"c", "third"}});
    QCOMPARE(selected.row(), 1);
    QCOMPARE(selected.data().toString(), QString("b"));
    QCOMPARE(changed.size(), 1);
}

void DashboardTest::nativeStorageWorkspace()
{
    const auto repo = qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY");
    const auto shell = qEnvironmentVariable("CIRNET_DASHBOARD_SHELL");
    const auto engine = qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE");
    const auto revision = qEnvironmentVariable("CIRNET_DASHBOARD_REVISION");
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_STORAGE_EVIDENCE");
    if (repo.isEmpty() || shell.isEmpty() || engine.isEmpty() || revision.isEmpty() || evidence.isEmpty())
        QSKIP("Set the native repository, tool paths, revision and evidence path.");
    StorageUrlProbe openProbe;
    QDesktopServices::setUrlHandler("file", &openProbe, "reveal");
    const auto releaseOpenProbe = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const auto rootPath = fixture.filePath("owned-storage");
    const auto discoveryPath = fixture.filePath("repositories");
    const auto appData = fixture.filePath("app-data");
    const auto profile = appData + "/CIRNET/storage.json";
    QVERIFY(QDir().mkpath(appData));
    QVERIFY(QDir().mkpath(rootPath));
    const QList<QByteArray> names{"LOCALAPPDATA", "CIRNET_STORAGE", "CIRNET_LOCAL_STORAGE_ROOT"};
    QList<QByteArray> previous;
    for (const auto &name : names) previous << qgetenv(name.constData());
    const auto restore = qScopeGuard([&] {
        for (qsizetype index = 0; index < names.size(); ++index) {
            if (previous[index].isNull()) qunsetenv(names[index].constData());
            else qputenv(names[index].constData(), previous[index]);
        }
    });
    qputenv("LOCALAPPDATA", QFile::encodeName(appData));
    qunsetenv("CIRNET_STORAGE");
    qunsetenv("CIRNET_LOCAL_STORAGE_ROOT");

    for (const auto &name : {QStringLiteral("cirnet-fixture-one"), QStringLiteral("cirnet-fixture-two"),
                             QStringLiteral("invalid-fixture")}) {
        const auto checkout = discoveryPath + "/" + name;
        QVERIFY(QDir().mkpath(checkout));
        const auto remote = name.startsWith("cirnet-") ? "https://github.com/cirnetlab/" + name + ".git"
                                                        : QStringLiteral("https://github.com/another-lab/invalid-fixture.git");
        QCOMPARE(QProcess::execute("git", {"-C", checkout, "init", "--quiet", "--template="}), 0);
        QCOMPARE(QProcess::execute("git", {"-C", checkout, "remote", "add", "origin", remote}), 0);
    }
    const auto artifactRoot = rootPath + "/.cirnet-build-output/cirnet-devkit";
    const auto artifact = artifactRoot + "/sample-runtime";
    const auto stageId = QString(32, 'f');
    const auto staging = rootPath + "/.cirnet/storage-staging/" + stageId;
    QVERIFY(QDir().mkpath(artifactRoot + "/verification/v1"));
    QVERIFY(QDir().mkpath(artifact));
    QVERIFY(QDir().mkpath(staging));
    const auto put = [](const QString &file, const QByteArray &data) {
        QFile out(file);
        return out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(data) == data.size();
    };
    const auto payload = artifact + "/receipt.txt";
    QVERIFY(put(payload, "initial bytes"));
    QVERIFY(put(staging + "/stage.json", QJsonDocument(QJsonObject{{"schemaVersion", 1},
        {"kind", "cirnet-storage-stage"}, {"id", stageId}}).toJson()));
    const auto confirm = [](QPushButton *button, bool approve) {
        QTimer::singleShot(0, button, [approve] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (dialog && dialog->objectName() == "storageConfirmation")
                dialog->button(approve ? QMessageBox::Yes : QMessageBox::No)->click();
        });
        button->click();
    };

    for (const auto vietnamese : {false, true}) {
        for (const auto dark : {false, true}) {
            const bool first = !vietnamese && !dark;
            const auto key = QString("%1-%2").arg(vietnamese ? "vi" : "en", dark ? "dark" : "light");
            QSettings preferences(fixture.filePath(key + ".ini"), QSettings::IniFormat);
            preferences.setValue("vietnamese", vietnamese);
            preferences.setValue("autoRefresh", false);
            preferences.setValue("appearance/mode", dark ? "dark" : "light");
            Dashboard window({repo, revision, engine, shell}, preferences);
            window.resize(1160, 790);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            auto *nav = window.findChild<QListWidget *>("navigation");
            QVERIFY(nav);
            nav->setCurrentRow(11);
            auto *manage = window.findChild<QPushButton *>("manageStorage");
            QVERIFY(manage && manage->isVisible());
            manage->click();
            auto *dialog = window.findChild<QDialog *>("storageManager");
            QVERIFY(dialog && dialog->isVisible());
            auto *tabs = dialog->findChild<QTabWidget *>("storageTabs");
            auto *root = dialog->findChild<QLineEdit *>("storageRoot");
            auto *discovery = dialog->findChild<QLineEdit *>("storageDiscovery");
            auto *source = dialog->findChild<QLabel *>("storageSource");
            auto *validate = dialog->findChild<QPushButton *>("storageValidate");
            auto *save = dialog->findChild<QPushButton *>("storageSave");
            QVERIFY(tabs && root && discovery && source && validate && save);
            QCOMPARE(tabs->count(), 3);
            QCOMPARE(tabs->tabText(0), vietnamese ? "Chung" : "General");
            QCOMPARE(tabs->tabText(1), vietnamese ? "Kho mã" : "Repositories");
            QCOMPARE(tabs->tabText(2), vietnamese ? "Vòng đời" : "Lifecycle");
            QTRY_VERIFY_WITH_TIMEOUT(!source->text().isEmpty() && root->isEnabled(), 90000);
            if (first) {
                QVERIFY(!QFileInfo::exists(profile));
                root->setText(QDir::toNativeSeparators(rootPath));
                discovery->setText(QDir::toNativeSeparators(discoveryPath));
                QVERIFY(!save->isEnabled());
                validate->click();
                QTRY_VERIFY_WITH_TIMEOUT(save->isEnabled(), 15000);
                QVERIFY(!QFileInfo::exists(profile));
                confirm(save, false);
                QVERIFY(!QFileInfo::exists(profile));
                confirm(save, true);
                QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(profile) && source->text().contains("Saved profile"), 20000);
            }
            QCOMPARE(QDir::fromNativeSeparators(root->text()), rootPath);
            QCOMPARE(QDir::fromNativeSeparators(discovery->text()), discoveryPath);
            QVERIFY(!save->isEnabled());
            dialog->resize(760, 560);
            QCoreApplication::processEvents();
            QVERIFY(dialog->grab().save(QDir(evidence).filePath("general-" + key + ".png")));

            tabs->setCurrentIndex(1);
            auto *table = dialog->findChild<QTableWidget *>("storageRepositories");
            auto *search = dialog->findChild<QLineEdit *>("storageSearch");
            auto *pathType = dialog->findChild<QComboBox *>("storagePathType");
            auto *path = dialog->findChild<QLineEdit *>("storageRepositoryPath");
            auto *open = dialog->findChild<QPushButton *>("storageOpenPath");
            QVERIFY(table && search && pathType && path && open);
            QCOMPARE(table->rowCount(), 3);
            search->setText("cirnet-fixture");
            QTRY_COMPARE(table->rowCount(), 2);
            search->setText("no-such-fixture");
            QTRY_COMPARE(table->rowCount(), 0);
            search->setText("cirnet-devkit");
            QTRY_COMPARE(table->rowCount(), 1);
            auto pathIndex = -1;
            for (int index = 0; index < pathType->count(); ++index)
                if (QDir::fromNativeSeparators(pathType->itemData(index).toString()) == artifactRoot + "/verification/v1") pathIndex = index;
            QVERIFY(pathIndex >= 0);
            pathType->setCurrentIndex(pathIndex);
            QCOMPARE(QDir::fromNativeSeparators(path->text()), artifactRoot + "/verification/v1");
            QTRY_VERIFY(open->isEnabled());
            open->click();
            QTRY_COMPARE(QDir::fromNativeSeparators(openProbe.opened.toLocalFile()), artifactRoot + "/verification/v1");
            QVERIFY(dialog->grab().save(QDir(evidence).filePath("repositories-" + key + ".png")));

            tabs->setCurrentIndex(2);
            auto *action = dialog->findChild<QComboBox *>("storageOperation");
            auto *owner = dialog->findChild<QComboBox *>("storageLifecycleRepository");
            auto *area = dialog->findChild<QComboBox *>("storageArea");
            auto *items = dialog->findChild<QComboBox *>("storageItem");
            auto *destination = dialog->findChild<QLineEdit *>("storageDestination");
            auto *catalog = dialog->findChild<QLabel *>("storageCatalogStatus");
            auto *outcome = dialog->findChild<QLabel *>("storageLifecycleStatus");
            auto *review = dialog->findChild<QPlainTextEdit *>("storageDetails");
            auto *preview = dialog->findChild<QPushButton *>("storagePreview");
            auto *apply = dialog->findChild<QPushButton *>("storageApply");
            QVERIFY(action && owner && area && items && destination && catalog && outcome && review && preview && apply);
            QVERIFY(!items->isEditable());
            QTRY_VERIFY_WITH_TIMEOUT(area->isEnabled() && catalog->text().contains(vietnamese ? "Không có" : "No eligible"), 20000);
            area->setCurrentIndex(area->findData("artifacts"));
            const auto targetRoot = fixture.filePath("destination-" + key);
            QVERIFY(QDir().mkpath(targetRoot));
            QTRY_VERIFY_WITH_TIMEOUT(items->findData("sample-runtime") >= 0, 20000);
            items->setCurrentIndex(items->findData("sample-runtime"));
            QVERIFY(!preview->isEnabled());
            destination->setText(QDir::toNativeSeparators(targetRoot));
            preview->click();
            QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 15000);
            QVERIFY(review->toPlainText().contains("SHA-256"));
            QVERIFY(dialog->rect().contains(apply->mapTo(dialog, apply->rect().bottomRight())));
            QVERIFY(dialog->grab().save(QDir(evidence).filePath("lifecycle-" + key + ".png")));
            if (first) {
                QVERIFY(put(payload, "edited after preview"));
                confirm(apply, true);
                QTRY_VERIFY_WITH_TIMEOUT(outcome->text().contains("preview changed"), 15000);
                QVERIFY(!QFileInfo::exists(targetRoot + "/.cirnet-build-output/cirnet-devkit/sample-runtime"));
                preview->click();
                QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 15000);
                confirm(apply, true);
                QTRY_VERIFY_WITH_TIMEOUT(outcome->text() == "Operation completed." && action->isEnabled(), 20000);
                QVERIFY(QFileInfo::exists(targetRoot + "/.cirnet-build-output/cirnet-devkit/sample-runtime/receipt.txt"));

                action->setCurrentIndex(action->findData("Archive"));
                QVERIFY(!destination->isVisible());
                QTRY_VERIFY_WITH_TIMEOUT(items->findData("sample-runtime") >= 0, 15000);
                items->setCurrentIndex(items->findData("sample-runtime"));
                preview->click();
                QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 15000);
                confirm(apply, true);
                QTRY_VERIFY_WITH_TIMEOUT(outcome->text() == "Operation completed." && action->isEnabled(), 15000);
                QVERIFY(QFileInfo::exists(payload));

                action->setCurrentIndex(action->findData("Restore"));
                QVERIFY(destination->isVisible());
                QTRY_VERIFY_WITH_TIMEOUT(items->findData("sample-runtime") >= 0, 15000);
                items->setCurrentIndex(items->findData("sample-runtime"));
                preview->click();
                QTRY_VERIFY_WITH_TIMEOUT(outcome->text().contains("already exists"), 15000);
                QVERIFY(!apply->isEnabled());
                const auto restoreRoot = fixture.filePath("restored");
                QVERIFY(QDir().mkpath(restoreRoot));
                destination->setText(QDir::toNativeSeparators(restoreRoot));
                preview->click();
                QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 15000);
                confirm(apply, true);
                QTRY_VERIFY_WITH_TIMEOUT(outcome->text() == "Operation completed." && action->isEnabled(), 15000);
                QVERIFY(QFileInfo::exists(restoreRoot + "/.cirnet-build-output/cirnet-devkit/sample-runtime/receipt.txt"));

                action->setCurrentIndex(action->findData("Cleanup"));
                QVERIFY(!owner->isVisible() && !area->isVisible() && !destination->isVisible());
                QTRY_VERIFY_WITH_TIMEOUT(items->findData(stageId) >= 0, 15000);
                items->setCurrentIndex(items->findData(stageId));
                preview->click();
                QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 15000);
                confirm(apply, true);
                QTRY_VERIFY_WITH_TIMEOUT(outcome->text() == "Operation completed." && action->isEnabled(), 15000);
                QVERIFY(!QFileInfo::exists(staging));
                QVERIFY(QFileInfo::exists(payload));
            }
            dialog->close();
        }
    }
}


void DashboardTest::nativeSession()
{
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    if (evidence.isEmpty())
        QSKIP("No owner-selected native desktop evidence session.");
    QVERIFY(QGuiApplication::platformName() != "offscreen");
    const DashboardConnection actual{
        qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY"),
        qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"),
        qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ACTUAL_PROFILE"), false
    };
    QSettings preferences(QDir(evidence).filePath("native-review.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("light", true);
    preferences.setValue("vietnamese", false);
    preferences.setValue("compact", false);
    Dashboard window(actual, preferences);
    window.setAttribute(Qt::WA_ShowWithoutActivating);
    window.setWindowFlag(Qt::WindowTransparentForInput);
    window.resize(1340, 835);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *navigation = window.findChild<QListWidget *>("navigation");
    auto *status = window.findChild<QLabel *>("availability");
    auto *heading = window.findChild<QLabel *>("heading");
    auto *refresh = window.findChild<QPushButton *>("refresh");
    const auto capture = [&](const QString &name) {
        const auto raster = window.grab();
        return !raster.isNull() && raster.save(QDir(evidence).filePath(name));
    };
    QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith("Observed") && refresh->text() == "Refresh", 65000);
    QCOMPARE(heading->text(), "Dashboard");
    QVERIFY(window.findChild<QLabel *>("source")->text().contains(actual.revision));
    const auto metrics = window.findChildren<QLabel *>("metric");
    QVERIFY(metrics.size() >= 3);
    QCOMPARE(metrics.first()->text(), "27");
    QVERIFY(capture("01-dashboard-light.png"));
    const auto action = [&window](const QString &title) -> QPushButton * {
        for (auto *button : window.findChildren<QPushButton *>("textAction")) {
            if (button->isVisible() && button->text().startsWith(title))
                return button;
        }
        return nullptr;
    };
    auto *openTasks = action("Open tasks");
    QVERIFY(openTasks);
    openTasks->click();
    QCOMPARE(heading->text(), "Tasks");

    auto *table = window.findChild<QTableView *>("records");
    auto *detail = window.findChild<QTextBrowser *>("detail");
    auto *filter = window.findChild<QLineEdit *>("filter");
    auto *documents = window.findChild<QListWidget *>("documents");
    const QStringList expected{"Repositories", "Roadmap & Plans", "Tasks", "Progress & Changelog", "Task Continuity", "Testing",
                               "Benchmark", "Reports & Evidence", "Rules & Skills", "Archive"};
    for (int page = 1; page <= 10; ++page) {
        navigation->setCurrentRow(page);
        QCOMPARE(heading->text(), expected.at(page - 1));
        if (page == 4) {
            QTRY_VERIFY(window.findChild<QWidget *>("progressView"));
            continue;
        }
        QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith("Observed") && refresh->text() == "Refresh", 46000);
        if (page == 2) {
            if (auto *readRoadmap = action("Read the recorded roadmap")) {
                readRoadmap->click();
                QTRY_VERIFY_WITH_TIMEOUT(window.findChild<QDialog *>("sourceDetailsDialog"), 46000);
                window.findChild<QDialog *>("sourceDetailsDialog")->reject();
            }
        } else if (page == 3) {
            QVERIFY(table->model()->rowCount() >= 11);
            filter->setText("NV-010");
            QCOMPARE(table->model()->rowCount(), 1);
            window.findChild<QPushButton *>("related")->click();
            QTRY_VERIFY_WITH_TIMEOUT(detail->toPlainText().contains("Acceptance criteria"), 46000);
            QVERIFY(capture("03-task-light.png"));
            const auto *splitter = table->window()->findChild<QSplitter *>();
            QVERIFY(splitter);
            window.resize(900, 620);
            QTRY_COMPARE(splitter->orientation(), Qt::Vertical);
            QVERIFY(capture("07-compact-task.png"));
            window.resize(1340, 835);
            QTRY_COMPARE(splitter->orientation(), Qt::Horizontal);
        } else if (page == 1) {
            QVERIFY(capture("02-repositories-light.png"));
        } else if (page == 6) {
            QVERIFY(capture("04-quality-light.png"));
        } else if (page == 7) {
            QVERIFY(capture("05-benchmark-light.png"));
        } else if (page == 9) {
            auto *tree = window.findChild<QTreeWidget *>("referenceTree");
            auto *reader = window.findChild<QTextBrowser *>("referenceMarkdown");
            QVERIFY(tree && reader);
            QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() && tree->topLevelItem(1)->childCount(), 46000);
            tree->setCurrentItem(tree->topLevelItem(1)->child(0));
            QTRY_VERIFY_WITH_TIMEOUT(reader->toPlainText().contains("Architecture"), 46000);
        } else if (page == 10) {
            QVERIFY(documents->count() > 0);
            filter->setText("dec-008.md");
            QCOMPARE(documents->count(), 1);
            window.findChild<QPushButton *>("related")->click();
            QTRY_VERIFY_WITH_TIMEOUT(detail->toPlainText().contains("Explicit Context persistence gate"), 46000);
            QVERIFY(capture("06-archive-light.png"));
        }
    }

}

void DashboardTest::nativeColorPicker()
{
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    if (evidence.isEmpty() || QGuiApplication::platformName() != "windows")
        QSKIP("A native Windows evidence directory is required.");
    for (bool vietnamese : {false, true}) {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        QSettings preferences(fixture.filePath("color-review.ini"), QSettings::IniFormat);
        preferences.setValue("appearance/mode", vietnamese ? "dark" : "light");
        preferences.setValue("vietnamese", vietnamese);
        preferences.setValue("autoRefresh", false);
        Dashboard window(connection_, preferences);
        window.resize(940, 670);
        window.findChild<QListWidget *>("navigation")->setCurrentRow(11);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *advanced = window.findChild<QToolButton *>("settingsAdvanced");
        QVERIFY(advanced);
        advanced->click();
        const struct {
            const char *control;
            const char *key;
            const char *english;
            const char *vietnamese;
            bool whiteTickInLightTheme;
        } channels[] = {
            {"settingsAccentColor", "accent", "Accent color", "Màu nhấn", true},
            {"settingsBackground", "background", "Background color", "Màu nền", false},
            {"settingsForeground", "foreground", "Text color", "Màu chữ", true}
        };
        QList<QRect> referenceGeometry;
        for (const auto &entry : channels) {
            auto *control = window.findChild<QPushButton *>(entry.control);
            QVERIFY(control && control->isVisible());
            const auto original = control->text();
            control->click();
            QPointer<QDialog> dialog = window.findChild<QDialog *>("settingsColorPicker");
            QVERIFY(dialog && QTest::qWaitForWindowExposed(dialog.data()));
            QCOMPARE(dialog->windowTitle(), QString::fromUtf8(vietnamese ? entry.vietnamese : entry.english));
            QVERIFY(dialog->screen()->availableGeometry().contains(dialog->frameGeometry()));
            auto *hex = dialog->findChild<QLineEdit *>("settingsColorHex");
            auto *plane = dialog->findChild<QWidget *>("settingsColorPlane");
            auto *hue = dialog->findChild<QWidget *>("settingsColorHue");
            auto *well = dialog->findChild<QWidget *>("settingsColorWell");
            auto *restore = dialog->findChild<QPushButton *>("settingsColorDefault");
            auto *apply = dialog->findChild<QPushButton *>("settingsColorApply");
            auto *cancel = dialog->findChild<QPushButton *>("settingsColorCancel");
            const auto samples = dialog->findChildren<QPushButton *>("settingsSuggestedColor");
            QVERIFY(hex && plane && hue && well && restore && apply && cancel);
            QVERIFY(!hex->hasSelectedText());
            QVERIFY(!dialog->findChild<QWidget *>("settingsColorPreview"));
            QCOMPARE(apply->size(), cancel->size());
            QCOMPARE(samples.size(), 7);
            QList<QRect> geometry{dialog->rect()};
            const auto recordGeometry = [&](const QWidget *widget) {
                geometry.append(QRect(widget->mapTo(dialog.data(), QPoint()), widget->size()));
            };
            for (auto *widget : QList<QWidget *>{plane, hue, hex, well, restore, apply, cancel})
                recordGeometry(widget);
            for (auto *sample : samples)
                recordGeometry(sample);
            if (referenceGeometry.isEmpty()) referenceGeometry = geometry;
            else QCOMPARE(geometry, referenceGeometry);
            QVERIFY(samples.first()->isChecked());
            const auto selectedSwatch = samples.first()->grab().toImage();
            const qreal ratio = selectedSwatch.devicePixelRatio();
            bool blackTick = false;
            bool whiteTick = false;
            for (int y = qRound(10 * ratio); y < qRound(21 * ratio); ++y) {
                for (int x = qRound(9 * ratio); x < qRound(22 * ratio); ++x) {
                    const auto pixel = selectedSwatch.pixelColor(x, y);
                    blackTick |= pixel.red() <= 5 && pixel.green() <= 5 && pixel.blue() <= 5;
                    whiteTick |= pixel.red() >= 250 && pixel.green() >= 250 && pixel.blue() >= 250;
                }
            }
            const bool expectWhite = entry.whiteTickInLightTheme != vietnamese;
            QCOMPARE(whiteTick, expectWhite);
            QCOMPARE(blackTick, !expectWhite);
            QCOMPARE(plane->palette().color(QPalette::Mid), window.palette().color(QPalette::Mid));
            samples.last()->click();
            QCOMPARE(well->accessibleName(), hex->text());
            QVERIFY(samples.last()->isChecked());
            QVERIFY(!samples.first()->isChecked());
            QCOMPARE(control->text(), original);
            const auto file = QStringLiteral("color-picker-%1-%2.png")
                .arg(QString::fromLatin1(entry.key), vietnamese ? "vi-dark" : "en-light");
            QVERIFY(dialog->grab().save(QDir(evidence).filePath(file)));
            QTest::keyClick(hex, Qt::Key_Escape);
            QTRY_VERIFY(!dialog);
            QVERIFY(!preferences.contains(QStringLiteral("appearance/") + entry.key));
        }
    }
}

void DashboardTest::nativeAppearance()
{
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    if (evidence.isEmpty())
        QSKIP("No owner-selected native desktop evidence session.");
    QVERIFY(QGuiApplication::platformName() == "windows");
    const DashboardConnection actual{
        qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY"),
        qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"),
        qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ACTUAL_PROFILE"), false
    };
    QSettings preferences(QDir(evidence).filePath("native-review.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("light", true);
    preferences.setValue("vietnamese", false);
    preferences.setValue("compact", false);
    Dashboard window(actual, preferences);
    window.setAttribute(Qt::WA_ShowWithoutActivating);
    window.setWindowFlag(Qt::WindowTransparentForInput);
    window.resize(1340, 835);
    auto *navigation = window.findChild<QListWidget *>("navigation");
    navigation->setCurrentRow(11);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *status = window.findChild<QLabel *>("availability");
    auto *heading = window.findChild<QLabel *>("heading");
    auto *refresh = window.findChild<QPushButton *>("refresh");
    const auto capture = [&](const QString &name) {
        QTest::qWait(120);
        const auto raster = window.grab();
        return !raster.isNull() && raster.save(QDir(evidence).filePath(name));
    };
    QVERIFY(!refresh->isVisible());
    auto *repo = window.findChild<QLineEdit *>("workspaceRepository");
    QCOMPARE(QDir::cleanPath(QDir::fromNativeSeparators(repo->text())),
             QDir::cleanPath(QDir::fromNativeSeparators(actual.repository)));
    window.findChild<QPushButton *>("workspaceResolveHead")->click();
    auto *resolution = window.findChild<QLabel *>("workspaceStatus");
    QTRY_VERIFY_WITH_TIMEOUT(resolution->text().contains("Local HEAD resolved"), 12000);
    QCOMPARE(window.findChild<QLineEdit *>("workspaceRevision")->text(), actual.revision);
    QVERIFY(capture("08-settings-light.png"));
    auto *advanced = window.findChild<QToolButton *>("settingsAdvanced");
    QVERIFY(!advanced->icon().isNull());
    const auto collapsedIcon = advanced->icon().cacheKey();
    advanced->click();
    QVERIFY(advanced->icon().cacheKey() != collapsedIcon);
    QVERIFY(capture("settings-appearance-expanded.png"));
    advanced->click();
    navigation->setCurrentRow(0);
    QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith("Observed") && !status->text().contains("Refreshing"), 20000);
    QVERIFY(!window.findChild<QPushButton *>("workspaceRepository"));
    QCOMPARE(navigation->iconSize(), QSize(26, 26));
    QVERIFY(capture("01-dashboard-light.png"));
    auto *collapse = window.findChild<QPushButton *>("collapse");
    collapse->click();
    QVERIFY(navigation->item(0)->text().isEmpty());
    QVERIFY(capture("sidebar-collapsed-light.png"));
    collapse->click();
    window.findChild<QPushButton *>("workspaceSearch")->click();
    auto *query = window.findChild<QLineEdit *>("workspaceSearchInput");
    auto *results = window.findChild<QListWidget *>("workspaceSearchResults");
    QTest::keyClicks(query, "testing");
    QVERIFY(results->isVisible());
    QVERIFY(capture("search-results-light.png"));
    query->setText("query-without-a-matching-cirnet-record");
    auto *feedback = window.findChild<QLabel *>("workspaceSearchFeedback");
    QTRY_VERIFY_WITH_TIMEOUT(feedback->text().startsWith("No match"), 35000);
    QVERIFY(!results->isVisible());
    QVERIFY(capture("search-empty-light.png"));
    window.findChild<QPushButton *>("workspaceSearchClose")->click();
    QVERIFY(!query->isVisible());
    navigation->setCurrentRow(8);
    auto *historicalEvidence = window.findChild<QTabWidget *>("reportTabs");
    QVERIFY(historicalEvidence);
    historicalEvidence->setCurrentIndex(1);
    QVERIFY(refresh->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith("Observed") && refresh->text() == "Refresh", 35000);
    QVERIFY(capture("01b-committed-evidence-light.png"));

    navigation->setCurrentRow(1);
    QVERIFY(window.findChild<QLabel *>("repositoryDiscoveryRoot")->isVisible());
    QVERIFY(capture("02-repositories-light.png"));
    navigation->setCurrentRow(2);
    auto *planning = window.findChild<QWidget *>("planningWorkspace");
    QVERIFY(planning);
    auto *planningReload = planning->findChild<QPushButton *>("planReload");
    QTRY_VERIFY_WITH_TIMEOUT(planningReload->isEnabled(), 15000);
    planning->findChild<QPushButton *>("planGit")->click();
    auto *sync = window.findChild<QLabel *>("planningSyncStatus");
    QTRY_VERIFY_WITH_TIMEOUT(planningReload->isEnabled() && !sync->text().startsWith("Refresh"), 15000);
    auto *gitDetails = window.findChild<QToolButton *>("planningGitDetails");
    auto *gitJson = window.findChild<QPlainTextEdit *>("planningPublicationPreview");
    QVERIFY(!gitJson->isVisible());
    gitDetails->click();
    QVERIFY(gitJson->isVisible());
    gitDetails->click();
    QVERIFY(capture("03-planning-light.png"));
    planning->findChild<QPushButton *>("planGitClose")->click();
    navigation->setCurrentRow(4);
    auto *progress = window.findChild<QLabel *>("progressStatus");
    QTRY_VERIFY_WITH_TIMEOUT(!progress->text().isEmpty() && !progress->text().startsWith("Reading"), 15000);
    QVERIFY(capture("04-progress-light.png"));
    navigation->setCurrentRow(5);
    QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith("Observed"), 15000);
    QVERIFY(capture("05-continuity-light.png"));
    if (auto *configure = window.findChild<QPushButton *>("checkpointSettings"); configure && configure->isVisible()) {
        configure->click();
        QCOMPARE(heading->text(), "Settings");
    }
    navigation->setCurrentRow(6);
    QVERIFY(capture("06-testing-light.png"));
    navigation->setCurrentRow(7);
    QVERIFY(capture("07-benchmark-light.png"));
    navigation->setCurrentRow(8);
    auto *reports = window.findChild<QWidget *>("reportLibrary");
    QVERIFY(reports);
    auto *reportTabs = qobject_cast<QTabWidget *>(reports->parentWidget()->parentWidget());
    QVERIFY(reportTabs);
    reportTabs->setCurrentIndex(0);
    auto *reportState = reports->findChild<QLabel *>("activityState");
    QTRY_VERIFY_WITH_TIMEOUT(!reportState->text().isEmpty() && !reportState->text().startsWith("Reading"), 15000);
    QVERIFY(capture("08-reports-light.png"));

    navigation->setCurrentRow(11);
    window.findChild<QPushButton *>("settingsDark")->click();
    window.findChild<QComboBox *>("settingsLanguage")->setCurrentIndex(1);
    QTRY_COMPARE(heading->text(), QString::fromUtf8("Cài đặt"));
    QVERIFY(capture("09-settings-dark-vi.png"));
    for (const auto &name : {"workspaceUseSuggestions", "workspaceResolveHead"}) {
        const auto *button = window.findChild<QPushButton *>(name);
        QVERIFY2(button->width() >= button->sizeHint().width(), name);
    }
    navigation->setCurrentRow(0);
    QTRY_COMPARE(heading->text(), QString::fromUtf8("Tổng quan phát triển"));
    QTRY_VERIFY_WITH_TIMEOUT(status->text().startsWith(QString::fromUtf8("Đã quan sát"))
                              && refresh->text() == QString::fromUtf8("Làm mới"), 65000);
    QVERIFY(capture("10-dashboard-dark-vi.png"));
    window.resize(860, 650);
    navigation->setCurrentRow(4);
    auto *progressRepository = window.findChild<QComboBox *>("progressRepository");
    QTRY_VERIFY(progressRepository->isVisible());
    QCOMPARE(progressRepository->accessibleName(), QString::fromUtf8("Kho mã"));
    const auto *side = window.findChild<QListWidget *>("navigation");
    QVERIFY(side->width() < window.width() / 2);
    QVERIFY(capture("11-progress-narrow-dark-vi.png"));
    QCOMPARE(preferences.value("vietnamese").toBool(), true);
    QCOMPARE(preferences.value("light").toBool(), false);
}

void DashboardTest::taskOperationPreviews()
{
    const auto output = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    if (output.isEmpty())
        QSKIP("No actual desktop evidence session selected.");
    QVERIFY(QGuiApplication::platformName() != "offscreen");
    const DashboardConnection actual{
        qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY"),
        qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"),
        qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ACTUAL_PROFILE"), false
    };
    QSettings preferences(QDir(output).filePath("native-preview-ui.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window(actual, preferences);
    window.setAttribute(Qt::WA_ShowWithoutActivating);
    window.setWindowFlag(Qt::WindowTransparentForInput);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.findChild<QListWidget *>("navigation")->setCurrentRow(3);
    auto *filter = window.findChild<QLineEdit *>("filter");
    filter->setText("NV-010");
    auto *table = window.findChild<QTableView *>("records");
    QTRY_COMPARE_WITH_TIMEOUT(table->model()->rowCount(), 1, 46000);
    QVERIFY(window.findChild<QPushButton *>("taskOperations")->isVisible());

    auto *details = window.findChild<QTextBrowser *>("detail");
    window.findChild<QPushButton *>("taskOperations")->click();
    QTRY_VERIFY_WITH_TIMEOUT(details->toPlainText().contains("Selected task verification")
                             && details->toPlainText().contains("Owner acceptance")
                             && details->toPlainText().contains("Comparison baseline")
                             && details->toPlainText().contains("Execution requirements SHA-256"), 46000);
    const auto capture = window.grab();
    QVERIFY(!capture.isNull());
    QVERIFY(capture.save(QDir(output).filePath("task-verification-preview.png")));
}


void DashboardTest::independentWorkflow()
{
    const auto workspace = qEnvironmentVariable("CIRNET_TESTING_DEMO_REPOSITORY");
    if (workspace.isEmpty())
        QSKIP("No isolated Windows workflow workspace selected.");
    const auto output = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    const auto compiler = qEnvironmentVariable("CIRNET_TESTING_DEMO_RUSTC");
    const auto shell = qEnvironmentVariable("CIRNET_DASHBOARD_SHELL");
    const DashboardConnection connection{workspace, qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), shell, {}, false, false, true,
        QDir(output).filePath("independent-runs")};
    const auto snapshot = [&output](QWidget *widget, const QString &name) {
        return widget->grab().save(QDir(output).filePath(name));
    };
    const auto answer = [](QMessageBox::StandardButton choice) {
        QTimer::singleShot(0, [choice] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (dialog && dialog->button(choice))
                dialog->button(choice)->click();
        });
    };
    const auto cli = [&](const QString &action, const QJsonObject &request) -> QJsonObject {
        QProcess task;
        task.start(shell, {"-NoProfile", "-NonInteractive", "-File",
            QDir(workspace).filePath("scripts/development-plan.ps1"),
            "-Action", action, "-Repository", workspace, "-Isolated"});
        if (!task.waitForStarted(5000))
            return {};
        task.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
        task.closeWriteChannel();
        if (!task.waitForFinished(30000) || task.exitCode())
            return {};
        return QJsonDocument::fromJson(task.readAllStandardOutput()).object().value("result").toObject();
    };

    QSettings settings(QDir(output).filePath("integrated-workflow.ini"), QSettings::IniFormat);
    settings.setValue("autoRefresh", false);
    settings.setValue("vietnamese", false);
    settings.setValue("light", true);
    settings.setValue("verificationRustc", compiler);
    {
        Dashboard window(connection, settings);
        window.resize(1200, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.findChild<QListWidget *>("navigation")->setCurrentRow(2);
        auto *dialog = window.findChild<QWidget *>("planningWorkspace");
        QVERIFY(dialog);
        auto *statusLabel = dialog->findChild<QLabel *>("planStatus");
        auto *create = dialog->findChild<QPushButton *>("planNew");
        QTRY_VERIFY_WITH_TIMEOUT(create->isEnabled(), 30000);
        create->click();
        auto *save = dialog->findChild<QPushButton *>("planSave");
        QVERIFY(save);
        dialog->findChild<QPushButton *>("planType-roadmap")->click();
        QTRY_VERIFY_WITH_TIMEOUT(save->isEnabled(), 30000);
        dialog->findChild<QLineEdit *>("planId")->setText("verification-roadmap");
        dialog->findChild<QLineEdit *>("planTitle")->setText("Independent verification rollout");
        auto *state = dialog->findChild<QComboBox *>("planState");
        state->setCurrentIndex(state->findData("approved"));
        answer(QMessageBox::Save);
        save->click();
        QTRY_VERIFY_WITH_TIMEOUT(statusLabel->text().startsWith("Saved"), 30000);
        QVERIFY(snapshot(dialog, "01-roadmap-edit.png"));
        window.close();
        QVERIFY(!window.isVisible());
    }

    const auto known = cli("List", {});
    const auto milestone = QJsonObject{{"id", "local-qualification"}, {"kind", "milestone"}, {"title", "Local qualification"},
        {"status", "approved"}, {"parentId", "verification-roadmap"}, {"order", 1}};
    const auto savedMilestone = cli("Save", {{"basis", known.value("basis")}, {"confirmOwner", true}, {"record", milestone}});
    QVERIFY(!savedMilestone.isEmpty());
    const auto checkpoint = qEnvironmentVariable("CIRNET_TESTING_DEMO_TASK_KEY");
    QVERIFY(!checkpoint.isEmpty());
    const auto draft = QJsonObject{
        {"id", "headless-verification"}, {"kind", "plan"}, {"title", "Verify the isolated management workflow"},
        {"status", "approved"}, {"scope", "repository"}, {"repository", "cirnet-testing-demo"},
        {"parentId", "local-qualification"}, {"checkpointKey", checkpoint},
        {"revision", connection.revision}, {"paths", QJsonArray{"work"}},
        {"requirements", QJsonArray{QJsonObject{{"id", "r-01"}, {"text", "Record the bounded implementation."}}}},
        {"acceptanceCriteria", QJsonArray{QJsonObject{{"id", "a-01"}, {"text", "The resulting state is observed."},
                                                       {"requirementIds", QJsonArray{"r-01"}}}}}
    };
    const auto saved = cli("Save", {{"basis", savedMilestone.value("basis")}, {"confirmOwner", true}, {"record", draft}});
    QVERIFY(!saved.isEmpty());
    const auto context = cli("Context", {{"id", "headless-verification"}});
    QCOMPARE(context.value("approvedScope").toObject().value("revision").toString(), connection.revision);
    QCOMPARE(context.value("record").toObject().value("checkpointKey").toString(), checkpoint);
    const auto roadmap = cli("Context", {{"id", "verification-roadmap"}});
    QCOMPARE(roadmap.value("approvedPlans").toArray().size(), 1);
    const auto trackedPath = QDir(workspace).filePath("work/result.txt");
    const QByteArray expected("headless implementation observed\n");
    QFile implementation(trackedPath);
    QVERIFY(implementation.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    QCOMPARE(implementation.write(expected), expected.size());
    implementation.close();
    QVERIFY(implementation.open(QIODevice::ReadOnly));
    QCOMPARE(implementation.readAll(), expected);
    implementation.close();
    const auto digest = QString::fromLatin1(QCryptographicHash::hash(expected, QCryptographicHash::Sha256).toHex());
    const auto progress = cli("RecordProgress", {{"id", "headless-verification"}, {"basis", context.value("basis")},
        {"entry", QJsonObject{{"id", "headless-result"}, {"status", "verified"},
            {"summary", "Headless implementation observed and verified"},
            {"changes", QJsonArray{"work/result.txt"}}, {"blockers", QJsonArray{"Owner review pending"}},
            {"checkpointKey", checkpoint}, {"repositoryRevision", connection.revision},
            {"evidence", QJsonArray{QJsonObject{{"criterionId", "a-01"}, {"observation", "Readback matches the exact written bytes."},
                {"result", "PASS"}, {"artifact", "work/result.txt"}, {"sha256", digest}}}}}}});
    QCOMPARE(progress.value("progress").toArray().size(), 1);
    Dashboard reopened(connection, settings);
    reopened.resize(1200, 800);
    reopened.show();
    QVERIFY(QTest::qWaitForWindowExposed(&reopened));
    auto *navigation = reopened.findChild<QListWidget *>("navigation");
    navigation->setCurrentRow(4);
    const auto observedProgress = [&reopened] {
        for (const auto *label : reopened.findChildren<QLabel *>())
            if (label->isVisible() && label->text().contains("Headless implementation observed and verified"))
                return true;
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(observedProgress(), 30000);
    QVERIFY(snapshot(&reopened, "02-headless-progress.png"));
    for (const int index : {6, 7}) {
        navigation->setCurrentRow(index);
        auto *dialog = reopened.findChild<QWidget *>(index == 6 ? "testingWorkspace" : "benchmarkWorkspace");
        QVERIFY(dialog);
        auto *preview = dialog->findChild<QPushButton *>("verificationPreview");
        auto *run = dialog->findChild<QPushButton *>("verificationRun");
        auto *result = dialog->findChild<QLabel *>("verificationStatus");
        dialog->findChild<QPushButton *>("verificationDiscover")->click();
        QTRY_VERIFY_WITH_TIMEOUT(preview->isEnabled(), 25000);
        QVERIFY(!run->isEnabled());
        preview->click();
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 30000);
        answer(QMessageBox::Yes);
        run->click();
        QTRY_VERIFY_WITH_TIMEOUT(result->text().startsWith("PASS") && !run->isEnabled(), 100000);
        QVERIFY(snapshot(dialog, index == 6 ? "03-native-testing.png" : "04-software-benchmark.png"));
        navigation->setCurrentRow(0);
        QVERIFY(!dialog->isVisible());
    }
    navigation->setCurrentRow(2);
    auto *editor = reopened.findChild<QWidget *>("planningWorkspace");
    QVERIFY(editor);
    auto *planTree = editor->findChild<QTreeWidget *>("planGroupedList");
    const auto row = [planTree] {
        for (QTreeWidgetItemIterator it(planTree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole) == "headless-verification") return *it;
        return static_cast<QTreeWidgetItem *>(nullptr);
    };
    QTRY_VERIFY_WITH_TIMEOUT(row(), 30000);
    planTree->setCurrentItem(row());
    planTree->setFocus();
    QTest::keyClick(planTree, Qt::Key_Space);
    QTRY_VERIFY_WITH_TIMEOUT(editor->findChild<QPushButton *>("planEdit")->isVisible(), 30000);
    editor->findChild<QPushButton *>("planEdit")->click();
    auto *planId = editor->findChild<QLineEdit *>("planId");
    QTRY_COMPARE_WITH_TIMEOUT(planId->text(), "headless-verification", 30000);
    editor->findChild<QLineEdit *>("planTitle")->setText("Reviewed independent verification plan");
    editor->findChild<QLineEdit *>("planOrder")->setText("10");
    answer(QMessageBox::Save);
    editor->findChild<QPushButton *>("planSave")->click();
    QTRY_VERIFY_WITH_TIMEOUT(editor->findChild<QLabel *>("planStatus")->text().startsWith("Saved"), 30000);
    const auto revised = cli("Read", {{"id", "headless-verification"}});
    QCOMPARE(revised.value("history").toArray().size(), 1);
    QCOMPARE(revised.value("progress").toArray().size(), 1);
    const auto evidence = revised.value("progress").toArray().first().toObject().value("evidence").toArray();
    QCOMPARE(evidence.first().toObject().value("sha256").toString(), digest);
    QVERIFY(evidence.first().toObject().value("applicable").toBool());
    QVERIFY(snapshot(editor, "05-plan-revision.png"));

    navigation->setCurrentRow(4);
    reopened.findChild<QPushButton *>("progressRefresh")->click();
    QTRY_VERIFY_WITH_TIMEOUT(observedProgress(), 46000);
    QVERIFY(snapshot(&reopened, "06-reports-and-evidence.png"));
}

void DashboardTest::verificationConfigurationChoices()
{
    const QDir checkoutRoot(connection_.repository);
    QVERIFY(checkoutRoot.mkpath("scripts"));
    QFile script(checkoutRoot.filePath("scripts/run-verification.ps1"));
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.close();
    const auto other = root_.filePath("Other checkout");
    QSettings preferences(root_.filePath("verification-options.ini"), QSettings::IniFormat);
    const QJsonArray registered{
        QJsonObject{{"path", connection_.repository}},
        QJsonObject{{"path", other}}
    };
    preferences.setValue("workspace/repositories", QJsonDocument(registered).toJson(QJsonDocument::Compact));
    for (bool benchmark : {false, true}) {
        std::unique_ptr<VerificationWorkspace> page(makeVerificationWorkspace(connection_, false, benchmark, preferences, nullptr));
        page->show();
        page->findChild<QToolButton *>("verificationConfiguration")->click();
        auto *checkout = page->findChild<QComboBox *>("verificationRepositoryChoices");
        auto *commit = page->findChild<QLineEdit *>("verificationRevision");
        auto *profile = page->findChild<QComboBox *>("verificationProductProfileChoices");
        auto *compiler = page->findChild<QComboBox *>("verificationEngineChoices");
        QVERIFY(checkout->isEditable() && commit && !commit->isReadOnly() && profile->isEditable() && compiler->isEditable());
        const auto current = QDir(connection_.repository).filePath("current.json");
        const auto previous = QDir(connection_.repository).filePath("previous.json");
        QTRY_COMPARE(profile->count(), 1);
        QCOMPARE(profile->itemText(0), QDir::toNativeSeparators(current));
        profile->setCurrentIndex(0);
        QCOMPARE(profile->currentText(), QDir::toNativeSeparators(current));
        commit->setText(QString(40, 'b'));
        QCOMPARE(commit->text(), QString(40, 'b'));
        QCOMPARE(profile->itemText(0), QDir::toNativeSeparators(previous));
        QVERIFY(profile->currentText().isEmpty());
        profile->setEditText(root_.filePath("manually-entered.json"));
        QCOMPARE(profile->currentText(), root_.filePath("manually-entered.json"));
        checkout->setCurrentIndex(checkout->findText(QDir::toNativeSeparators(other)));
        QVERIFY(checkout->currentIndex() >= 0);
        emit checkout->activated(checkout->currentIndex());
        QTRY_COMPARE(commit->text(), QString(40, 'c'));
        QTRY_COMPARE(profile->count(), 1);
        QCOMPARE(profile->itemText(0), QDir::toNativeSeparators(QDir(other).filePath("current.json")));
        commit->setText(QString(40, 'd'));
        QCOMPARE(commit->text(), QString(40, 'd'));
        QCOMPARE(profile->count(), 0);
        checkout->setEditText(connection_.repository);
        QTRY_COMPARE(commit->text(), QString(40, 'a'));
        QTRY_COMPARE(profile->count(), 1);
        QCOMPARE(profile->itemText(0), QDir::toNativeSeparators(current));
    }
}

static QByteArray revisionFixtureGit(const QString &path, const QStringList &args, const QByteArray &input = {})
{
    QProcess git;
    git.setWorkingDirectory(path);
    git.start("git", args);
    if (!input.isEmpty()) git.write(input);
    git.closeWriteChannel();
    if (!git.waitForFinished(25000) || git.exitStatus() != QProcess::NormalExit || git.exitCode() != 0) return {};
    return "OK\n" + git.readAllStandardOutput().trimmed();
}

static bool importRevisionFixture(const QString &path, int count)
{
    if (revisionFixtureGit(path, {"init", "--quiet", "--template="}).isEmpty()
        || revisionFixtureGit(path, {"symbolic-ref", "HEAD", "refs/heads/main"}).isEmpty()) return false;
    QByteArray stream;
    const auto commit = [&stream](const char *ref, qint64 time, const QByteArray &subject) {
        stream += QByteArray("commit ") + ref + "\ncommitter Fixture <fixture@example.invalid> "
            + QByteArray::number(time) + " +0000\ndata " + QByteArray::number(subject.size()) + '\n' + subject + "\n\n";
    };
    for (int i = 0; i < count; ++i)
        commit("refs/heads/main", 1700000000 + i, i == 0 ? QByteArray("Old searchable subject") : "Fixture change " + QByteArray::number(i));
    commit("refs/remotes/local/archived", 1700100000, "Ref-only revision");
    stream += "done\n";
    return !revisionFixtureGit(path, {"fast-import", "--quiet", "--done"}, stream).isEmpty();
}

void DashboardTest::revisionPickerHistory()
{
    QTemporaryDir large(root_.filePath("revision-large-XXXXXX"));
    QTemporaryDir other(root_.filePath("revision-other-XXXXXX"));
    QTemporaryDir unborn(root_.filePath("revision-empty-XXXXXX"));
    QVERIFY(large.isValid() && other.isValid() && unborn.isValid());
    QVERIFY(importRevisionFixture(large.path(), 3000));
    QVERIFY(importRevisionFixture(other.path(), 2));
    QVERIFY(!revisionFixtureGit(unborn.path(), {"init", "--quiet", "--template="}).isEmpty());
    const auto gitSha = [](const QString &path, const QString &ref) {
        return QString::fromLatin1(revisionFixtureGit(path, {"rev-parse", ref}).mid(3));
    };
    const auto head = gitSha(large.path(), "HEAD");
    const auto oldest = gitSha(large.path(), "HEAD~2999");
    QCOMPARE(head.size(), 40);
    QCOMPARE(oldest.size(), 40);

    DashboardRevisionPicker picker("fixtureRevision", false);
    picker.resize(570, 36);
    picker.setRepository(large.path());
    picker.editor()->setText(head);
    picker.show();
    picker.findChild<QToolButton *>("fixtureRevisionDropdown")->click();
    auto *list = picker.findChild<QListView *>("revisionCommitList");
    auto *search = picker.findChild<QLineEdit *>("revisionSearch");
    auto *status = picker.findChild<QLabel *>("revisionPickerStatus");
    QVERIFY(list && search && status);
    bool heartbeat = false;
    QTimer::singleShot(0, &picker, [&] { heartbeat = true; });
    QTRY_VERIFY(heartbeat);
    QTRY_COMPARE(list->model()->rowCount(), 3001);
    const auto first = [&] { return list->model()->index(0, 0); };
    QVERIFY(first().data().toString().contains("Ref-only revision"));
    QCOMPARE(list->model()->index(1, 0).data(Qt::UserRole).toString(), head);
    QVERIFY(list->model()->index(1, 0).data().toString().startsWith("HEAD"));
    search->setText("SEARCHABLE subject");
    QTRY_COMPARE(list->model()->rowCount(), 1);
    QCOMPARE(first().data(Qt::UserRole).toString(), oldest);
    search->setText(oldest.toUpper());
    QTRY_COMPARE(status->text(), "1 commit");
    QCOMPARE(first().data(Qt::UserRole).toString(), oldest);
    search->setText(oldest.mid(14, 18));
    QTRY_COMPARE(status->text(), "1 commit");
    QCOMPARE(first().data(Qt::UserRole).toString(), oldest);
    QTest::keyClick(search, Qt::Key_Return);
    QTRY_COMPARE(picker.editor()->text(), oldest);
    picker.findChild<QToolButton *>("fixtureRevisionDropdown")->click();
    search->setText("no matching local revision");
    QTRY_COMPARE(status->text(), "No matching commits.");
    search->clear();
    picker.refresh(true);
    picker.setRepository(other.path());
    QTRY_COMPARE(list->model()->rowCount(), 3);
    if (!list->isVisible()) picker.findChild<QToolButton *>("fixtureRevisionDropdown")->click();
    const auto otherHead = gitSha(other.path(), "HEAD");
    QCOMPARE(list->model()->index(1, 0).data(Qt::UserRole).toString(), otherHead);
    QVERIFY(!revisionFixtureGit(other.path(), {"-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
        "commit", "--allow-empty", "--no-gpg-sign", "-m", "Fresh local commit"}).isEmpty());
    picker.findChild<QToolButton *>("revisionRefresh")->click();
    QTRY_COMPARE(list->model()->rowCount(), 4);
    search->setText("FRESH LOCAL");
    QTRY_COMPARE(list->model()->rowCount(), 1);
    QVERIFY(first().data().toString().startsWith("HEAD"));
    picker.setRepository(unborn.path());
    QTRY_COMPARE(status->text(), "This checkout has no commits.");
    picker.setRepository(unborn.filePath("unavailable"));
    QTRY_VERIFY(status->text().startsWith("Unable to read"));
}

void DashboardTest::benchmarkWorkspaceLayout()
{
    const QDir checkout(connection_.repository);
    QVERIFY(checkout.mkpath("scripts"));
    QFile script(checkout.filePath("scripts/run-verification.ps1"));
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.close();
    QFile marker(checkout.filePath("benchmark-layout-fixture"));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.close();
    const auto cleanup = qScopeGuard([&marker] { marker.remove(); });
    QSettings preferences(root_.filePath("benchmark-layout.ini"), QSettings::IniFormat);
    preferences.setValue("appearance/mode", "dark");
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection_, preferences);
    window.resize(1920, 1080);
    window.show();
    window.findChild<QListWidget *>("navigation")->setCurrentRow(7);
    auto *page = window.findChild<QWidget *>("benchmarkWorkspace");
    QVERIFY(page);
    auto *setup = page->findChild<QScrollArea *>("benchmarkSetupScroll");
    auto *tabs = page->findChild<QTabWidget *>("benchmarkWorkspaceTabs");
    auto *measurements = page->findChild<QScrollArea *>("benchmarkMeasurementsScroll");
    auto *comparison = page->findChild<QScrollArea *>("benchmarkCompareScroll");
    auto *dialog = page->findChild<QDialog *>("benchmarkConfigurationDialog");
    auto *configuration = page->findChild<QToolButton *>("verificationConfiguration");
    QVERIFY(setup && tabs && measurements && comparison && dialog && configuration);
    QVERIFY(!dialog->isVisible() && !setup->isVisible());
    configuration->click();
    QTRY_VERIFY(dialog->isVisible() && setup->isVisible());
    QCOMPARE(dialog->windowTitle(), QString("Measurement Setup"));
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_UX_OUTPUT");
    const auto capture = [&](const QString &name) {
        return evidence.isEmpty() || window.grab().save(QDir(evidence).filePath(name));
    };
    const auto bounds = [page](QWidget *widget) { return QRect(widget->mapTo(page, QPoint{}), widget->size()); };
    auto *preview = page->findChild<QPushButton *>("verificationPreview");
    auto *run = page->findChild<QPushButton *>("verificationRun");
    page->findChild<QPushButton *>("verificationDiscover")->click();
    QTRY_VERIFY2(preview->isEnabled(), qPrintable(page->findChild<QLabel *>("verificationStatus")->text()));
    preview->click();
    QTRY_VERIFY(run->isEnabled());
    const auto *exactPreview = dialog->findChild<QPlainTextEdit *>("benchmarkConfigurationPreview");
    QVERIFY(exactPreview->isVisible());
    QVERIFY(exactPreview->toPlainText().contains("fixture-benchmark"));
    if (!evidence.isEmpty())
        QVERIFY(dialog->grab().save(QDir(evidence).filePath("benchmark-measurement-setup.png")));
    QTimer::singleShot(0, &window, [] {
        if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            prompt->button(QMessageBox::Yes)->click();
    });
    run->click();
    QVERIFY(!dialog->isVisible());
    QTRY_VERIFY(measurements->findChild<QWidget *>("benchmarkSamplePlot"));
    auto *chart = measurements->findChild<QWidget *>("benchmarkSamplePlot");
    for (const auto &size : {QSize(1920, 1080), QSize(1280, 720)}) {
        window.resize(size);
        QCoreApplication::processEvents();
        QCOMPARE(window.size(), size);
        const auto tabBounds = bounds(tabs);
        const auto headerBounds = bounds(configuration->parentWidget());
        QVERIFY(tabBounds.top() > headerBounds.top());
        QVERIFY(qAbs(tabBounds.width() - headerBounds.width()) < 3);
        QVERIFY(tabBounds.width() >= page->width() - 32);
        QVERIFY(measurements->viewport()->width() >= tabBounds.width() - 50);
        QCOMPARE(measurements->horizontalScrollBar()->maximum(), 0);
        auto *card = chart->parentWidget();
        auto *detail = card->findChild<QLabel *>("verificationMetricDetail");
        QVERIFY(detail);
        QTRY_VERIFY(detail->geometry().top() >= chart->geometry().bottom());
        QVERIFY(card->rect().contains(detail->geometry()));
        QVERIFY(!setup->isVisible());
        QVERIFY(capture(QString("benchmark-measurements-%1.png").arg(size.width())));
    }
    tabs->setCurrentIndex(1);
    page->findChild<QPushButton *>("verificationHistory")->click();
    auto *savedRun = page->findChild<QComboBox *>("verificationHistoryRun");
    QTRY_VERIFY(savedRun->findData(QString(32, 'a')) >= 0);
    savedRun->setCurrentIndex(savedRun->findData(QString(32, 'a')));
    page->findChild<QPushButton *>("verificationInspect")->click();
    QTRY_VERIFY(comparison->findChild<QWidget *>("benchmarkSamplePlot"));
    auto *savedChart = comparison->findChild<QWidget *>("benchmarkSamplePlot");
    QVERIFY(capture("benchmark-compare-1280.png"));
    tabs->setCurrentIndex(0);
    QCOMPARE(measurements->findChild<QWidget *>("benchmarkSamplePlot"), chart);
    tabs->setCurrentIndex(1);
    QCOMPARE(comparison->findChild<QWidget *>("benchmarkSamplePlot"), savedChart);
    QCOMPARE(savedRun->currentData().toString(), QString(32, 'a'));
    window.resize(900, 500);
    QCoreApplication::processEvents();
    QVERIFY(!setup->isVisible() && comparison->viewport()->height() > 0);
    configuration->click();
    QTRY_VERIFY(dialog->isVisible());
    dialog->resize(500, 300);
    QTRY_VERIFY(setup->verticalScrollBar()->maximum() > 0);
    dialog->findChild<QPushButton *>("benchmarkConfigurationClose")->click();
    QVERIFY(!dialog->isVisible());
    QCOMPARE(tabs->currentIndex(), 1);
    QCOMPARE(comparison->findChild<QWidget *>("benchmarkSamplePlot"), savedChart);
}

void DashboardTest::telemetryCharts()
{
    DashboardTelemetryGrid dashboard(false);
    dashboard.resize(800, 680);
    QVERIFY(dashboard.addSeries({"Latency", "ms", {8, 11, 10, 15, 9}, {"a", "b", "c", "d", "e"}, {1, 2, 3, 4, 5}, "CPU"}));
    QVERIFY(dashboard.addOutcome("Outcomes", {8, 1, 1, 0}, {"Passed", "Failed", "Skipped", "Other"}));
    QVERIFY(dashboard.addRanges("History", {{2, 4, 7, 10}, {3, 5, 6, 8}}, {"first", "second"}));
    QVERIFY(!dashboard.addSeries({"Unavailable", "ms", {}, {}, {}, {}}));
    dashboard.show();
    QTest::qWait(30);
    const auto selectors = dashboard.findChildren<QComboBox *>();
    QCOMPARE(selectors.size(), 1);
    QCOMPARE(selectors.first()->count(), 8);
    auto *plot = dashboard.findChild<QWidget *>("verificationMetricPlot");
    QVERIFY(plot);
    QList<QImage> rendered;
    for (int index = 0; index < selectors.first()->count(); ++index) {
        selectors.first()->setCurrentIndex(index);
        const auto image = plot->grab().toImage();
        QVERIFY(!image.isNull());
        QVERIFY2(!rendered.contains(image), qPrintable(selectors.first()->currentText()));
        rendered.append(image);
        auto *legend = dashboard.findChild<QLabel *>("verificationChartLegend");
        QVERIFY(legend && !legend->text().isEmpty());
        QVERIFY(plot->accessibleDescription().contains("X") && plot->accessibleDescription().contains("ms"));
    }
    dashboard.findChild<QPushButton *>("verificationMetricData")->click();
    auto *table = dashboard.findChild<QTableWidget *>("verificationMetricDataTable");
    QVERIFY(table);
    QCOMPARE(table->rowCount(), 5);
    QCOMPARE(table->item(0, 1)->text(), "a");
    QCOMPARE(table->item(0, 2)->text(), "8");
    QCOMPARE(table->columnCount(), 4);
    qobject_cast<QDialog *>(table->window())->accept();

    DashboardTelemetryGrid edgeCases(false);
    QVERIFY(edgeCases.addSeries({"Zero", "ms", {0}, {"warmup"}, {}, {}, "Execution step number", "One observation"}));
    QVERIFY(edgeCases.addSeries({"Constant", "count", {4, 4, 4}, {"a", "b", "c"}, {}, {}, "Suite number", {}}));
    QVERIFY(edgeCases.addSeries({"Missing", "ms", {1, std::numeric_limits<double>::quiet_NaN(), 3}, {"a", "b", "c"}, {}, {}, "Sample number", {}}));
    edgeCases.resize(1100, 620);
    edgeCases.show();
    QCoreApplication::processEvents();
    const auto edgeSelectors = edgeCases.findChildren<QComboBox *>("verificationChartStyle");
    QCOMPARE(edgeSelectors.size(), 3);
    QCOMPARE(edgeSelectors.at(0)->currentData().toString(), "bar");
    QCOMPARE(edgeSelectors.at(2)->currentData().toString(), "bar");
    const auto enabled = [](QComboBox *selector, const QString &style) {
        return selector->model()->flags(selector->model()->index(selector->findData(style), 0)).testFlag(Qt::ItemIsEnabled);
    };
    for (auto *selector : edgeSelectors)
        for (const auto &style : {"line", "step", "area", "box", "heatmap", "bar", "histogram", "scatter"})
            QVERIFY(enabled(selector, style));
    for (auto *selector : edgeSelectors) {
        QCOMPARE(selector->count(), 8);
        for (int index = 0; index < selector->count(); ++index) {
            selector->setCurrentIndex(index);
            QVERIFY(!edgeCases.grab().isNull());
        }
        selector->setCurrentIndex(selector->findData("bar"));
    }
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_UX_OUTPUT");
    if (!evidence.isEmpty()) {
        QVERIFY(dashboard.grab().save(QDir(evidence).filePath("metric-chart-modes.png")));
        QVERIFY(edgeCases.grab().save(QDir(evidence).filePath("metric-chart-edge-cases.png")));

        DashboardTelemetryGrid modes(false);
        const DashboardMetricSeries sample{"Sample duration", "ms", {12, 24, 16, 28, 19, 32, 15, 22},
            {}, {}, {}, "Measured sample number", "Recorded elapsed time per sample"};
        for (const auto &style : {"line", "step", "area", "scatter", "histogram", "box", "heatmap", "bar"})
            QVERIFY(modes.addSeries(sample, style));
        modes.resize(1160, 1640);
        modes.show();
        QCoreApplication::processEvents();
        QVERIFY(modes.grab().save(QDir(evidence).filePath("metric-chart-all-styles-light.png")));
        auto dark = modes.palette();
        for (const auto role : {QPalette::Window, QPalette::Base, QPalette::Button})
            dark.setColor(role, QColor("#172433"));
        for (const auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
            dark.setColor(role, QColor("#e5eef7"));
        dark.setColor(QPalette::Highlight, QColor("#39a9da"));
        modes.setPalette(dark);
        QCoreApplication::processEvents();
        QVERIFY(modes.grab().save(QDir(evidence).filePath("metric-chart-all-styles-dark.png")));
    }
}

void DashboardTest::popupAndSingleObservationTheme()
{
    QTemporaryDir history(root_.filePath("revision-appearance-XXXXXX"));
    QVERIFY(history.isValid() && importRevisionFixture(history.path(), 3));
    const QDir checkout(connection_.repository);
    QVERIFY(checkout.mkpath("scripts"));
    QFile script(checkout.filePath("scripts/run-verification.ps1"));
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.close();
    QFile layoutMarker(checkout.filePath("benchmark-layout-fixture"));
    QFile singleMarker(checkout.filePath("benchmark-single-observation-fixture"));
    QVERIFY(layoutMarker.open(QIODevice::WriteOnly));
    QVERIFY(singleMarker.open(QIODevice::WriteOnly));
    layoutMarker.close();
    singleMarker.close();
    const auto cleanup = qScopeGuard([&] { layoutMarker.remove(); singleMarker.remove(); });
    const auto originalPalette = QApplication::palette();
    const auto restorePalette = qScopeGuard([&] { QApplication::setPalette(originalPalette); });
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_UX_OUTPUT");
    for (const auto &mode : {QString("light"),QString("dark")}) {
        // Emulate an OS palette opposite the Dashboard's selected appearance.
        QPalette system = originalPalette;
        const QColor systemBase(mode == "light" ? "#161b22" : "#f6f7fa");
        const QColor systemInk(mode == "light" ? "#e6eef9" : "#142335");
        for (auto role : {QPalette::Window,QPalette::Base,QPalette::Button})
            system.setColor(role,systemBase);
        for (auto role : {QPalette::Text,QPalette::WindowText,QPalette::ButtonText})
            system.setColor(role,systemInk);
        system.setColor(QPalette::Highlight,QColor("#dcecff"));
        system.setColor(QPalette::HighlightedText,Qt::white);
        QApplication::setPalette(system);

        QSettings preferences(root_.filePath("popup-"+mode+".ini"),QSettings::IniFormat);
        preferences.setValue("appearance/mode",mode);
        preferences.setValue("autoRefresh",false);
        Dashboard window(connection_,preferences);
        window.resize(1280,720);
        window.show();
        QTest::qWait(40);
        auto *nav = window.findChild<QListWidget *>("navigation");
        QVERIFY(nav);
        for (const int pageIndex : {6,7}) {
            nav->setCurrentRow(pageIndex);
            const QString workspace = pageIndex == 6 ? "testingWorkspace" : "benchmarkWorkspace";
            auto *page = window.findChild<QWidget *>(workspace);
            QVERIFY(page);
            auto *configuration = page->findChild<QToolButton *>("verificationConfiguration");
            QVERIFY(configuration);
            configuration->click();
            auto *compiler = page->findChild<QComboBox *>("verificationEngineChoices");
            auto *browseCompiler = page->findChild<QPushButton *>("verificationBrowseEngine");
            QVERIFY(compiler && compiler->isVisible());
            QVERIFY(browseCompiler && browseCompiler->isVisible());
            QVERIFY(!page->findChild<QPushButton *>("verificationUseRegistry"));
            auto *commit = page->findChild<DashboardRevisionPicker *>();
            QVERIFY(commit && commit->isVisible());
            commit->setRepository(history.path());
            const auto original = commit->editor()->text();
            commit->findChild<QToolButton *>("verificationRevisionDropdown")->click();
            auto *view = commit->findChild<QListView *>("revisionCommitList");
            QTRY_VERIFY(view->isVisible());
            QTRY_VERIFY(view->model()->rowCount() >= 2);
            const auto target = view->model()->index(1,0);
            QTest::keyClick(commit->findChild<QLineEdit *>("revisionSearch"), Qt::Key_Down);
            QTest::keyClick(view, Qt::Key_Down);
            QTRY_COMPARE(view->currentIndex(),target);
            view->scrollTo(target);
            const QRect row = view->visualRect(target);
            QVERIFY(row.isValid());
            QTest::qWait(50);

            const QPixmap rendered = view->viewport()->grab();
            const qreal scale = rendered.devicePixelRatio();
            const QRect content = row.adjusted(7,3,-7,-3);
            const auto pixels = rendered.copy(QRect(qRound(content.x()*scale),qRound(content.y()*scale),
                qRound(content.width()*scale),qRound(content.height()*scale))).toImage();
            QVERIFY(!pixels.isNull());
            QHash<QRgb,int> colors;
            for (int y=0;y<pixels.height();++y)
                for (int x=0;x<pixels.width();++x) ++colors[pixels.pixel(x,y)];
            const auto background = std::max_element(colors.cbegin(),colors.cend());
            QVERIFY(background != colors.cend());
            const auto backgroundColor = QColor::fromRgba(background.key());
            int readablePixels = 0;
            for (auto it=colors.cbegin();it!=colors.cend();++it)
                if (DashboardColorContrast::contrastRatio(QColor::fromRgba(it.key()),backgroundColor) >= 4.5)
                    readablePixels += it.value();
            QVERIFY2(readablePixels > 20,qPrintable(mode+" "+workspace+" selected row must have visible text"));
            if (!evidence.isEmpty())
                QVERIFY(view->window()->grab().save(QDir(evidence).filePath(workspace+"-popup-hover-"+mode+".png")));
            view->window()->hide();
            QCOMPARE(commit->editor()->text(), original);
            auto *dialog = page->findChild<QDialog *>(pageIndex == 6 ? "testingConfigurationDialog" : "benchmarkConfigurationDialog");
            QVERIFY(dialog && dialog->isVisible());
            if (pageIndex == 6) {
                dialog->accept();
                continue;
            }

            auto *preview = page->findChild<QPushButton *>("verificationPreview");
            auto *run = page->findChild<QPushButton *>("verificationRun");
            page->findChild<QPushButton *>("verificationDiscover")->click();
            QTRY_VERIFY(preview->isEnabled());
            preview->click();
            QTRY_VERIFY(run->isEnabled());
            QTimer::singleShot(0,&window,[] {
                if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    prompt->button(QMessageBox::Yes)->click();
            });
            run->click();
            auto *scroll = page->findChild<QScrollArea *>("benchmarkMeasurementsScroll");
            QTRY_VERIFY(scroll->findChild<QToolButton *>("benchmarkExecutionDiagnostics"));
            auto *logs = page->findChild<QPushButton *>("verificationLiveLogs");
            QTRY_VERIFY(logs && logs->isEnabled());
            logs->click();
            auto *logDialog = page->findChild<QDialog *>("verificationRunLogsDialog");
            QVERIFY(logDialog && logDialog->isVisible());
            auto *logOutput = logDialog->findChild<QPlainTextEdit *>("verificationLiveLogOutput");
            QTRY_VERIFY(logOutput->toPlainText().contains("run-start"));
            QFile log(checkout.filePath(QString(32,'f')+"/run-events.jsonl"));
            QVERIFY(log.open(QIODevice::Append));
            log.write("{\"event\":\"sample-recorded\"}\n");
            log.close();
            QTRY_VERIFY(logOutput->toPlainText().contains("sample-recorded"));
            if (!evidence.isEmpty()) QVERIFY(logDialog->grab().save(QDir(evidence).filePath("live-run-logs-"+mode+".png")));
            logDialog->accept();
            scroll->findChild<QToolButton *>("benchmarkExecutionDiagnostics")->click();
            QTRY_VERIFY(scroll->findChild<QWidget *>("verificationMetricPlot"));
            auto *plot = scroll->findChild<QWidget *>("verificationMetricPlot");
            auto *selector = plot->parentWidget()->findChild<QComboBox *>("verificationChartStyle");
            QVERIFY(selector);
            QCOMPARE(selector->count(),8);
            scroll->ensureWidgetVisible(plot->parentWidget());
            QList<QImage> renderedModes;
            for (const auto &style : {"line","step","area","bar","histogram","box","heatmap","scatter"}) {
                const int index = selector->findData(style);
                QVERIFY(index >= 0);
                const auto item = selector->model()->index(index,0);
                QVERIFY(item.flags().testFlag(Qt::ItemIsEnabled));
                selector->showPopup();
                auto *items = selector->view();
                QTRY_VERIFY(items->isVisible());
                items->scrollTo(item);
                const auto row = items->visualRect(item);
                QTest::mouseClick(items->viewport(),Qt::LeftButton,Qt::NoModifier,row.center());
                QTRY_COMPARE(selector->currentData().toString(),QString(style));
                QCoreApplication::processEvents();
                auto *legend = plot->parentWidget()->findChild<QLabel *>("verificationChartLegend");
                QVERIFY(legend && legend->height() >= legend->heightForWidth(legend->width()));
                const auto image = plot->grab().toImage();
                QVERIFY(!image.isNull());
                if (QString(style) == "bar") {
                    const auto accent=window.property("dashboardChartAccent").value<QColor>();
                    QVERIFY(accent.isValid());
                    int opaqueAccent=0;
                    for (int y=0;y<image.height();++y)
                        for (int x=0;x<image.width();++x)
                            if (image.pixelColor(x,y) == accent) ++opaqueAccent;
                    QVERIFY2(opaqueAccent > 150, "Chart bars must use the Dashboard accent, not the popup selection color");
                }
                QVERIFY2(!renderedModes.contains(image),style);
                renderedModes.append(image);
                if (!evidence.isEmpty())
                    QVERIFY(plot->parentWidget()->grab().save(QDir(evidence).filePath("single-"+mode+"-"+QString(style)+".png")));
            }
            selector->setCurrentIndex(selector->findData("bar"));
            if (!evidence.isEmpty())
                QVERIFY(window.grab().save(QDir(evidence).filePath("single-benchmark-dashboard-"+mode+".png")));
        }
    }
}

void DashboardTest::operationalControls()
{
    const auto fixtureDir = QDir(connection_.repository);
    QVERIFY(fixtureDir.mkpath("scripts"));
    for (const auto &name : {"scripts/development-plan.ps1", "scripts/run-verification.ps1"}) {
        QFile script(fixtureDir.filePath(name));
        QVERIFY(script.open(QIODevice::WriteOnly));
    }
    QSettings preferences(root_.filePath("operational.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection_, preferences);
    window.show();
    auto *nav = window.findChild<QListWidget *>("navigation");
    nav->setCurrentRow(2);
    auto *planning = window.findChild<QWidget *>("planningWorkspace");
    QVERIFY(planning);
    auto *git = planning->findChild<QPushButton *>("planGit");
    QTRY_VERIFY(git->isEnabled());
    git->click();
    QVERIFY(planning->findChild<QDialog *>("planGitDialog")->isVisible());
    auto *state = planning->findChild<QLabel *>("planningSyncStatus");
    auto *preview = planning->findChild<QPushButton *>("planningPreviewCommit");
    auto *apply = planning->findChild<QPushButton *>("planningApplyPublication");
    QTRY_VERIFY(state->text().contains("Modified"));
    QVERIFY(!apply->isEnabled());
    QVERIFY(preview->isEnabled());
    preview->click();
    QTRY_VERIFY(apply->isEnabled());
    auto *records = planning->findChild<QListWidget *>("planningPendingRecords");
    QCOMPARE(records->count(), 1);
    QVERIFY(records->isVisible());
    QVERIFY(!planning->findChild<QLabel *>("planningSyncEmpty")->isVisible());
    records->item(0)->setCheckState(Qt::Unchecked);
    QVERIFY(!preview->isEnabled());
    QVERIFY(!apply->isEnabled());
    auto *syncRefresh = planning->findChild<QPushButton *>("planningSyncRefresh");
    syncRefresh->click();
    QTRY_VERIFY(syncRefresh->isEnabled());
    QCOMPARE(records->item(0)->checkState(), Qt::Unchecked);
    QFile conflict(fixtureDir.filePath("planning-conflict"));
    QVERIFY(conflict.open(QIODevice::WriteOnly));
    conflict.close();
    syncRefresh->click();
    QTRY_COMPARE(state->text(), "Conflicting");
    QVERIFY(!preview->isVisible() && !apply->isVisible());
    QVERIFY(planning->findChild<QLabel *>("planningSyncBlockers")->text().contains("history diverged"));
    QVERIFY(conflict.remove());
    syncRefresh->click();
    QTRY_VERIFY(preview->isEnabled());
    preview->click();
    QTRY_VERIFY(apply->isEnabled());
    QTimer::singleShot(0, &window, [] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->button(QMessageBox::Cancel)->click();
    });
    apply->click();
    QVERIFY(apply->isEnabled());
    QCOMPARE(state->text(), "Modified");
    QTimer::singleShot(0, &window, [] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->button(QMessageBox::Yes)->click();
    });
    apply->click();
    planning->findChild<QPushButton *>("planGitClose")->click();
    nav->setCurrentRow(6);
    QTRY_COMPARE(state->text(), "Published");

    auto *testing = window.findChild<QWidget *>("testingWorkspace");
    QVERIFY(testing);
    auto *configuration = testing->findChild<QToolButton *>("verificationConfiguration");
    QVERIFY(configuration && configuration->isVisible());
    const auto *configuredRepo = testing->findChild<QLineEdit *>("verificationRepository");
    QVERIFY(!configuredRepo->isVisible());
    configuration->click();
    QVERIFY(configuredRepo->isVisible());
    auto *configurationDialog = testing->findChild<QDialog *>("testingConfigurationDialog");
    QVERIFY(configurationDialog && configurationDialog->isVisible());
    auto *selector = testing->findChild<QComboBox *>("verificationCapability");
    auto *profile = testing->findChild<QLineEdit *>("verificationProductProfile");
    auto *previewRun = testing->findChild<QPushButton *>("verificationPreview");
    auto *run = testing->findChild<QPushButton *>("verificationRun");
    QTRY_VERIFY(profile->isEnabled());
    profile->setText(root_.filePath("reviewed-product.json"));
    configurationDialog->accept();
    testing->findChild<QPushButton *>("verificationDiscover")->click();
    QTRY_COMPARE(selector->currentData().toString(), "product-checked-test");
    QVERIFY(previewRun->isEnabled());
    previewRun->click();
    QTRY_VERIFY(run->isEnabled());
    profile->setText(root_.filePath("another-product.json"));
    QVERIFY(!run->isEnabled());
    QVERIFY(!previewRun->isEnabled());
    testing->findChild<QPushButton *>("verificationDiscover")->click();
    auto *repair = testing->findChild<QPushButton *>("verificationRecovery");
    QTRY_VERIFY(repair->isVisible());
    const auto checkout = QDir(connection_.repository);
    QFile manifest(checkout.filePath("package.json"));
    QVERIFY(manifest.open(QIODevice::WriteOnly));
    manifest.write(R"JSON({"scripts":{"test:review":"node --test tests/example.js"}})JSON");
    manifest.close();
    preferences.setValue("workspace/tools/node", connection_.shell);
    repair->click();
    auto *tools = window.findChild<ToolsWorkspace *>();
    QVERIFY(tools && testing->isVisible());
    auto *profileTabs = testing->findChild<QTabWidget *>("testingWorkspaceTabs");
    QCOMPARE(profileTabs->currentWidget()->objectName(), "testingProductProfiles");
    tools->setRepository({connection_.repository, QString(40, 'b'), {}});
    auto *editor = window.findChild<QWidget *>("testingProfileEditor");
    QVERIFY(editor->isVisible() && testing->isAncestorOf(editor));
    auto *suggestions = editor->findChild<QComboBox *>("repositoryWorkloadSuggestions");
    QTRY_VERIFY_WITH_TIMEOUT(suggestions->findText("Node.js · test:review") >= 0, 8000);
    const int suggested = suggestions->findText("Node.js · test:review");
    suggestions->setCurrentIndex(suggested);
    editor->findChild<QPushButton *>("useRepositoryWorkload")->click();
    QCOMPARE(editor->findChild<QComboBox *>("productProfileSelector")->currentText(), "test:review");
    QCOMPARE(QDir::fromNativeSeparators(editor->findChild<QLineEdit *>("productProfileExecutable")->text()),
             QDir::fromNativeSeparators(connection_.shell));
    nav->setCurrentRow(7);
    auto *benchmark = window.findChild<QWidget *>("benchmarkWorkspace");
    QVERIFY(benchmark && benchmark->isVisible());
    auto *benchmarkHistory = benchmark->findChild<QTabWidget *>("benchmarkWorkspaceTabs");
    QVERIFY(benchmarkHistory);
    auto *benchmarkConfiguration = benchmark->findChild<QToolButton *>("verificationConfiguration");
    auto *benchmarkRepository = benchmark->findChild<QLineEdit *>("verificationRepository");
    auto *benchmarkCancel = benchmark->findChild<QPushButton *>("verificationCancel");
    QVERIFY(benchmarkConfiguration && benchmarkRepository && benchmarkCancel);
    QVERIFY(!benchmarkRepository->isVisible());
    benchmarkConfiguration->click();
    QVERIFY(benchmarkRepository->isVisible());
    benchmark->findChild<QPushButton *>("benchmarkConfigurationClose")->click();
    QVERIFY(!benchmarkRepository->isVisible());
    benchmarkHistory->setCurrentIndex(1);
    benchmarkHistory->findChild<QPushButton *>("verificationHistory")->click();
    auto *candidate = benchmarkHistory->findChild<QComboBox *>("verificationHistoryRun");
    const auto measured = QString(32, 'a');
    QTRY_VERIFY(candidate->findData(measured) >= 0);
    candidate->setCurrentIndex(candidate->findData(measured));
    auto *trend = benchmarkHistory->findChild<QPushButton *>("verificationBenchmarkTrend");
    QTRY_VERIFY(trend->isEnabled());
    trend->click();
    auto *trendDialog = window.findChild<QDialog *>("benchmarkHistoryTrend");
    QVERIFY(trendDialog);
    auto *trendTable = trendDialog->findChild<QTableWidget *>();
    QCOMPARE(trendTable->rowCount(), 2);
    QCOMPARE(trendTable->item(0, 2)->text(), "20");
    QCOMPARE(trendTable->item(1, 2)->text(), "15");
    trendDialog->findChild<QPushButton *>("benchmarkTrendClose")->click();
    candidate->setCurrentIndex(candidate->findData(QString(32, 'c')));
    QVERIFY(!trend->isEnabled());
    candidate->setCurrentIndex(candidate->findData(measured));
    benchmarkHistory->findChild<QPushButton *>("verificationInspect")->click();
    QTRY_VERIFY(benchmarkHistory->findChild<QPushButton *>("benchmarkInspectSamples"));
    QTRY_VERIFY(benchmarkHistory->findChild<QWidget *>("benchmarkSamplePlot"));
    benchmarkHistory->findChild<QPushButton *>("benchmarkInspectSamples")->click();
    auto *samples = benchmark->findChild<QTableWidget *>("benchmarkSamples");
    auto *samplePage = benchmark->findChild<QSpinBox *>("benchmarkSamplePage");
    QVERIFY(samples && samplePage);
    QCOMPARE(samples->rowCount(), 50);
    QCOMPARE(samplePage->maximum(), 3);
    samplePage->setValue(3);
    QCOMPARE(samples->rowCount(), 3);
    QCOMPARE(samples->item(2, 0)->text(), "103");
    QCOMPARE(samples->item(2, 1)->text(), "25.75");
    benchmark->findChild<QPushButton *>("benchmarkSamplesClose")->click();
    nav->setCurrentRow(0);
    QVERIFY(!testing->isVisible());
    nav->setCurrentRow(6);
    QVERIFY(testing->isVisible());
    QCOMPARE(testing->findChild<QLineEdit *>("verificationProductProfile")->text(), root_.filePath("another-product.json"));
}

void DashboardTest::referenceLibrary_data()
{
    QTest::addColumn<bool>("vietnamese");
    QTest::newRow("en-light") << false;
    QTest::newRow("vi-dark") << true;
}

void DashboardTest::referenceLibrary()
{
    QFETCH(bool, vietnamese);
    const QDir checkout(connection_.repository);
    const auto marker = checkout.filePath("reference-library-fixture");
    const auto trace = checkout.filePath("reference-requests.log");
    const auto cleanup = qScopeGuard([&] { QFile::remove(marker); QFile::remove(trace); });
    { QFile flag(marker); QVERIFY(flag.open(QIODevice::WriteOnly)); }
    const auto requests = [&] {
        QFile file(trace);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    QSettings preferences(root_.filePath(QString("references-%1.ini").arg(QTest::currentDataTag())), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", vietnamese);
    preferences.setValue("appearance/mode", vietnamese ? "dark" : "light");
    preferences.setValue("fontSize", vietnamese ? 15 : 11);
    Dashboard window(connection_, preferences);
    const auto space = window.screen()->availableGeometry().size() - QSize(25, 45);
    window.resize(QSize(1320, 780).boundedTo(space).expandedTo(QSize(1050, 640)));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *navigation = window.findChild<QListWidget *>("navigation");
    window.findChild<QPushButton *>("workspaceSearch")->click();
    auto *globalSearch = window.findChild<QLineEdit *>("workspaceSearchInput");
    auto *searchFeedback = window.findChild<QLabel *>("workspaceSearchFeedback");
    QVERIFY(globalSearch && searchFeedback);
    globalSearch->setText("Global navigation marker");
    QTRY_VERIFY_WITH_TIMEOUT(searchFeedback->text().contains("(1/1)"), 10000);
    QCOMPARE(requests().count("Rules\n"), 0);
    QTest::keyClick(globalSearch, Qt::Key_Escape);
    navigation->setCurrentRow(9);
    auto *view = window.findChild<QWidget *>("referenceLibrary");
    QVERIFY(view);
    auto *tree = view->findChild<QTreeWidget *>("referenceTree");
    auto *search = view->findChild<QLineEdit *>("referenceSearch");
    auto *browser = view->findChild<QTextBrowser *>("referenceMarkdown");
    auto *splitter = view->findChild<QSplitter *>("referenceSplitter");
    auto *english = view->findChild<QPushButton *>("referenceEnglish");
    auto *translation = view->findChild<QPushButton *>("referenceVietnamese");
    auto *technical = view->findChild<QToolButton *>("referenceTechnical");
    QVERIFY(tree && search && browser && splitter && english && translation && technical);
    QCOMPARE(search->maximumWidth(), 320);
    QTRY_VERIFY_WITH_TIMEOUT(browser->toPlainText().contains("Agent instructions"), 10000);
    QCOMPARE(tree->topLevelItemCount(), 5);
    const int originalHeightLimit = tree->maximumHeight();
    tree->setMaximumHeight(tree->header()->height() + 60);
    auto *treeBar = dashboardVerticalScrollBar(tree);
    QVERIFY(treeBar != tree->verticalScrollBar());
    QTRY_VERIFY(treeBar->isVisible() && treeBar->maximum() > 0);
    QCOMPARE(treeBar->geometry().top(), tree->viewport()->geometry().top());
    QCOMPARE(tree->header()->geometry().right(), tree->viewport()->geometry().right());
    QCOMPARE(tree->viewport()->geometry().right(), tree->contentsRect().right());
    treeBar->setValue(treeBar->maximum());
    QCOMPARE(tree->verticalScrollBar()->value(), treeBar->maximum());
    treeBar->setValue(treeBar->minimum());
    QCOMPARE(tree->visualItemRect(tree->topLevelItem(0)).top(), 0);
    QVERIFY(tree->visualItemRect(tree->topLevelItem(0)).bottom() < tree->viewport()->height());
    tree->setMaximumHeight(originalHeightLimit);
    for (int i = 0; i < 5; ++i) {
        QCOMPARE(tree->topLevelItem(i)->childCount(), i == 3 ? 2 : 1);
        QCOMPARE(tree->topLevelItem(i)->text(1), i == 3 ? QString("2") : QString("1"));
        QVERIFY(!tree->topLevelItem(i)->icon(0).isNull());
    }
    auto *architecture = tree->topLevelItem(1)->child(0);
    const auto verificationItem = [tree] {
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole) == "verification-skill") return *it;
        return static_cast<QTreeWidgetItem *>(nullptr);
    };
    auto *verification = verificationItem();
    QVERIFY(verification);
    bool foundReadme = false;
    for (QTreeWidgetItemIterator it(tree); *it; ++it) {
        if ((*it)->text(0) != "README") continue;
        foundReadme = (*it)->parent()->text(0) == "Examples" && (*it)->parent()->parent()->text(0) == "Verification";
    }
    QVERIFY(foundReadme);
    QVERIFY(tree->findItems("Skill directory index", Qt::MatchExactly | Qt::MatchRecursive).isEmpty());
    auto *category = view->findChild<QComboBox *>("referenceCategoryFilter");
    auto *title = view->findChild<QLabel *>("referenceDocumentTitle");
    QVERIFY(category && title);
    tree->setCurrentItem(architecture);
    QTRY_VERIFY(browser->toPlainText().contains(vietnamese ? "Chính sách kiến trúc" : "Architecture policy"));
    if (vietnamese) QVERIFY(translation->isChecked());
    else QVERIFY(english->isChecked());
    QVERIFY(browser->isReadOnly() && !browser->openLinks() && !browser->openExternalLinks());
    QVERIFY(browser->toPlainText().contains("Reference example"));
    QVERIFY(browser->toPlainText().contains("<img src="));
    QVERIFY(!browser->toHtml().contains("<img src="));
    QCOMPARE(browser->document()->resource(QTextDocument::ImageResource, QUrl("file:///local.png"))
                 .value<QImage>().size(), QSize(1, 1));
    QVERIFY(!technical->isChecked());
    technical->click();
    auto *copySource = view->findChild<QPushButton *>("referenceCopySource");
    QVERIFY(copySource && copySource->isVisible());
    if (QGuiApplication::platformName() == "offscreen") {
        copySource->click();
        QVERIFY(QApplication::clipboard()->text().contains(connection_.revision));
        QVERIFY(QApplication::clipboard()->text().contains(QString(64, 'c')));
    }
    technical->click();
    browser->verticalScrollBar()->setValue(60);
    const int readingPosition = browser->verticalScrollBar()->value();
    QVERIFY(readingPosition > 0);
    QVERIFY(title->isVisible() && title->text().contains(vietnamese ? "kiến trúc" : "Architecture"));
    category->setCurrentIndex(category->findData("skills"));
    QVERIFY(architecture->isHidden() && title->isVisible());
    QCOMPARE(browser->verticalScrollBar()->value(), readingPosition);
    category->setCurrentIndex(0);
    auto *rules = tree->topLevelItem(2);
    rules->setExpanded(false);
    search->setText("VERIFY");
    QVERIFY(architecture->isHidden());
    QVERIFY(browser->toPlainText().contains(vietnamese ? "Chính sách kiến trúc" : "Architecture policy"));
    search->setText("verification");
    QVERIFY(!verification->isHidden());
    tree->setCurrentItem(verification);
    QTRY_VERIFY(browser->toPlainText().contains("Verification"));
    QVERIFY(!translation->isEnabled());
    if (vietnamese)
        QVERIFY(view->findChild<QLabel *>("referenceReaderStatus")->text().contains("bản dịch"));
    search->clear();
    QVERIFY(!rules->isExpanded());
    const auto beforeCache = requests();
    tree->setCurrentItem(architecture);
    QCOMPARE(browser->verticalScrollBar()->value(), readingPosition);
    QCOMPARE(requests(), beforeCache);

    auto *refresh = view->findChild<QPushButton *>("referenceRefresh");
    QVERIFY(refresh);
    refresh->click();
    QTRY_VERIFY_WITH_TIMEOUT(requests().size() > beforeCache.size(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(browser->toPlainText().contains(vietnamese ? "Chính sách kiến trúc" : "Architecture policy"), 10000);
    QVERIFY(!tree->topLevelItem(2)->isExpanded());
    QCOMPARE(browser->verticalScrollBar()->value(), readingPosition);

    // Force an uncached slow read after refreshing the other selection.
    tree->setCurrentItem(verificationItem());
    QTRY_VERIFY(browser->toPlainText().contains("Verification"));
    const auto beforeRefresh = requests();
    refresh->click();
    QTRY_VERIFY_WITH_TIMEOUT(requests().size() > beforeRefresh.size(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(browser->toPlainText().contains("Verification"), 10000);
    tree->setCurrentItem(tree->topLevelItem(1)->child(0));
    english->click();
    QTRY_VERIFY(requests().endsWith("architecture\n"));
    tree->setCurrentItem(verificationItem());
    QTest::qWait(650);
    QVERIFY(browser->toPlainText().contains("Verification"));
    QVERIFY(!browser->toPlainText().contains("Architecture policy"));

    search->setText("verification");
    window.findChild<QPushButton *>("workspaceSearch")->click();
    auto *results = window.findChild<QListWidget *>("workspaceSearchResults");
    QVERIFY(results);
    globalSearch->setText("Global navigation marker");
    QTRY_VERIFY_WITH_TIMEOUT(results->count() > 0, 10000);
    QTRY_VERIFY(searchFeedback && searchFeedback->text().contains("(1/1)"));
    QTRY_VERIFY(searchFeedback->text().contains(vietnamese ? "Đã bao phủ đầy đủ" : "coverage is complete"));
    results->setCurrentRow(0);
    QTest::keyClick(globalSearch, Qt::Key_Return);
    QTRY_VERIFY(browser->toPlainText().contains("Chính sách kiến trúc"));
    QVERIFY(search->text().isEmpty());
    QVERIFY(translation->isChecked());
    QCOMPARE(browser->textCursor().selectedText(), QString("Global navigation marker"));
    QVERIFY(title->isVisible());
    QTest::keyClick(browser, Qt::Key_F, Qt::ControlModifier);
    auto *find = view->findChild<QLineEdit *>("referenceFind");
    QTRY_VERIFY(find && find->isVisible());
    find->setText("Reference example");
    QTest::keyClick(find, Qt::Key_Return);
    QCOMPARE(browser->textCursor().selectedText(), QString("Reference example"));
    QTest::keyClick(find, Qt::Key_Escape);
    QVERIFY(!find->isVisible());

    tree->setCurrentItem(verificationItem());
    QTRY_VERIFY(browser->toPlainText().contains("Verification"));
    tree->setCurrentItem(tree->topLevelItem(1)->child(0));
    QTRY_VERIFY(browser->toPlainText().contains("Architecture policy"));
    translation->click();
    QTRY_VERIFY(browser->toPlainText().contains("Chính sách kiến trúc"));
    tree->setCurrentItem(verificationItem());
    QTRY_VERIFY(browser->toPlainText().contains("Verification"));
    QVERIFY(view->findChild<QLabel *>("referenceReaderStatus")->text().contains(vietnamese ? "bản dịch" : "translation unavailable"));
    tree->setCurrentItem(tree->topLevelItem(1)->child(0));
    QTRY_VERIFY(browser->toPlainText().contains("Chính sách kiến trúc"));
    QCOMPARE(preferences.value("references/readerLanguage").toString(), QString("vi"));

    const auto screenshots = qEnvironmentVariable("CIRNET_REFERENCE_SCREENSHOTS");
    if (!screenshots.isEmpty()) {
        QVERIFY(QGuiApplication::platformName() == "windows");
        QVERIFY(view->grab().save(QDir(screenshots).filePath(QString("references-%1-%2-wide.png")
            .arg(QTest::currentDataTag(), qEnvironmentVariable("QT_SCALE_FACTOR")))));
    }
    QCOMPARE(splitter->orientation(), Qt::Horizontal);
    const auto widths = splitter->sizes();
    QVERIFY(widths[0] > 0 && widths[0] < widths[1]);
    window.resize(760, 690);
    QTRY_COMPARE(splitter->orientation(), Qt::Vertical);
    QVERIFY(tree->width() <= view->width() && browser->width() <= view->width());
    const auto searchBounds = QRect(search->mapTo(view, QPoint{}), search->size());
    const auto categoryBounds = QRect(category->mapTo(view, QPoint{}), category->size());
    QVERIFY(!searchBounds.intersects(categoryBounds));
    QVERIFY(view->rect().contains(refresh->mapTo(view, refresh->rect().bottomRight())));
    if (!screenshots.isEmpty())
        QVERIFY(view->grab().save(QDir(screenshots).filePath(QString("references-%1-%2-compact.png")
            .arg(QTest::currentDataTag(), qEnvironmentVariable("QT_SCALE_FACTOR")))));
    search->setText("architecture");
    const auto selected = tree->currentItem();
    navigation->setCurrentRow(11);
    navigation->setCurrentRow(9);
    QCOMPARE(tree->currentItem(), selected);
    QCOMPARE(search->text(), QString("architecture"));
    window.close();

    auto changed = connection_;
    changed.revision = QString(40, 'e');
    Dashboard newRevision(changed, preferences);
    newRevision.show();
    const auto readsBeforePartial = requests().count("Rules\n");
    newRevision.findChild<QPushButton *>("workspaceSearch")->click();
    newRevision.findChild<QLineEdit *>("workspaceSearchInput")->setText("Global navigation marker");
    const auto *partialFeedback = newRevision.findChild<QLabel *>("workspaceSearchFeedback");
    QTRY_VERIFY_WITH_TIMEOUT(partialFeedback->text().contains("(1/2)"), 10000);
    QVERIFY(partialFeedback->text().contains(vietnamese ? "có giới hạn" : "is limited"));
    QCOMPARE(requests().count("Rules\n"), readsBeforePartial + 1);
    QTest::keyClick(newRevision.findChild<QLineEdit *>("workspaceSearchInput"), Qt::Key_Escape);
    newRevision.findChild<QListWidget *>("navigation")->setCurrentRow(9);
    auto *newReader = newRevision.findChild<QTextBrowser *>("referenceMarkdown");
    QVERIFY(newReader);
    QTRY_VERIFY_WITH_TIMEOUT(newReader->toPlainText().contains("Pinned eeeeeeee"), 10000);
}

void DashboardTest::nativeReferenceLibrary()
{
    const auto output = qEnvironmentVariable("CIRNET_REFERENCE_SCREENSHOTS");
    const auto path = qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY");
    if (output.isEmpty() || path.isEmpty()) QSKIP("No pinned checkout selected for native reference review.");
    QCOMPARE(QGuiApplication::platformName(), QString("windows"));
    const DashboardConnection source{path, qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"), {}, false};
    for (const bool vi : {false, true}) {
        QSettings settings(root_.filePath(vi ? "reference-live-vi.ini" : "reference-live-en.ini"), QSettings::IniFormat);
        settings.setValue("autoRefresh", false);
        settings.setValue("vietnamese", vi);
        settings.setValue("appearance/mode", vi ? "dark" : "light");
        settings.setValue("fontSize", vi ? 15 : 11);
        Dashboard window(source, settings);
        window.resize(QSize(1320, 800).boundedTo(window.screen()->availableGeometry().size() - QSize(25, 45)));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.findChild<QListWidget *>("navigation")->setCurrentRow(9);
        auto *view = window.findChild<QWidget *>("referenceLibrary");
        QVERIFY(view);
        auto *tree = view->findChild<QTreeWidget *>("referenceTree");
        auto *reader = view->findChild<QTextBrowser *>("referenceMarkdown");
        QVERIFY(tree && reader);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItem(1)->childCount(), 15000);
        for (int i = 0; i < tree->topLevelItemCount(); ++i) QVERIFY(tree->topLevelItem(i)->childCount());
        tree->setCurrentItem(tree->topLevelItem(1)->child(0));
        QTRY_VERIFY_WITH_TIMEOUT(reader->toPlainText().contains(vi ? "kiến trúc" : "Architecture", Qt::CaseInsensitive), 15000);
        QVERIFY(view->findChild<QPushButton *>(vi ? "referenceVietnamese" : "referenceEnglish")->isChecked());
        QVERIFY(view->grab().save(QDir(output).filePath(QString("reference-live-%1-%2.png")
            .arg(vi ? "vi-dark" : "en-light", qEnvironmentVariable("QT_SCALE_FACTOR")))));
        if (!vi) {
            QTreeWidgetItem *continuity = nullptr;
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
                if ((*it)->data(0, Qt::UserRole) == "docs/task-continuity.md") continuity = *it;
            QVERIFY(continuity);
            tree->setCurrentItem(continuity);
            QTRY_VERIFY_WITH_TIMEOUT(reader->toPlainText().contains("Receiving Agent"), 15000);
            auto before = reader->document()->find("Only support handoffs between accounts");
            const auto table = reader->document()->find("Source Agent");
            const auto after = reader->document()->find("Agent Family verification is intended");
            QVERIFY(!before.isNull() && !table.isNull() && !after.isNull());
            reader->setTextCursor(before);
            reader->ensureCursorVisible();
            const auto adjust = reader->cursorRect(before).top() - reader->fontMetrics().height() * 3;
            auto *scrollbar = reader->verticalScrollBar();
            scrollbar->setValue(scrollbar->value() + adjust);
            QCoreApplication::processEvents();
            const auto beforeRect = reader->cursorRect(before);
            const auto tableRect = reader->cursorRect(table);
            const auto afterRect = reader->cursorRect(after);
            QVERIFY(reader->viewport()->rect().contains(beforeRect.center()));
            QVERIFY(tableRect.top() > beforeRect.top() && tableRect.top() - beforeRect.top() < reader->fontMetrics().height() * 6);
            QVERIFY(afterRect.top() > tableRect.top() && afterRect.top() - tableRect.top() < reader->fontMetrics().height() * 13);
            QVERIFY(view->grab().save(QDir(output).filePath(QString("reference-continuity-scroll-%1.png")
                .arg(qEnvironmentVariable("QT_SCALE_FACTOR")))));
        }
    }
}

void DashboardTest::checkpointExpiry()
{
    QSettings preferences(root_.filePath("checkpoint-expiry.ini"), QSettings::IniFormat);
    int verifyRequests = 0;
    std::unique_ptr<QWidget> workspace(makeCheckpointWorkspace(connection_.repository, preferences, nullptr,
        [] {}, [&](const QString &) { ++verifyRequests; }, [] {}, 1800));
    auto *rows = workspace->findChild<QListWidget *>("checkpointList");
    QVERIFY(rows);
    const auto row = [](const QString &task, const QString &id, int saved) {
        return QJsonObject{{"TaskId", task}, {"CheckpointId", id}, {"SavedAtUnixMs", saved}, {"AgentFamily", "codex"}};
    };
    const auto a = row("first", QString(32, 'a'), 2);
    const auto b = row("second", QString(32, 'b'), 1);
    const auto response = [](const QJsonObject &data) {
        return QJsonObject{{"sections", QJsonArray{QJsonObject{{"id", "Task Continuity"}, {"status", "PASS"}, {"data", data}}}}};
    };
    const auto discovery = response({{"discovery", QJsonObject{{"Status", "AMBIGUOUS"}, {"Candidates", QJsonArray{a, b}}}}});
    const auto inspection = [&](QJsonObject candidate, const QString &head) {
        candidate.insert("Ready", true);
        candidate.insert("CanContinue", false);
        candidate.insert("IntegrityStatus", "PASS");
        candidate.insert("Git", QJsonObject{{"Matches", true}, {"Current", QJsonObject{{"head", head}}}});
        return response({{"verification", candidate}});
    };
    updateCheckpointWorkspace(workspace.get(), discovery, {}, false, false);
    QCOMPARE(rows->count(), 2);
    const auto id = [rows](int index) { return rows->item(index)->data(Qt::UserRole).toString(); };
    const auto stale = [rows](int index) { return rows->item(index)->text().contains("Inspection stale"); };
    const auto currentStatus = [&] {
        QStringList result;
        const auto *readiness = workspace->findChild<QWidget *>("checkpointCurrentReadiness");
        for (const auto *badge : readiness->findChildren<QLabel *>("badge")) result.append(badge->text());
        return result;
    };
    const auto first = inspection(a, QString(40, 'd'));
    const auto second = inspection(b, QString(40, 'd'));
    QCOMPARE(currentStatus(), QStringList(7, "Not inspected"));
    QVERIFY(beginCheckpointInspection(workspace.get(), id(0)));
    QCOMPARE(currentStatus(), QStringList(7, "Verifying"));
    finishCheckpointInspection(workspace.get(), first, {});
    QTest::qWait(650);
    QVERIFY(beginCheckpointInspection(workspace.get(), id(1)));
    finishCheckpointInspection(workspace.get(), second, {});
    rows->setCurrentRow(0);
    QTRY_VERIFY_WITH_TIMEOUT(stale(0), 2400);
    QVERIFY(!stale(1));
    QCOMPARE(currentStatus(), QStringList(7, "Stale"));
    QTRY_VERIFY_WITH_TIMEOUT(stale(1), 2400);
    QCOMPARE(verifyRequests, 0);

    QVERIFY(beginCheckpointInspection(workspace.get(), id(0)));
    finishCheckpointInspection(workspace.get(), first, {});
    QVERIFY(beginCheckpointInspection(workspace.get(), id(1)));
    finishCheckpointInspection(workspace.get(), inspection(b, QString(40, 'e')), {});
    QVERIFY(stale(0));
    QVERIFY(!stale(1));

    QVERIFY(beginCheckpointInspection(workspace.get(), id(1)));
    updateCheckpointWorkspace(workspace.get(), discovery, {}, true, false);
    finishCheckpointInspection(workspace.get(), second, {});
    QVERIFY(stale(1));
    QCOMPARE(currentStatus(), QStringList(7, "Stale"));
    QCOMPARE(verifyRequests, 0);
}

void DashboardTest::checkpointWorkspace_data()
{
    QTest::addColumn<bool>("vietnamese");
    QTest::newRow("en-light") << false;
    QTest::newRow("vi-dark-large") << true;
}

void DashboardTest::checkpointWorkspace()
{
    QFETCH(bool, vietnamese);
    const QDir checkout(connection_.repository);
    const auto marker = checkout.filePath("checkpoint-workspace");
    const auto trace = checkout.filePath("checkpoint-requests.log");
    const auto cleanup = qScopeGuard([&] { QFile::remove(marker); QFile::remove(trace); });
    { QFile flag(marker); QVERIFY(flag.open(QIODevice::WriteOnly)); }
    QSettings preferences(root_.filePath(QString("checkpoints-%1.ini").arg(QTest::currentDataTag())), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", vietnamese);
    preferences.setValue("appearance/mode", vietnamese ? "dark" : "light");
    preferences.setValue("fontSize", vietnamese ? 15 : 11);
    Dashboard window(connection_, preferences);
    window.resize(QSize(1220, 730).boundedTo(window.screen()->availableGeometry().size() - QSize(25, 45)));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *navigation = window.findChild<QListWidget *>("navigation");
    navigation->setCurrentRow(5);
    auto *view = window.findChild<QWidget *>("checkpointWorkspace");
    QVERIFY(view);
    auto *rows = view->findChild<QListWidget *>("checkpointList");
    auto *search = view->findChild<QLineEdit *>("checkpointSearch");
    auto *family = view->findChild<QComboBox *>("checkpointAgentFamily");
    auto *split = view->findChild<QSplitter *>("checkpointSplitter");
    auto *refresh = view->findChild<QPushButton *>("checkpointRefresh");
    QVERIFY(rows && search && family && split && refresh);
    QCOMPARE(search->maximumWidth(), 320);
    QVERIFY(!view->findChild<QPushButton *>("checkpointContext"));
    QTRY_COMPARE_WITH_TIMEOUT(rows->count(), 3, 10000);
    const auto requestLog = [&] {
        QFile file(trace);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    QCOMPARE(requestLog(), QByteArray("discover\n"));
    const auto verify = [&] { return view->findChild<QPushButton *>("verifyCheckpointCandidate"); };
    QVERIFY(verify() && verify()->isEnabled());
    const auto first = rows->item(0)->data(Qt::UserRole).toString();
    rows->setCurrentRow(2);
    QVERIFY(rows->currentItem()->text().contains(vietnamese ? "Định danh trùng lặp" : "Ambiguous identity"));
    QVERIFY(!verify()->isEnabled());
    family->setCurrentIndex(family->findData("claude-code"));
    QCOMPARE(rows->count(), 1);
    QVERIFY(rows->currentItem()->text().contains("Claude Code"));
    search->setText("no such task");
    QTRY_COMPARE(rows->count(), 0);
    search->clear();
    family->setCurrentIndex(0);
    QTRY_COMPARE(rows->count(), 3);
    rows->setCurrentRow(0);
    QCOMPARE(rows->currentItem()->data(Qt::UserRole).toString(), first);
    QCOMPARE(requestLog(), QByteArray("discover\n"));

    verify()->click();
    QVERIFY(rows->currentItem()->text().contains(vietnamese ? "Đang kiểm chứng" : "Verifying"));
    QTRY_VERIFY_WITH_TIMEOUT(rows->currentItem()->text().contains(vietnamese ? "Chỉ khôi phục" : "Recovery only"), 10000);
    const auto visibleText = [&](QString message) {
        for (const auto *label : view->findChildren<QLabel *>())
            if (label->isVisible() && label->text().contains(message, Qt::CaseInsensitive)) return true;
        return false;
    };
    QVERIFY(visibleText("Fixture saved progress"));
    QVERIFY(visibleText(vietnamese ? "Chưa cấp quyền" : "Not authorized"));
    QVERIFY(visibleText(vietnamese ? "Không đạt" : "Failed"));
    QVERIFY(visibleText(vietnamese ? "Chưa sẵn sàng" : "Not ready"));
    QVERIFY(!visibleText("fixture/rules.md"));
    auto *metadata = view->findChild<QToolButton *>("checkpointTechnical");
    QVERIFY(metadata && !metadata->isChecked());
    metadata->click();
    QVERIFY(visibleText(first.section('@', -1)));
    for (const auto &value : {"fixture/rules.md", "fixture/changed.txt", "criterion-a", "fixture/review.txt", "Fixture reconciliation"})
        QVERIFY(visibleText(value));
    QVERIFY(!visibleText("\"priorCheckpointId\""));
    if (QGuiApplication::platformName() == "offscreen") {
        for (auto *button : view->findChildren<QPushButton *>()) {
            if (button->accessibleName() != (vietnamese ? "Sao chép Mã checkpoint" : "Copy Checkpoint ID")) continue;
            button->click();
            break;
        }
        QCOMPARE(QApplication::clipboard()->text(), first.section('@', -1));
    }
    const auto output = qEnvironmentVariable("CIRNET_PROGRESS_SCREENSHOTS");
    if (!output.isEmpty()) QVERIFY(window.grab().save(QDir(output).filePath(QString("checkpoint-detail-%1.png").arg(QTest::currentDataTag()))));

    search->setText("first-task");
    QTRY_COMPARE(rows->count(), 1);
    refresh->click();
    QTRY_VERIFY(refresh->isEnabled());
    QCOMPARE(rows->currentItem()->data(Qt::UserRole).toString(), first);
    QCOMPARE(search->text(), "first-task");
    QVERIFY(rows->currentItem()->text().contains(vietnamese ? "Kiểm chứng đã cũ" : "stale"));
    QVERIFY(visibleText(vietnamese ? "Dữ liệu lịch sử" : "Historical"));
    const auto *readiness = view->findChild<QWidget *>("checkpointCurrentReadiness");
    QVERIFY(readiness);
    for (const auto *badge : readiness->findChildren<QLabel *>("badge"))
        QCOMPARE(badge->text(), vietnamese ? QString::fromUtf8("Đã cũ") : QString("Stale"));
    QCOMPARE(requestLog(), QByteArray("discover\n") + first.toUtf8() + "\ndiscover\n");
    window.resize(840, 700);
    QTRY_COMPARE(split->orientation(), Qt::Vertical);
    QVERIFY(rows->isVisible() && split->widget(1)->isVisible());
    if (!output.isEmpty()) QVERIFY(window.grab().save(QDir(output).filePath(QString("checkpoint-narrow-%1.png").arg(QTest::currentDataTag()))));
}

void DashboardTest::progressActivity()
{
    QTemporaryDir storage(root_.filePath("progress-activity-XXXXXX"));
    QVERIFY(storage.isValid());
    const QDir root(storage.path());
    const QString shared = ".cirnet/tasks/cirnet-shared-repository";
    const QString scoped = ".cirnet/tasks/cirnet-testing";
    QVERIFY(root.mkpath(shared));
    QVERIFY(root.mkpath(scoped));
    const QByteArray older = "2026-12-01T01:00:00Z | task=older-task | repository=cirnet-testing\r\n";
    const QByteArray newer = "2026-12-15T12:01:01.1234567Z | task=regular-change | repository=cirnetlab/cirnet-testing"
                             " | files=desktop/dashboard.cpp | verification=Build PASS\r\n";
    const QByteArray legacy = "Legacy log entry without fields\r\n";
    const auto sharedPath = root.filePath(shared + "/source-update-history.log");
    {
        QFile log(sharedPath);
        QVERIFY(log.open(QIODevice::WriteOnly));
        QByteArray payload = older;
        // The page boundary falls inside a normal entry.
        const QByteArray filler = "2026-12-02T01:00:00Z | task=filler | files=" + QByteArray(970, 'a') + "\r\n";
        for (int i = 0; i < 300; ++i) payload += filler;
        payload += newer + legacy;
        QCOMPARE(log.write(payload), payload.size());
    }
    {
        QFile log(root.filePath(scoped + "/source-update-history.log"));
        QVERIFY(log.open(QIODevice::WriteOnly));
        QCOMPARE(log.write(newer), newer.size());
    }

    const QDir checkout(connection_.repository);
    QVERIFY(checkout.mkpath("scripts"));
    const auto script = checkout.filePath("scripts/development-plan.ps1");
    const auto marker = checkout.filePath("activity-progress");
    const bool hadScript = QFile::exists(script);
    const auto cleanup = qScopeGuard([&] {
        if (!hadScript) QFile::remove(script);
        QFile::remove(marker);
    });
    for (const auto &path : {hadScript ? QString{} : script, marker}) {
        if (path.isEmpty()) continue;
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    QSettings preferences(root.filePath("preferences.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    auto connection = connection_;
    connection.storageRoot = storage.path();
    Dashboard window(connection, preferences);
    const auto resizeProgress = [&window](int width, int height) {
        auto size = QSize(width, height);
        if (QGuiApplication::platformName() == "windows")
            size = size.boundedTo(window.screen()->availableGeometry().size() - QSize(48, 56));
        window.resize(size);
    };
    resizeProgress(1440, 850);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.findChild<QListWidget *>("navigation")->setCurrentRow(4);
    auto *modes = window.findChild<QTabBar *>("progressModeTabs");
    auto *olderButton = window.findChild<QPushButton *>("progressLoadOlder");
    auto *updates = window.findChild<QListWidget *>("progressUpdates");
    auto *repository = window.findChild<QComboBox *>("progressRepository");
    auto *search = window.findChild<QLineEdit *>("progressSearch");
    auto *scope = window.findChild<QLabel *>("progressStatus");
    auto *split = window.findChild<QSplitter *>("progressSplitter");
    QVERIFY(modes && olderButton && updates && repository && search && scope && split);
    QCOMPARE(modes->count(), 2);
    QVERIFY(modes->tabRect(1).right() < modes->width());
    QTRY_COMPARE(updates->count(), 3);
    const auto rowCenter = [&window](const QWidget *control) { return control->mapTo(&window, control->rect().center()).y(); };
    QVERIFY(search->width() >= 180 && search->width() <= 280);
    QRect previous = search->geometry();
    for (const auto *id : {"progressRepository", "progressPeriod", "progressTimeZone", "progressPlan",
                           "progressStatusFilter"}) {
        auto *control = window.findChild<QWidget *>(id);
        QVERIFY(control && control->isVisible());
        const auto next = control->geometry();
        QCOMPARE(next.height(), previous.height());
        QVERIFY(next.top() > previous.bottom()
                || (next.top() == previous.top() && next.left() > previous.right()));
        QVERIFY(window.rect().contains(QRect(control->mapTo(&window, QPoint{}), control->size())));
        previous = next;
    }
    const auto *refreshControl = window.findChild<QPushButton *>("progressRefresh");
    QVERIFY(refreshControl && qAbs(rowCenter(refreshControl) - rowCenter(search)) <= 1);
    QCOMPARE(repository->count(), 2);
    QCOMPARE(repository->itemData(1).toString(), "cirnetlab/cirnet-testing");
    QVERIFY(updates->item(1)->text().contains("Archived plan title"));
    QVERIFY(updates->item(1)->text().contains("Implemented · Archived plan"));
    QVERIFY(updates->item(2)->text().contains("Original plan title"));
    QVERIFY(updates->item(2)->text().contains("Reported verified"));
    const auto screenshotRoot = qEnvironmentVariable("CIRNET_PROGRESS_SCREENSHOTS");
    if (!screenshotRoot.isEmpty())
        QVERIFY(window.grab().save(QDir(screenshotRoot).filePath("development-updates-timeline.png")));

    const auto sharedGeometry = [&window] {
        QList<QRect> result;
        for (const auto *id : {"progressSearch", "progressRepository", "progressPeriod", "progressTimeZone", "progressRefresh"}) {
            const auto *control = window.findChild<QWidget *>(id);
            result.append(control->geometry());
        }
        return result;
    };
    const auto wideToolbar = sharedGeometry();
    modes->setCurrentIndex(1);
    QTRY_COMPARE(sharedGeometry(), wideToolbar);
    QVERIFY(olderButton->isVisible());
    QVERIFY(scope->text().contains("Older entries available"));
    QVERIFY(updates->isVisible() && split->widget(1)->isVisible());
    QCOMPARE(updates->currentItem()->data(Qt::UserRole).toJsonObject().value("task").toString(), "regular-change");
    const auto hasVisibleLabel = [&](const QString &text) {
        for (const auto *label : split->widget(1)->findChildren<QLabel *>())
            if (label->isVisible() && label->text() == text) return true;
        return false;
    };
    QVERIFY(hasVisibleLabel("Build PASS"));
    QVERIFY(hasVisibleLabel("desktop/dashboard.cpp"));
    auto *metadata = window.findChild<QToolButton *>("progressTechnical");
    QVERIFY(metadata && !metadata->isChecked());
    metadata->click();
    QVERIFY(hasVisibleLabel("2026-12-15T12:01:01.1234567Z"));
    if (!screenshotRoot.isEmpty()) {
        QTRY_VERIFY(updates->verticalScrollBar()->maximum() > 0);
        QTest::qWait(150);
        QVERIFY(window.grab().save(QDir(screenshotRoot).filePath("source-updates-timeline.png")));
    }

    QTRY_VERIFY(updates->verticalScrollBar()->maximum() > 210);
    auto *scrolledItem = updates->item(10);
    QVERIFY(scrolledItem && scrolledItem->data(Qt::UserRole).isValid());
    updates->setCurrentItem(scrolledItem);
    updates->scrollToItem(scrolledItem, QAbstractItemView::PositionAtTop);
    const auto scrolledOffset = scrolledItem->data(Qt::UserRole).toJsonObject().value("sourceOffset");
    const int sourceScroll = updates->verticalScrollBar()->value();
    QVERIFY(sourceScroll > 0);
    modes->setCurrentIndex(0);
    modes->setCurrentIndex(1);
    QTRY_COMPARE(updates->verticalScrollBar()->value(), sourceScroll);
    QCOMPARE(updates->currentItem()->data(Qt::UserRole).toJsonObject().value("sourceOffset"), scrolledOffset);

    search->setText("older-task");
    QTRY_COMPARE(updates->count(), 0);
    olderButton->click();
    QTRY_COMPARE(updates->count(), 2);
    QVERIFY(!olderButton->isVisible());
    QCOMPARE(updates->currentItem()->data(Qt::UserRole).toJsonObject().value("task").toString(), "older-task");
    window.findChild<QPushButton *>("progressRefresh")->click();
    QCOMPARE(updates->currentItem()->data(Qt::UserRole).toJsonObject().value("task").toString(), "older-task");
    QVERIFY(!olderButton->isVisible());
    search->setText("legacy log");
    QTRY_VERIFY(hasVisibleLabel("Legacy log entry without fields"));
    QVERIFY(!hasVisibleLabel("Build PASS"));

    search->clear();
    repository->setCurrentIndex(repository->findData("cirnetlab/cirnet-testing"));
    QCOMPARE(updates->count(), 2);
    QCOMPARE(repository->count(), 2);
    modes->setCurrentIndex(0);
    modes->setCurrentIndex(1);
    QCOMPARE(repository->currentData().toString(), "cirnetlab/cirnet-testing");
    QCOMPARE(updates->count(), 2);

    {
        QFile log(root.filePath(scoped + "/source-update-history.log"));
        QVERIFY(log.open(QIODevice::Append));
        const QByteArray edges =
            "2026-12-14T16:59:59.999Z | task=before\n"
            "2026-12-14T17:00:00Z | task=first\n"
            "2026-12-15T16:59:59.999Z | task=last\n"
            "2026-12-15T17:00:00Z | task=after\n";
        QCOMPARE(log.write(edges), edges.size());
    }
    auto *refresh = window.findChild<QPushButton *>("progressRefresh");
    auto *date = window.findChild<QComboBox *>("progressPeriod");
    auto *plan = window.findChild<QComboBox *>("progressPlan");
    auto *reported = window.findChild<QComboBox *>("progressStatusFilter");
    auto *zone = window.findChild<QComboBox *>("progressTimeZone");
    QVERIFY(refresh && date && plan && reported && zone);
    QVERIFY(zone->isVisible() && !plan->isVisible() && !reported->isVisible());
    QCOMPARE(zone->currentText(), "Asia/Ho_Chi_Minh");
    QCOMPARE(zone->toolTip(), zone->currentText());
    refresh->click();
    const int custom = date->findData(-1);
    QVERIFY(custom > 0);
    date->setCurrentIndex(custom);
    auto *range = window.findChild<QDialog *>("progressDateRange");
    QVERIFY(range && range->isVisible());
    auto *from = range->findChild<QDateEdit *>("progressDateFrom");
    auto *to = range->findChild<QDateEdit *>("progressDateTo");
    auto *apply = range->findChild<QPushButton *>("progressApplyDates");
    QVERIFY(from && to && apply);
    auto *calendar = from->calendarWidget();
    QVERIFY(calendar && calendar->objectName() == "progressRangeCalendar");
    QCOMPARE(calendar->verticalHeaderFormat(), QCalendarWidget::NoVerticalHeader);
    QTest::mouseClick(from, Qt::LeftButton, Qt::NoModifier, QPoint(from->width() - 15, from->height() / 2));
    QTRY_VERIFY(calendar->isVisible());
    QVERIFY(calendar->width() >= 312);
    if (!screenshotRoot.isEmpty())
        QVERIFY(calendar->grab().save(QDir(screenshotRoot).filePath("progress-date-calendar.png")));
    QTest::keyClick(calendar, Qt::Key_Escape);
    QTRY_VERIFY(!calendar->isVisible());
    QVERIFY(range->isVisible());
    if (!screenshotRoot.isEmpty())
        QVERIFY(range->grab().save(QDir(screenshotRoot).filePath("progress-date-range.png")));
    const QDate day(2026, 12, 15);
    from->setDate(day.addDays(1));
    to->setDate(day);
    QVERIFY(!apply->isEnabled());
    from->setDate(day);
    QVERIFY(apply->isEnabled());
    apply->click();
    const auto tasks = [updates] {
        QStringList names;
        for (int index = 0; index < updates->count(); ++index) {
            const auto payload = updates->item(index)->data(Qt::UserRole).toJsonObject();
            if (!payload.isEmpty()) names.append(payload.value("task").toString());
        }
        return names;
    };
    QCOMPARE(tasks(), QStringList({"last", "regular-change", "first"}));
    zone->setCurrentIndex(zone->findData(QByteArray("UTC")));
    QCOMPARE(tasks(), QStringList({"after", "last", "regular-change"}));
    zone->setCurrentIndex(zone->findData(QByteArray("Asia/Ho_Chi_Minh")));

    search->setText("regular");
    QTRY_COMPARE(tasks(), QStringList({"regular-change"}));
    modes->setCurrentIndex(0);
    QVERIFY(search->text().isEmpty());
    QCOMPARE(date->currentIndex(), 0);
    date->setCurrentIndex(custom);
    range = window.findChild<QDialog *>("progressDateRange");
    QVERIFY(range && range->isVisible());
    range->findChild<QDateEdit *>("progressDateFrom")->setDate(QDate(2026, 12, 16));
    range->findChild<QDateEdit *>("progressDateTo")->setDate(QDate(2026, 12, 16));
    range->findChild<QPushButton *>("progressApplyDates")->click();
    QCOMPARE(updates->count(), 3);
    QVERIFY(plan->isVisible() && reported->isVisible() && zone->isVisible());
    reported->setCurrentIndex(reported->findData("verified"));
    QCOMPARE(updates->count(), 2);
    const auto planId = updates->item(1)->data(Qt::UserRole).toJsonObject().value("planId").toString();
    QVERIFY(plan->findData(planId) > 0);
    plan->setCurrentIndex(plan->findData(planId));
    QCOMPARE(updates->count(), 2);
    reported->setCurrentIndex(reported->findData("implemented"));
    QCOMPARE(updates->count(), 0);
    plan->setCurrentIndex(0);
    QCOMPARE(updates->count(), 2);
    modes->setCurrentIndex(1);
    QCOMPARE(search->text(), "regular");
    QCOMPARE(date->currentIndex(), custom);
    QCOMPARE(tasks(), QStringList({"regular-change"}));
    QVERIFY(!window.findChild<QMenu *>("progressFilterMenu"));
    date->setCurrentIndex(0);
    repository->setCurrentIndex(0);
    search->clear();
    QTRY_VERIFY(updates->count() > 2);

    QVERIFY(olderButton->isVisible());
    auto *navigation = window.findChild<QListWidget *>("navigation");
    const auto selected = updates->currentItem();
    navigation->setCurrentRow(0);
    navigation->setCurrentRow(4);
    QCOMPARE(updates->currentItem(), selected);
    preferences.setValue("progress/horizontalTimelineShare", 35);
    resizeProgress(850, 720);
    QTRY_COMPARE(split->orientation(), Qt::Vertical);
    QVERIFY(split->widget(0)->isVisible() && split->widget(1)->isVisible());
    QCOMPARE(search->width(), 180);
    // Let the Dashboard settle its queued sidebar layout after the window resize.
    QTest::qWait(100);
    const auto narrowToolbar = sharedGeometry();
    modes->setCurrentIndex(0);
    QTRY_COMPARE(sharedGeometry(), narrowToolbar);
    modes->setCurrentIndex(1);
    QTRY_COMPARE(sharedGeometry(), narrowToolbar);
    for (auto *control : {static_cast<QWidget *>(search), static_cast<QWidget *>(repository),
                          static_cast<QWidget *>(date), static_cast<QWidget *>(zone), static_cast<QWidget *>(refresh)})
        QVERIFY(window.rect().contains(QRect(control->mapTo(&window, QPoint{}), control->size())));
    resizeProgress(1440, 850);
    QTRY_COMPARE(split->orientation(), Qt::Horizontal);
    const auto panes = split->sizes();
    const int ratio = panes[0] * 100 / (panes[0] + panes[1]);
    QVERIFY2(qAbs(ratio - 35) <= 2, qPrintable(QString("Timeline share was %1%").arg(ratio)));
    QVERIFY(QFile::remove(sharedPath));
    window.findChild<QPushButton *>("progressRefresh")->click();
    QVERIFY(scope->text().contains("unavailable"));
    QCOMPARE(updates->count(), 0);
}

void DashboardTest::localizedTextLayout_data()
{
    QTest::addColumn<bool>("vietnamese");
    QTest::addColumn<int>("fontSize");
    QTest::newRow("en-default") << false << 10;
    QTest::newRow("vi-default") << true << 10;
    QTest::newRow("en-large") << false << 16;
    QTest::newRow("vi-large") << true << 16;
}

void DashboardTest::localizedTextLayout()
{
    QFETCH(bool, vietnamese);
    QFETCH(int, fontSize);
    const QDir checkout(connection_.repository);
    QVERIFY(checkout.mkpath("scripts"));
    const auto planningScript = checkout.filePath("scripts/development-plan.ps1");
    const bool hadScript = QFile::exists(planningScript);
    const auto progressMarker = checkout.filePath("localized-progress");
    const auto cleanup = qScopeGuard([&] {
        if (!hadScript) QFile::remove(planningScript);
        QFile::remove(progressMarker);
    });
    for (const auto &path : {hadScript ? QString{} : planningScript, progressMarker}) {
        if (path.isEmpty()) continue;
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    QSettings preferences(root_.filePath(QStringLiteral("text-layout-%1.ini").arg(QTest::currentDataTag())),
                          QSettings::IniFormat);
    preferences.setValue("vietnamese", vietnamese);
    preferences.setValue("fontSize", fontSize);
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection_, preferences);
    window.resize(1600, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *navigation = window.findChild<QListWidget *>("navigation");
    QVERIFY(navigation);
    auto *overviewScope = window.findChild<QComboBox *>("overviewRepository");
    QVERIFY(overviewScope);
    for (int i = 0; i < 32; ++i) overviewScope->addItem(QString("Fixture repository %1").arg(i));
    for (auto *combo : {overviewScope, window.findChild<QComboBox *>("settingsFont")}) {
        QVERIFY(combo);
        if (combo != overviewScope) {
            navigation->setCurrentRow(11);
            window.findChild<QToolButton *>("settingsAdvanced")->click();
        }
        QVERIFY(combo->isVisible());
        combo->showPopup();
        auto *view = combo->view();
        QTRY_VERIFY(view->isVisible());
        QVERIFY(view->height() <= window.height() / 2);
        QTRY_VERIFY(view->verticalScrollBar()->isVisible());
        QVERIFY(view->verticalScrollBar()->maximum() > 0);
        view->scrollToBottom();
        QCOMPARE(view->verticalScrollBar()->value(), view->verticalScrollBar()->maximum());
        combo->hidePopup();
    }
    navigation->setCurrentRow(8);
    auto *reportTabs = window.findChild<QTabWidget *>("reportTabs");
    QVERIFY(reportTabs);
    reportTabs->setCurrentIndex(2);
    auto *activity = window.findChild<QWidget *>("monitoringActivity");
    QVERIFY(activity);
    auto *repository = activity->findChild<QComboBox *>("activityRepositoryFilter");
    QVERIFY(repository);
    QVERIFY(repository->findData("*") >= 0);
    repository->setCurrentIndex(repository->findData("*"));
    QTRY_COMPARE(repository->currentText(), vietnamese ? QStringLiteral("Mọi kho mã đã đăng ký")
                                                       : QStringLiteral("All registered repositories"));

    const auto fits = [](const QComboBox *combo) {
        QStyleOptionComboBox option;
        option.initFrom(combo);
        option.rect = combo->rect();
        option.frame = combo->hasFrame();
        option.currentText = combo->currentData(Qt::UserRole + 1).toString();
        if (option.currentText.isEmpty()) option.currentText = combo->currentText();
        const auto field = combo->style()->subControlRect(QStyle::CC_ComboBox, &option,
                                                          QStyle::SC_ComboBoxEditField, combo);
        return field.width() >= combo->fontMetrics().horizontalAdvance(option.currentText);
    };
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_UX_OUTPUT");
    const auto *scroll = activity->findChild<QScrollArea *>("activityScroll");
    const auto *state = activity->findChild<QLabel *>("activityState");
    QVERIFY(scroll && state);
    for (const int width : {1600, 780}) {
        window.resize(width, width == 1600 ? 900 : 660);
        QCoreApplication::processEvents();
        QCOMPARE(window.width(), width);
        for (const auto *name : {"activityKind", "activityLifecycle", "activityRepositoryFilter", "activityPeriod"}) {
            const auto *choice = activity->findChild<QComboBox *>(name);
            QVERIFY(choice && choice->isVisible());
            QVERIFY2(fits(choice), qPrintable(QStringLiteral("%1: %2").arg(choice->objectName(), choice->currentText())));
            const QRect bounds(choice->mapTo(scroll->widget(), QPoint{}), choice->size());
            QVERIFY(scroll->widget()->rect().contains(bounds));
            if (state->isVisible()) QVERIFY(bounds.bottom() < state->mapTo(scroll->widget(), QPoint{}).y());
        }
        if (!evidence.isEmpty())
            QVERIFY(window.grab().save(QDir(evidence).filePath(QStringLiteral("text-layout-%1-%2.png")
                                                          .arg(QTest::currentDataTag()).arg(width))));
    }

    for (const int page : {1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12}) {
        navigation->setCurrentRow(page);
        QCoreApplication::processEvents();
        const auto *heading = window.findChild<QLabel *>("heading");
        const auto *search = window.findChild<QPushButton *>("workspaceSearch");
        QVERIFY(heading->wordWrap());
        QVERIFY(heading->height() >= heading->heightForWidth(heading->width()));
        QVERIFY(window.rect().contains(QRect(search->mapTo(&window, QPoint{}), search->size())));
    }
    auto *reports = window.findChild<QWidget *>("reportLibrary");
    navigation->setCurrentRow(4);
    window.resize(1920, 840);
    auto *updates = window.findChild<QListWidget *>("progressUpdates");
    QVERIFY(updates);
    QTRY_COMPARE(updates->count(), 2);
    const auto verified = vietnamese ? QStringLiteral("Đã báo cáo kiểm chứng") : QStringLiteral("Reported verified");
    QVERIFY(updates->item(1)->toolTip().contains(verified));
    const QFontMetricsF metrics(updates->font(), updates);
    const int statusWidth = dashboardTextWidth(metrics, verified);
    QCOMPARE(dashboardElidedText(metrics, verified, statusWidth), verified);
    QVERIFY(dashboardElidedText(metrics, verified, statusWidth / 2).endsWith(QChar(0x2026)));
    const auto *progressRepository = window.findChild<QComboBox *>("progressRepository");
    QVERIFY(progressRepository && fits(progressRepository));
    if (!evidence.isEmpty())
        QVERIFY(window.grab().save(QDir(evidence).filePath(QStringLiteral("progress-full-captions-%1.png")
                                                          .arg(QTest::currentDataTag()))));

    navigation->setCurrentRow(8);
    reportTabs->setCurrentIndex(0);
    QTRY_VERIFY(reports && reports->isVisible());
    const auto *reportKind = reports->findChild<QComboBox *>("activityKind");
    const auto *reportExport = reports->findChild<QPushButton *>("activityExport");
    QVERIFY(reportKind && fits(reportKind));
    const auto *reportScroll = reports->findChild<QScrollArea *>("activityScroll");
    QVERIFY(reportExport && reportScroll);
    QVERIFY(reportScroll->widget()->rect().contains(QRect(reportExport->mapTo(reportScroll->widget(), QPoint{}),
                                                         reportExport->size())));

    auto *reportRepository = reports->findChild<QComboBox *>("activityRepositoryFilter");
    QVERIFY(reportRepository);
    const auto name = vietnamese
        ? QStringLiteral("Kho mã của nhóm Kiểm chứng · Tích hợp, đo kiểm và phát hành")
        : QStringLiteral("Engineering workspace · Integrated verification, measurement and releases");
    auto longName = name;
    while (reportRepository->fontMetrics().horizontalAdvance(longName) < 660)
        longName += QStringLiteral(" · ") + name;
    reportRepository->addItem(longName, "long-repository-fixture");
    reportRepository->setCurrentIndex(reportRepository->count() - 1);
    const auto showsFullTooltip = [reportRepository, &longName] {
        QToolTip::hideText();
        const auto center = reportRepository->rect().center();
        QHelpEvent hover(QEvent::ToolTip, center, reportRepository->mapToGlobal(center));
        QApplication::sendEvent(reportRepository, &hover);
        const bool shown = QToolTip::isVisible() && QToolTip::text().contains(longName.toHtmlEscaped());
        QToolTip::hideText();
        return shown;
    };
    const auto originalFont = reportRepository->font();
    for (const int width : {1920, 780, 1920}) {
        window.resize(width, 840);
        QCoreApplication::processEvents();
        QCOMPARE(reportRepository->font(), originalFont);
        QCOMPARE(reportRepository->currentText(), longName);
        if (width == 1920) {
            QVERIFY2(fits(reportRepository), "The repository name was shortened despite spare window width.");
        } else {
            QVERIFY(!fits(reportRepository));
            QVERIFY(showsFullTooltip());
        }
        if (!evidence.isEmpty())
            QVERIFY(window.grab().save(QDir(evidence).filePath(QStringLiteral("reports-full-captions-%1-%2.png")
                                                              .arg(QTest::currentDataTag()).arg(width))));
    }
}

void DashboardTest::loadingIndicatorTracksOperations()
{
    QSettings preferences(root_.filePath("loading.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window({}, preferences);
    window.show();
    auto *indicator = window.findChild<QWidget *>("workspaceLoadingBar");
    QVERIFY(indicator && indicator->isHidden());
    QVERIFY(indicator->testAttribute(Qt::WA_TransparentForMouseEvents));
    QCOMPARE(indicator->focusPolicy(), Qt::NoFocus);

    DashboardCommand command;
    command.program = connection_.shell;
    command.arguments = {"-Query", "Slow", "-Repository", connection_.repository};
    command.timeoutMs = 5000;
    command.loading = DashboardLoad::Background;
    DashboardProcess background(command, &window);
    QSignalSpy backgroundDone(&background, &DashboardProcess::completed);
    QTest::qWait(230);
    QVERIFY(indicator->isHidden());

    command.loading = DashboardLoad::Foreground;
    DashboardProcess *first = new DashboardProcess(command, &window);
    DashboardProcess *second = new DashboardProcess(command, &window);
    QTRY_VERIFY(indicator->isVisible());
    QCOMPARE(indicator->width(), window.centralWidget()->width());
    QCOMPARE(indicator->height(), 3);
    const auto initialFrame = indicator->grab().toImage();
    if (indicator->style()->styleHint(QStyle::SH_Widget_Animate, nullptr, indicator))
        QTRY_VERIFY_WITH_TIMEOUT(indicator->grab().toImage() != initialFrame, 900);
    window.resize(940, 610);
    QCOMPARE(indicator->width(), window.centralWidget()->width());
    delete first;
    QTest::qWait(180);
    QVERIFY(indicator->isVisible());
    QSignalSpy cancelled(second, &DashboardProcess::settled);
    second->cancel();
    second->cancel();
    QCOMPARE(cancelled.count(), 1);
    QTRY_VERIFY(indicator->isHidden());
    QCOMPARE(backgroundDone.count(), 0);
    delete second;

    background.setLoading(DashboardLoad::Foreground);
    QTRY_VERIFY(indicator->isVisible());
    background.setLoading(DashboardLoad::Background);
    QTRY_VERIFY(indicator->isHidden());
    background.cancel();
    QCOMPARE(backgroundDone.count(), 0);

    auto *scope = new QWidget(&window);
    scope->show();
    DashboardProcess scoped(command, &window, scope);
    QTRY_VERIFY(indicator->isVisible());
    scope->hide();
    QTRY_VERIFY(indicator->isHidden());
    scope->show();
    QTRY_VERIFY(indicator->isVisible());
    scoped.cancel();
    QTRY_VERIFY(indicator->isHidden());

    command.timeoutMs = 600;
    DashboardProcess timedOut(command, &window);
    QSignalSpy done(&timedOut, &DashboardProcess::completed);
    QTRY_VERIFY(indicator->isVisible());
    QTRY_COMPARE(done.count(), 1);
    QTRY_VERIFY(indicator->isHidden());

    command.program = root_.filePath("missing-dashboard-loader");
    DashboardProcess invalid(command, &window);
    QSignalSpy failed(&invalid, &DashboardProcess::completed);
    QTRY_COMPARE(failed.count(), 1);
    QTRY_VERIFY(indicator->isHidden());
}

void DashboardTest::boundedProcessQueue()
{
    QObject owner;
    DashboardCommand slow;
    slow.program = connection_.shell;
    slow.arguments = {"-Query", "Slow", "-Repository", connection_.repository};
    slow.timeoutMs = 6000;
    slow.mutationKey = "test-mutation";
    DashboardProcess first(slow, &owner);
    auto queued = slow;
    queued.arguments[1] = "Overview";
    queued.timeoutMs = 300;
    DashboardProcess conflict(queued, &owner);
    QSignalSpy blocked(&conflict, &DashboardProcess::completed);
    QSignalSpy firstResult(&first, &DashboardProcess::completed);
    queued.loading = DashboardLoad::Background;
    DashboardProcess cancelled(queued, &owner);
    QSignalSpy cancelledResult(&cancelled, &DashboardProcess::completed);
    QSignalSpy cancelledSettled(&cancelled, &DashboardProcess::settled);
    cancelled.cancel();

    slow.mutationKey.clear();
    DashboardProcess independent(slow, &owner);
    DashboardProcess other(slow, &owner);
    DashboardCommand control = queued;
    control.mutationKey.clear();
    control.control = true;
    control.timeoutMs = 3000;
    DashboardProcess status(control, &owner);
    QSignalSpy statusResult(&status, &DashboardProcess::completed);
    QTRY_COMPARE_WITH_TIMEOUT(statusResult.size(), 1, 2000);
    QCOMPARE(statusResult.first().first().value<DashboardCommandResult>().exitCode, 0);
    QTRY_COMPARE_WITH_TIMEOUT(blocked.size(), 1, 2000);
    QCOMPARE(blocked.first().first().value<DashboardCommandResult>().failure, DashboardCommandResult::Failure::TimedOut);
    QCOMPARE(firstResult.size(), 0);
    QCOMPARE(cancelledResult.size(), 0);
    QCOMPARE(cancelledSettled.size(), 1);
    first.cancel();
    independent.cancel();
    other.cancel();

    control.program.clear();
    control.readKey = "shared-test-read";
    const auto calls = std::make_shared<std::atomic_int>(0);
    control.preflight = [calls] {
        ++*calls;
        QThread::msleep(100);
        return QString{};
    };
    DashboardProcess primary(control, &owner);
    DashboardProcess peer(control, &owner);
    QSignalSpy primaryResult(&primary, &DashboardProcess::completed);
    QSignalSpy peerResult(&peer, &DashboardProcess::completed);
    primary.cancel();
    QTRY_COMPARE(peerResult.size(), 1);
    QCOMPARE(primaryResult.size(), 0);
    QCOMPARE(calls->load(), 1);
}

void DashboardTest::testingListAndDetail()
{
    const QDir checkout(root_.filePath("testing-layout"));
    QVERIFY(checkout.mkpath("scripts"));
    const auto put = [&](const QString &name) {
        QFile file(checkout.filePath(name));
        return file.open(QIODevice::WriteOnly);
    };
    QVERIFY(put("scripts/run-verification.ps1"));
    QVERIFY(put("testing-layout-fixture"));
    QVERIFY(put("source-report.json"));
    auto connection = connection_;
    connection.repository = checkout.absolutePath();
    QSettings preferences(root_.filePath("testing-layout.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("appearance/mode", "light");
    preferences.setValue("verificationRustc", connection.shell);
    Dashboard window(connection, preferences);
    window.resize(1360, 900);
    window.show();
    auto *navigation = window.findChild<QListWidget *>("navigation");
    navigation->setCurrentRow(6);
    auto *testing = static_cast<VerificationWorkspace *>(window.findChild<QWidget *>("testingWorkspace"));
    QVERIFY(testing);
    auto *explorer = testing->findChild<QListWidget *>("testingCheckList");
    auto *explorerState = testing->findChild<QLabel *>("testingExplorerStatus");
    auto *discover = testing->findChild<QPushButton *>("verificationDiscover");
    auto *preview = testing->findChild<QPushButton *>("verificationPreview");
    auto *run = testing->findChild<QPushButton *>("verificationRun");
    auto *cancel = testing->findChild<QPushButton *>("verificationCancel");
    auto *status = testing->findChild<QLabel *>("verificationStatus");
    auto *details = testing->findChild<QTabWidget *>("testingDetailTabs");
    auto *tabs = testing->findChild<QTabWidget *>("testingWorkspaceTabs");
    auto *split = testing->findChild<QSplitter *>("testingWorkspaceSplit");
    QVERIFY(explorer && explorerState && discover && preview && run && cancel && status && details && tabs && split);
    QCOMPARE(details->count(), 3);
    QCOMPARE(split->orientation(), Qt::Horizontal);
    auto *executionBadge = testing->findChild<QLabel *>("testingExecutionBadge");
    auto *resultBadge = testing->findChild<QLabel *>("testingResultBadge");
    auto *blocker = testing->findChild<QWidget *>("testingBlocker");
    auto *blockerReason = testing->findChild<QLabel *>("testingBlockerReason");
    auto *emptyExplorer = testing->findChild<QWidget *>("testingExplorerEmpty");
    QVERIFY(executionBadge && resultBadge && blocker && blockerReason && emptyExplorer);
    QCOMPARE(explorerState->property("statusState").toString(), "empty");
    QVERIFY(emptyExplorer->isVisible());
    QVERIFY(!preview->isEnabled() && !run->isEnabled() && !cancel->isEnabled());
    const auto captures = qEnvironmentVariable("CIRNET_TESTING_LAYOUT_CAPTURES");
    const auto capture = [&](const QString &name) {
        QCoreApplication::processEvents();
        return captures.isEmpty() || window.grab().save(QDir(captures).filePath(name + ".png"));
    };
    const auto approve = [&](QMessageBox::StandardButton choice) {
        QTimer::singleShot(0, &window, [choice] {
            if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                prompt->button(choice)->click();
        });
        run->click();
    };
    QVERIFY(put("fail-testing-discovery"));
    discover->click();
    QCOMPARE(explorerState->property("statusState").toString(), "loading");
    QVERIFY(!emptyExplorer->isVisible());
    QTRY_COMPARE(explorerState->property("statusState").toString(), "error");
    QVERIFY(emptyExplorer->isVisible());
    QVERIFY(QFile::remove(checkout.filePath("fail-testing-discovery")));
    discover->click();
    QTRY_COMPARE(explorer->count(), 4);
    QVERIFY(explorer->visualItemRect(explorer->item(0)).width() > 80);
    auto *integration = testing->findChild<QComboBox *>("testingIntegrationFilter");
    QVERIFY(integration);
    QCOMPARE(integration->count(), 4);
    for (const auto &[key, count] : QList<QPair<QString, int>>{{"native", 2}, {"fixture-only", 1}, {"separate", 1}}) {
        const auto index = integration->findData(key);
        QVERIFY(index > 0);
        integration->setCurrentIndex(index);
        QCOMPARE(explorer->count(), count);
        QVERIFY(explorer->currentItem()->toolTip().contains(integration->currentText()));
    }
    QVERIFY(!preview->isEnabled());
    integration->setCurrentIndex(0);
    auto *availability = testing->findChild<QComboBox *>("testingAvailabilityFilter");
    availability->setCurrentIndex(availability->findData("BLOCKED"));
    QCOMPARE(explorer->count(), 1);
    QCOMPARE(explorer->currentItem()->data(Qt::UserRole).toString(), "rust-test");
    QVERIFY(!preview->isEnabled() && !run->isEnabled());
    QCOMPARE(executionBadge->property("statusCode").toString(), "BLOCKED");
    QVERIFY(resultBadge->property("statusCode").toString().isEmpty());
    QVERIFY(blocker->isVisible() && blockerReason->text().contains("Documentation sources missing"));
    QVERIFY(explorer->currentItem()->data(Qt::AccessibleTextRole).toString().contains("Result No result"));
    QVERIFY(testing->findChild<QLabel *>("testingRequirements")->text().contains("Pinned revision"));
    QVERIFY(capture("01-testing-overview-en-light"));
    availability->setCurrentIndex(0);
    auto *category = testing->findChild<QComboBox *>("testingCategoryFilter");
    category->setCurrentIndex(category->findData("analysis"));
    QCOMPARE(explorer->count(), 1);
    QCOMPARE(explorer->item(0)->text(), "Clippy");
    QCOMPARE(explorer->currentItem()->text(), "Clippy");
    QVERIFY(!blocker->isVisible() && !preview->isEnabled());
    category->setCurrentIndex(0);
    auto *search = testing->findChild<QLineEdit *>("testingCheckSearch");
    search->setText("no-result-fixture");
    QCOMPARE(explorer->count(), 0);
    QCOMPARE(explorerState->property("statusState").toString(), "empty");
    QVERIFY(emptyExplorer->isVisible() && !preview->isEnabled() && !run->isEnabled());
    search->setText("Cargo");
    QCOMPARE(explorer->count(), 1);
    QVERIFY(preview->isEnabled());
    QVERIFY(preview->property("primary").toBool());
    QVERIFY(put("block-testing-preview"));
    preview->click();
    QTRY_VERIFY(blocker->isVisible() && blockerReason->text().contains("Reviewed dependency"));
    QCOMPARE(details->currentIndex(), 0);
    QCOMPARE(executionBadge->property("statusCode").toString(), "AVAILABLE");
    QVERIFY(!run->isEnabled());
    QVERIFY(QFile::remove(checkout.filePath("block-testing-preview")));
    preview->click();
    QTRY_VERIFY(run->isEnabled());
    QCOMPARE(details->currentIndex(), 2);
    QVERIFY(run->property("primary").toBool() && !preview->property("primary").toBool());
    auto *output = testing->findChild<QPlainTextEdit *>("verificationOutput");
    QVERIFY(output->toPlainText().contains("reviewed fixture command"));
    search->setText("Clippy");
    QVERIFY(!run->isEnabled() && !preview->isEnabled());
    QCOMPARE(explorer->currentItem()->text(), "Clippy");
    search->setText("Cargo");
    QVERIFY(preview->isEnabled() && !run->isEnabled());
    preview->click();
    QTRY_VERIFY(run->isEnabled());
    approve(QMessageBox::Cancel);
    QVERIFY(run->isEnabled());
    approve(QMessageBox::Yes);
    QCOMPARE(details->currentIndex(), 1);
    QCOMPARE(status->property("statusState").toString(), "loading");
    QTRY_VERIFY_WITH_TIMEOUT(cancel->isEnabled(), 2200);
    QVERIFY(cancel->property("primary").toBool());
    search->setText("Clippy");
    QCOMPARE(explorer->currentItem()->text(), "Cargo tests");
    QCOMPARE(executionBadge->property("statusCode").toString(), "AVAILABLE");
    QCOMPARE(resultBadge->property("statusCode").toString(), "RUNNING");
    QVERIFY(explorerState->text().contains("kept visible"));
    QVERIFY(capture("02-testing-running"));
    search->setText("Cargo");
    cancel->click();
    QTRY_COMPARE(status->property("statusState").toString(), "cancelled");
    QCOMPARE(resultBadge->property("statusCode").toString(), "CANCELLED");
    QVERIFY(!run->isEnabled());
    preview->click();
    QTRY_VERIFY(run->isEnabled());
    approve(QMessageBox::Yes);
    QTRY_COMPARE_WITH_TIMEOUT(status->property("statusState").toString(), "success", 6000);
    QCOMPARE(executionBadge->property("statusCode").toString(), "AVAILABLE");
    QCOMPARE(resultBadge->property("statusCode").toString(), "PASS");
    QVERIFY(explorer->currentItem()->data(Qt::AccessibleTextRole).toString().contains("Execution Available · Result PASS"));
    auto *summary = testing->findChild<QLabel *>("verificationSummary");
    QVERIFY(summary->isVisible() && summary->text().contains("Pass rate") && summary->text().contains("Report saved"));
    QVERIFY(summary->text().contains("Execution rate " + QLocale().toString(200.0 / 3, 'f', 1)));
    QVERIFY(summary->text().contains("Pass rate " + QLocale().toString(100.0, 'f', 1)));
    QVERIFY(summary->text().contains("Started") && summary->text().contains(QString(40, 'a')));
    const auto countCards = details->widget(1)->findChildren<QLabel *>("metric");
    QCOMPARE(countCards.size(), 4);
    QCOMPARE(countCards.at(3)->text(), "1");
    QVERIFY(testing->findChild<QWidget *>("testingOutcomeBar")->isVisible());
    QVERIFY(capture("03-testing-results"));
    details->setCurrentIndex(2);
    QVERIFY(output->toPlainText().contains("Fixture stdout"));
    const auto rawJson = output->toPlainText();
    auto *mode = testing->findChild<QComboBox *>("testingLogMode");
    auto *excerpt = testing->findChild<QPlainTextEdit *>("testingLogExcerpt");
    auto *find = testing->findChild<QLineEdit *>("testingLogSearch");
    auto *copy = testing->findChild<QPushButton *>("testingCopyLog");
    QVERIFY(mode && excerpt && find && copy);
    QVERIFY(mode->findData("stdout") >= 0 && mode->findData("stderr") >= 0);
    mode->setCurrentIndex(mode->findData("stderr"));
    QVERIFY(excerpt->isVisible() && excerpt->toPlainText().contains("Fixture stderr"));
    find->setText("stderr");
    QTest::keyClick(find, Qt::Key_Return);
    QCOMPARE(excerpt->textCursor().selectedText(), "stderr");
    copy->click();
    QCOMPARE(QApplication::clipboard()->text(), "stderr");
    find->setText("not-present");
    QTest::keyClick(find, Qt::Key_Return);
    QVERIFY(testing->findChild<QLabel *>("testingLogNotice")->text().contains("No matches"));
    mode->setCurrentIndex(0);
    QVERIFY(output->isVisible());
    QCOMPARE(output->toPlainText(), rawJson);

    auto *table = testing->findChild<QTableWidget *>("testingReportsTable");
    auto *historyState = testing->findChild<QLabel *>("verificationHistoryStatus");
    auto *emptyReports = testing->findChild<QWidget *>("testingReportsEmpty");
    auto *refreshReports = testing->findChild<QPushButton *>("verificationHistory");
    auto *clearReports = testing->findChild<QPushButton *>("testingClearReportFilters");
    auto *reportStatus = testing->findChild<QComboBox *>("testingReportStatusFilter");
    auto *inspect = testing->findChild<QPushButton *>("verificationInspect");
    auto *write = testing->findChild<QPushButton *>("verificationExport");
    QVERIFY(table && historyState && emptyReports && refreshReports && clearReports && reportStatus && inspect && write);
    QVERIFY(put("empty-testing-history"));
    tabs->setCurrentIndex(1);
    QCOMPARE(historyState->property("statusState").toString(), "loading");
    QTRY_COMPARE(historyState->property("statusState").toString(), "empty");
    QVERIFY(emptyReports->isVisible() && !inspect->isEnabled() && !write->isEnabled());
    QVERIFY(QFile::remove(checkout.filePath("empty-testing-history")));
    refreshReports->click();
    QTRY_COMPARE(table->rowCount(), 2);
    table->sortItems(3, Qt::AscendingOrder);
    QCOMPARE(table->item(0, 0)->text(), "cargo-test");
    table->selectRow(0);
    QVERIFY(inspect->isEnabled());
    QVERIFY(put("fail-testing-history"));
    refreshReports->click();
    QCOMPARE(historyState->property("statusState").toString(), "refreshing");
    QCOMPARE(table->rowCount(), 2);
    QTRY_COMPARE(historyState->property("statusState").toString(), "stale");
    QCOMPARE(table->currentItem()->data(Qt::UserRole).toString(), QString(32, 'a'));
    QVERIFY(QFile::remove(checkout.filePath("fail-testing-history")));
    refreshReports->click();
    QTRY_COMPARE(historyState->property("statusState").toString(), "success");
    reportStatus->setCurrentIndex(reportStatus->findData("FAIL"));
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 0)->text(), "other-check");
    QVERIFY(!table->currentItem() && !inspect->isEnabled() && !write->isEnabled());
    auto *reportSearch = testing->findChild<QLineEdit *>("verificationHistorySearch");
    reportSearch->setText("missing");
    QCOMPARE(table->rowCount(), 0);
    QVERIFY(emptyReports->isVisible() && clearReports->isEnabled());
    clearReports->click();
    QCOMPARE(table->rowCount(), 2);
    QVERIFY(!clearReports->isEnabled() && !inspect->isEnabled());
    reportStatus->setCurrentIndex(reportStatus->findData("FAIL"));
    table->selectRow(0);
    inspect->click();
    auto *report = testing->findChild<QPlainTextEdit *>("verificationHistoryOutput");
    QTRY_VERIFY(report->isVisible() && report->toPlainText().contains(QString(32, 'b')));
    testing->findChild<QPushButton *>("testingCloseReport")->click();
    QVERIFY(capture("04-testing-reports"));

    const bool nativeDialogs = !QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    const auto restoreDialogs = qScopeGuard([&] {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, !nativeDialogs);
    });
    const auto destination = checkout.filePath("exported.json");
    QTimer answerSave;
    answerSave.setInterval(25);
    connect(&answerSave, &QTimer::timeout, &window, [&] {
        if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
            answerSave.stop();
            dialog->selectFile(destination);
            QMetaObject::invokeMethod(dialog, "accept");
        }
    });
    answerSave.start();
    write->click();
    QTRY_VERIFY(QFileInfo::exists(destination));
    QFile exported(destination);
    QVERIFY(exported.open(QIODevice::ReadOnly));
    QCOMPARE(QJsonDocument::fromJson(exported.readAll()).object().value("runId").toString(), QString(32, 'b'));
    QCOMPARE(QFileInfo(checkout.filePath("source-report.json")).size(), 0);
    QVERIFY(put("include-error-testing-history"));
    refreshReports->click();
    QTRY_VERIFY(refreshReports->isEnabled());
    QVERIFY(reportStatus->findData("ERROR") >= 0);
    reportStatus->setCurrentIndex(reportStatus->findData("ERROR"));
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 0)->text(), "error-check");
    QCOMPARE(table->item(0, 1)->text(), "Error");
    QVERIFY(!write->isEnabled());

    tabs->setCurrentIndex(0);
    QVERIFY(put("fail-testing-discovery"));
    discover->click();
    QTRY_COMPARE(explorerState->property("statusState").toString(), "stale");
    QVERIFY(!preview->isEnabled() && !run->isEnabled());
    QVERIFY(QFile::remove(checkout.filePath("fail-testing-discovery")));
    discover->click();
    QTRY_VERIFY(preview->isEnabled());
    testing->retranslate(true);
    QCOMPARE(details->tabText(0), QString::fromUtf8("Tổng quan"));
    QCOMPARE(tabs->tabText(1), QString::fromUtf8("Báo cáo kiểm thử"));
    window.resize(940, 760);
    QTRY_COMPARE(split->orientation(), Qt::Vertical);
    QVERIFY(split->widget(0)->geometry().bottom() < split->widget(1)->geometry().top());
    QVERIFY(preview->geometry().right() < preview->parentWidget()->width());
    QVERIFY(capture("05-testing-narrow-vi"));
}

void DashboardTest::nativeTestingListAndDetail()
{
    const auto repository = qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY");
    const auto compiler = qEnvironmentVariable("CIRNET_TESTING_DEMO_RUSTC");
    const auto revision = qEnvironmentVariable("CIRNET_DASHBOARD_REVISION");
    const auto shell = qEnvironmentVariable("CIRNET_DASHBOARD_SHELL");
    const auto captures = qEnvironmentVariable("CIRNET_TESTING_LAYOUT_CAPTURES");
    if (repository.isEmpty() || compiler.isEmpty() || revision.isEmpty() || shell.isEmpty() || captures.isEmpty())
        QSKIP("Select the native checkout, revision, compiler, PowerShell and capture directory.");
    const DashboardConnection native{repository, revision, qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), shell};
    QSettings preferences(root_.filePath("native-testing-layout.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("appearance/mode", "dark");
    preferences.setValue("appearance/accent", "#5dbbaa");
    preferences.setValue("vietnamese", true);
    preferences.setValue("verificationRustc", compiler);
    Dashboard window(native, preferences);
    window.resize(1450, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.findChild<QListWidget *>("navigation")->setCurrentRow(6);
    auto *page = static_cast<VerificationWorkspace *>(window.findChild<QWidget *>("testingWorkspace"));
    QVERIFY(page);
    auto *preview = page->findChild<QPushButton *>("verificationPreview");
    auto *run = page->findChild<QPushButton *>("verificationRun");
    auto *status = page->findChild<QLabel *>("verificationStatus");
    auto *checks = page->findChild<QListWidget *>("testingCheckList");
    page->findChild<QPushButton *>("verificationDiscover")->click();
    QTRY_VERIFY_WITH_TIMEOUT(checks->count() > 0, 45000);
    QVERIFY(checks->palette().color(QPalette::Base).lightness() < 128);
    const auto documentationCheck = [&] {
        for (int row = 0; row < checks->count(); ++row)
            if (checks->item(row)->data(Qt::UserRole) == "rust-test") return row;
        return -1;
    }();
    QVERIFY(documentationCheck >= 0);
    checks->setCurrentRow(documentationCheck);
    QVERIFY2(preview->isEnabled(), qPrintable(page->findChild<QLabel *>("testingReason")->text()));
    auto *executionBadge = page->findChild<QLabel *>("testingExecutionBadge");
    auto *resultBadge = page->findChild<QLabel *>("testingResultBadge");
    QCOMPARE(executionBadge->property("statusCode").toString(), "AVAILABLE");
    QVERIFY(resultBadge->property("statusCode").toString().isEmpty());
    const auto approve = [&] {
        QTimer::singleShot(0, &window, [] {
            if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                prompt->button(QMessageBox::Yes)->click();
        });
        run->click();
    };
    preview->click();
    QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 60000);
    QVERIFY(window.grab().save(QDir(captures).filePath("06-native-preview-vi-dark.png")));
    approve();
    QTRY_VERIFY_WITH_TIMEOUT(!page->isRunning(), 180000);
    QVERIFY2(status->text().startsWith("PASS"), qPrintable(status->text()));
    QCOMPARE(executionBadge->property("statusCode").toString(), "AVAILABLE");
    QCOMPARE(resultBadge->property("statusCode").toString(), "PASS");
    QVERIFY(page->findChild<QLabel *>("verificationSummary")->isVisible());
    const auto runOutput = page->findChild<QPlainTextEdit *>("verificationOutput")->toPlainText();
    const auto evidence = QJsonDocument::fromJson(runOutput.toUtf8()).object();
    const auto runId = evidence.value("runId").toString();
    QVERIFY(!runId.isEmpty());
    qInfo() << "Native verification" << runId << evidence.value("counts").toObject()
            << "duration (ms)" << evidence.value("durationMs").toDouble();
    const auto counts = evidence.value("counts").toObject();
    auto *details = page->findChild<QTabWidget *>("testingDetailTabs");
    const auto countCards = details->widget(1)->findChildren<QLabel *>("metric");
    QCOMPARE(countCards.size(), 4);
    QCOMPARE(countCards.at(3)->text(), QLocale().toString(counts.value("skipped").toInteger()));
    QVERIFY(page->findChild<QWidget *>("testingOutcomeBar")->isVisible());
    QVERIFY(window.grab().save(QDir(captures).filePath("07-native-results-vi-dark.png")));
    details->setCurrentIndex(2);
    auto *logMode = page->findChild<QComboBox *>("testingLogMode");
    QVERIFY(logMode->findData("stdout") >= 0);
    logMode->setCurrentIndex(logMode->findData("stdout"));
    auto *logExcerpt = page->findChild<QPlainTextEdit *>("testingLogExcerpt");
    QVERIFY(logExcerpt->isVisible() && logExcerpt->toPlainText().contains("rustc"));
    QVERIFY(window.grab().save(QDir(captures).filePath("10-native-diagnostics-vi-dark.png")));
    logMode->setCurrentIndex(0);
    QCOMPARE(page->findChild<QPlainTextEdit *>("verificationOutput")->toPlainText(), runOutput);
    details->setCurrentIndex(1);
    page->findChild<QPushButton *>("testingFindReport")->click();
    auto *table = page->findChild<QTableWidget *>("testingReportsTable");
    auto *inspect = page->findChild<QPushButton *>("verificationInspect");
    QTRY_VERIFY_WITH_TIMEOUT(table->rowCount() > 0 && inspect->isEnabled(), 45000);
    QVERIFY(table->palette().color(QPalette::AlternateBase).lightness() < 128);
    inspect->click();
    auto *report = page->findChild<QPlainTextEdit *>("verificationHistoryOutput");
    QTRY_VERIFY_WITH_TIMEOUT(report->isVisible() && report->toPlainText().contains(runId), 45000);
    auto *selected = table->currentItem();
    QVERIFY(selected && selected->data(Qt::UserRole).toString() == runId);
    QCOMPARE(table->item(selected->row(), 3)->data(Qt::DisplayRole).toDouble(), evidence.value("durationMs").toDouble());
    QVERIFY(table->viewport()->height() >= table->rowHeight(0));
    QVERIFY(window.grab().save(QDir(captures).filePath("08-native-reports-vi-dark.png")));

    page->findChild<QTabWidget *>("testingWorkspaceTabs")->setCurrentIndex(0);
    preview->click();
    QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 60000);
    approve();
    auto *cancel = page->findChild<QPushButton *>("verificationCancel");
    QTRY_VERIFY_WITH_TIMEOUT(cancel->isEnabled(), 30000);
    QCOMPARE(resultBadge->property("statusCode").toString(), "RUNNING");
    cancel->click();
    QTRY_VERIFY_WITH_TIMEOUT(!page->isRunning(), 60000);
    QCOMPARE(resultBadge->property("statusCode").toString(), "CANCELLED");
    QVERIFY2(status->text().startsWith("CANCELLED"), qPrintable(status->text()));

    auto *discover = page->findChild<QPushButton *>("verificationDiscover");
    page->findChild<QLineEdit *>("verificationEngine")->setText(root_.filePath("unavailable-rustc.exe"));
    discover->click();
    QTRY_VERIFY_WITH_TIMEOUT(discover->isEnabled(), 45000);
    for (int row = 0; row < checks->count(); ++row)
        if (checks->item(row)->data(Qt::UserRole) == "rust-test") checks->setCurrentRow(row);
    auto *warning = page->findChild<QWidget *>("testingBlocker");
    QCOMPARE(executionBadge->property("statusCode").toString(), "BLOCKED");
    QVERIFY(warning->isVisible() && !preview->isEnabled() && !run->isEnabled());
    QVERIFY(!page->findChild<QLabel *>("testingBlockerReason")->text().isEmpty());
    const auto usesDarkWarningInk = [](QWidget *widget) {
        const auto image = widget->grab().toImage();
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const auto color = image.pixelColor(x, y);
                if (color.red() >= 235 && color.green() >= 180 && color.green() <= 218
                    && color.blue() >= 108 && color.blue() <= 150) return true;
            }
        return false;
    };
    QVERIFY(usesDarkWarningInk(executionBadge));
    QVERIFY(usesDarkWarningInk(checks->viewport()));
    QVERIFY(window.grab().save(QDir(captures).filePath("09-native-blocked-vi-dark.png")));
}

void DashboardTest::concurrentVerificationWorkspaces()
{
    const QDir checkout(connection_.repository);
    QVERIFY(checkout.mkpath("scripts"));
    const QStringList files{"scripts/run-verification.ps1", "trace-background", "slow-workflow"};
    for (const auto &name : files) {
        QFile file(checkout.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    const auto trace = checkout.filePath("background-requests.log");
    QFile::remove(trace);
    const auto cleanup = qScopeGuard([&] {
        QFile::remove(checkout.filePath("trace-background"));
        QFile::remove(checkout.filePath("slow-workflow"));
    });
    QSettings preferences(root_.filePath("concurrent-runs.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection_, preferences);
    window.show();
    auto *nav = window.findChild<QListWidget *>("navigation");
    QList<QWidget *> pages;
    for (int row : {6, 7}) {
        nav->setCurrentRow(row);
        auto *page = window.findChild<QWidget *>(row == 6 ? "testingWorkspace" : "benchmarkWorkspace");
        QVERIFY(page);
        pages.append(page);
        page->findChild<QPushButton *>("verificationDiscover")->click();
        auto *preview = page->findChild<QPushButton *>("verificationPreview");
        QTRY_VERIFY(preview->isEnabled());
        preview->click();
        QTRY_VERIFY(page->findChild<QPushButton *>("verificationRun")->isEnabled());
        if (row == 7) {
            auto *commands = page->findChild<QTreeWidget *>("benchmarkCommandPreview");
            QVERIFY(commands);
            QCOMPARE(commands->topLevelItemCount(), 1);
            QCOMPARE(commands->topLevelItem(0)->text(0), "measure");
            auto *details = page->findChild<QToolButton *>("benchmarkTechnicalDetails");
            auto *json = page->findChild<QPlainTextEdit *>("verificationOutput");
            QVERIFY(details && json && json->isHidden());
            details->click();
            QVERIFY(json->isVisible());
            details->click();
            QVERIFY(json->isHidden());
        }
    }
    for (int index = 0; index < pages.size(); ++index) {
        nav->setCurrentRow(6 + index);
        if (index == 1) pages[index]->findChild<QToolButton *>("verificationConfiguration")->click();
        QTimer::singleShot(0, &window, [] {
            if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                dialog->button(QMessageBox::Yes)->click();
        });
        pages[index]->findChild<QPushButton *>("verificationRun")->click();
    }
    const auto calls = [&] {
        QFile log(trace);
        return log.open(QIODevice::ReadOnly) ? log.readAll().count("action:Run\n") : 0;
    };
    QTRY_COMPARE_WITH_TIMEOUT(calls(), 2, 1800);
    for (const auto *page : pages)
        QVERIFY(!page->findChild<QLineEdit *>("verificationRepository")->isEnabled());
    nav->setCurrentRow(11);
    QVERIFY(window.findChild<QWidget *>("dashboardSettings")->isVisible());
    for (const auto *page : pages)
        QTRY_VERIFY_WITH_TIMEOUT(page->findChild<QLineEdit *>("verificationRepository")->isEnabled(), 6000);
    QCOMPARE(calls(), 2);
}

void DashboardTest::responsiveWhileBackendBusy()
{
    const QDir checkout(connection_.repository);
    QVERIFY(checkout.mkpath("scripts"));
    for (const auto *name : {"scripts/development-plan.ps1", "scripts/run-verification.ps1", "slow-workflow"}) {
        QFile marker(checkout.filePath(name));
        QVERIFY(marker.open(QIODevice::WriteOnly));
    }
    const auto cleanup = qScopeGuard([&] {
        QFile::remove(checkout.filePath("slow-workflow"));
        QFile::remove(checkout.filePath("fixture-run-outcome"));
    });
    QSettings preferences(root_.filePath("responsive.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection_, preferences);
    window.resize(1100, 740);
    window.show();
    auto *nav = window.findChild<QListWidget *>("navigation");
    QFile slowList(checkout.filePath("slow-planning-list"));
    QVERIFY(slowList.open(QIODevice::WriteOnly));
    slowList.close();
    const auto cleanList = qScopeGuard([&] { slowList.remove(); });
    nav->setCurrentRow(2);
    auto *indicator = window.findChild<QWidget *>("workspaceLoadingBar");
    QVERIFY(indicator);
    QTRY_VERIFY(indicator->isVisible());
    auto *plan = window.findChild<QWidget *>("planningWorkspace");
    auto *reload = plan->findChild<QPushButton *>("planReload");
    QTRY_VERIFY(reload->isEnabled());
    QVERIFY(slowList.remove());
    plan->findChild<QPushButton *>("planGit")->click();
    QVERIFY(!reload->isEnabled());
    auto *git = plan->findChild<QDialog *>("planGitDialog");
    QVERIFY(git->isVisible());
    QVERIFY(plan->findChild<QPushButton *>("planGitClose")->isEnabled());
    plan->findChild<QPushButton *>("planGitClose")->click();
    QVERIFY(!git->isVisible());
    QVERIFY(!reload->isEnabled());
    QTRY_VERIFY(indicator->isVisible());

    nav->setCurrentRow(6);
    auto *testing = window.findChild<QWidget *>("testingWorkspace");
    auto *profile = testing->findChild<QLineEdit *>("verificationProductProfile");
    profile->setText(root_.filePath("reviewed-product.json"));
    testing->findChild<QPushButton *>("verificationDiscover")->click();
    auto *preview = testing->findChild<QPushButton *>("verificationPreview");
    QTRY_VERIFY(preview->isEnabled());
    preview->click();
    auto *run = testing->findChild<QPushButton *>("verificationRun");
    QTRY_VERIFY(run->isEnabled());
    QTimer::singleShot(0, &window, [] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->button(QMessageBox::Yes)->click();
    });
    run->click();
    QVERIFY(!profile->isEnabled());
    QTRY_VERIFY(indicator->isVisible());
    const auto loadingEvidence = qEnvironmentVariable("CIRNET_DASHBOARD_UX_OUTPUT");
    if (!loadingEvidence.isEmpty())
        QVERIFY(window.grab().save(QDir(loadingEvidence).filePath("workspace-loading.png")));
    QVERIFY(!window.close());
    auto *warning = window.findChild<QFrame *>("workspaceToast");
    QVERIFY(warning && warning->isVisible());
    QCOMPARE(warning->property("severity").toString(), "warning");
    window.findChild<QPushButton *>("workspaceToastClose")->click();
    testing->findChild<QTabWidget *>("testingWorkspaceTabs")->setCurrentIndex(1);
    auto *history = testing->findChild<QLineEdit *>("verificationHistorySearch");
    QVERIFY(history->isEnabled());
    QTest::keyClicks(history, "recent");
    QCOMPARE(history->text(), "recent");
    window.findChild<QPushButton *>("workspaceSearch")->click();
    auto *query = window.findChild<QLineEdit *>("workspaceSearchInput");
    QTest::keyClicks(query, "settings");
    QElapsedTimer navigation;
    navigation.start();
    QTest::keyClick(query, Qt::Key_Return);
    QCOMPARE(window.findChild<QLabel *>("heading")->text(), "Settings");
    qInfo() << "Navigation to Settings with fixture run active (ms):" << navigation.elapsed();
    QVERIFY(!profile->isEnabled());
    auto *advanced = window.findChild<QToolButton *>("settingsAdvanced");
    QVERIFY(advanced && advanced->isVisible());
    advanced->click();
    auto *typeSize = window.findChild<QComboBox *>("settingsCodeSize");
    QVERIFY(typeSize && typeSize->isVisible());
    typeSize->setCurrentIndex(typeSize->findData(13));
    QCOMPARE(preferences.value("appearance/codeSize").toInt(), 13);
    auto *repo = window.findChild<QLineEdit *>("workspaceRepository");
    repo->setText("https://invalid.example/");
    QTest::keyClick(repo, Qt::Key_Return);
    QTRY_VERIFY(window.findChild<QLabel *>("workspaceStatus")->text().contains("existing local CIRNET Testing"));
    QVERIFY(!preferences.contains("repository"));
    QVERIFY(!profile->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(profile->isEnabled(), 6000);
    QTRY_VERIFY(indicator->isHidden());
    nav->setCurrentRow(6);
    testing->findChild<QTabWidget *>("testingWorkspaceTabs")->setCurrentIndex(0);
    testing->findChild<QTabWidget *>("testingDetailTabs")->setCurrentIndex(2);
    auto *report = testing->findChild<QTreeWidget *>("verificationResultTree");
    QVERIFY(report && report->isVisible());
    QCOMPARE(report->topLevelItemCount(), 3);
    QCOMPARE(report->topLevelItem(0)->text(1), "Fixture diagnostic");
    QCOMPARE(report->topLevelItem(1)->child(0)->text(1), "1 case passed");
    auto *toast = window.findChild<QFrame *>("workspaceToast");
    QVERIFY(toast && toast->isVisible());
    QCOMPARE(toast->property("severity").toString(), "success");
    auto *notificationHistory = window.findChild<QPushButton *>("workspaceNotifications");
    QVERIFY(notificationHistory->text().startsWith("2"));
    const auto contentRect = testing->geometry();
    const auto evidence = qEnvironmentVariable("CIRNET_DASHBOARD_UX_OUTPUT");
    if (!evidence.isEmpty())
        QVERIFY(window.grab().save(QDir(evidence).filePath("toast-success.png")));
    window.findChild<QPushButton *>("workspaceToastClose")->click();
    QVERIFY(!toast->isVisible());
    QCoreApplication::processEvents();
    QCOMPARE(testing->geometry(), contentRect);
    QVERIFY(notificationHistory->text().startsWith("2"));

    QVERIFY(QFile::remove(checkout.filePath("slow-workflow")));
    for (const auto &[status, severity] : {std::pair{"CANCELLED", "information"}, std::pair{"FAIL", "error"}}) {
        QFile outcome(checkout.filePath("fixture-run-outcome"));
        QVERIFY(outcome.open(QIODevice::WriteOnly | QIODevice::Truncate));
        outcome.write(status);
        outcome.close();
        preview->click();
        QTRY_VERIFY(run->isEnabled());
        QTimer::singleShot(0, &window, [] {
            if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                dialog->button(QMessageBox::Yes)->click();
        });
        run->click();
        QTRY_VERIFY_WITH_TIMEOUT(toast->isVisible() && toast->property("severity").toString() == severity, 4000);
        QCOMPARE(toast->property("severity").toString(), severity);
    }
    QTRY_VERIFY_WITH_TIMEOUT(!toast->isVisible(), 7200);
    QVERIFY(notificationHistory->text().startsWith("4"));
}

void DashboardTest::developmentOverview()
{
    QTemporaryDir isolated(root_.filePath("overview-XXXXXX"));
    QVERIFY(isolated.isValid());
    auto connection = connection_;
    connection.repository = isolated.path();
    const QDir checkout(connection.repository);
    connection.profile = checkout.filePath("scope-evidence.json");
    QVERIFY(checkout.mkpath("desktop"));
    QVERIFY(checkout.mkpath("scripts"));
    const QStringList markers{"desktop/read-core.ps1", "scripts/run-verification.ps1", "large-catalog", "overview-fixture"};
    for (const auto &path : markers) {
        QFile marker(checkout.filePath(path));
        QVERIFY(marker.open(QIODevice::WriteOnly));
    }
    QSettings preferences(root_.filePath("development-overview.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection, preferences);
    window.resize(1440, 900);
    window.show();
    auto *nav = window.findChild<QListWidget *>("navigation");
    auto *scroll = window.findChild<QScrollArea *>("developmentOverviewScroll");
    auto *scope = window.findChild<QComboBox *>("overviewRepository");
    QVERIFY(nav && scroll && scope);
    QVERIFY(!window.findChild<QTabWidget *>("dashboardTabs"));
    QCOMPARE(nav->item(0)->data(Qt::AccessibleTextRole).toString(), "Dashboard");
    QCOMPARE(scope->currentText(), "All repositories");
    QCOMPARE(scope->count(), 2);
    const auto action = [&window](const QString &route, const QString &id = {}) -> QPushButton * {
        for (auto *button : window.findChildren<QPushButton *>("overviewAction"))
            if (button->isVisible() && button->property("route") == route && button->property("record") == id)
                return button;
        return nullptr;
    };
    const QString failedRun(32, 'e');
    QTRY_VERIFY(action("Evidence", failedRun));
    const auto qualityStatus = [&window](const QString &value) {
        const auto labels = window.findChildren<QLabel *>("overviewStatusBadge");
        return std::any_of(labels.cbegin(), labels.cend(), [&](const auto *label) {
            return label->isVisible() && label->text().startsWith(value);
        });
    };
    QTRY_VERIFY(qualityStatus("Accepted"));
    QTRY_VERIFY(qualityStatus("1 measured"));
    QFile pending(checkout.filePath("pending-owner-review"));
    QVERIFY(pending.open(QIODevice::WriteOnly));
    pending.close();
    auto *refresh = window.findChild<QPushButton *>("refresh");
    QTRY_COMPARE(refresh->text(), "Refresh");
    refresh->click();
    QTRY_VERIFY(qualityStatus("Pending"));
    const auto checkpoint = QStringLiteral("codex@unfinished-task@") + QString(32, 'f');
    QTRY_VERIFY(action("Continuity", checkpoint) && action("Roadmap", "active-plan"));
    QTRY_VERIFY(action("Evidence", QString(32, 'b')) && action("Progress", "review-plan"));
    QVERIFY(!action("Roadmap", "review-plan"));
    QVERIFY(action("Progress", "review-plan")->accessibleDescription().contains("02:00:00")
        || action("Progress", "review-plan")->accessibleDescription().contains(QRegularExpression("\\d{2}:\\d{2}:\\d{2}")));
    QVERIFY(scroll->widget()->findChildren<QTableView *>().isEmpty());
    QVERIFY(scroll->widget()->findChildren<QComboBox *>().isEmpty());
    const auto sideBySide = [scroll] {
        QPoint progress, quality;
        for (const auto *title : scroll->widget()->findChildren<QLabel *>("overviewPanelTitle")) {
            if (title->text() == "Development verification") progress = title->mapTo(scroll, QPoint{});
            if (title->text() == "Engineering quality") quality = title->mapTo(scroll, QPoint{});
        }
        return progress.x() < quality.x() && progress.y() == quality.y();
    };
    QTRY_VERIFY(sideBySide());
    auto *coverage = window.findChild<QToolButton *>("overviewCoverage");
    auto *sourceDetails = window.findChild<QLabel *>("overviewSourceDetails");
    QVERIFY(coverage && sourceDetails && !sourceDetails->isVisible());
    coverage->click();
    QVERIFY(sourceDetails->isVisible() && sourceDetails->text().contains("Planning ledger"));
    QVERIFY(window.findChild<QLabel *>("overviewUpdated")->text().contains("Overview refresh started"));
    coverage->click();
    QTRY_VERIFY(!sourceDetails->isVisible());
    const auto *segments = scroll->widget()->findChild<QWidget *>("overviewCriteriaBar");
    QVERIFY(segments && segments->accessibleName().contains("2 passed"));
    QVERIFY(action("Progress", "review-plan")->accessibleDescription().contains("Historical verification"));

    const auto output = qEnvironmentVariable("CIRNET_DESKTOP_CORRECTIVE_EVIDENCE");
    if (!output.isEmpty()) {
        QCoreApplication::processEvents();
        QVERIFY(window.grab().save(QDir(output).filePath("final-overview-light.png")));
    }

    action("Evidence", failedRun)->setFocus();
    QTest::keyClick(action("Evidence", failedRun), Qt::Key_Space);
    QCOMPARE(nav->currentRow(), 8);
    auto *report = window.findChild<QWidget *>("reportLibrary");
    QVERIFY(report && report->isVisible());
    QTRY_VERIFY(report->findChild<QPlainTextEdit *>("activityDetail")->toPlainText().contains(failedRun));

    nav->setCurrentRow(0);
    for (const auto &[route, row] : QList<QPair<QString, int>>{{"Quality", 6}, {"Benchmark", 7}}) {
        for (auto *button : scroll->widget()->findChildren<QPushButton *>("overviewQualityAction")) {
            if (button->property("route") != route) continue;
            button->click();
            break;
        }
        QCOMPARE(nav->currentRow(), row);
        nav->setCurrentRow(0);
    }
    window.resize(780, 620);
    QTRY_COMPARE(scroll->horizontalScrollBar()->maximum(), 0);
    QTRY_VERIFY(!sideBySide());
    if (!output.isEmpty())
        QVERIFY(window.grab().save(QDir(output).filePath("final-overview-narrow.png")));
    scope->setCurrentIndex(1);
    QTRY_VERIFY(action("Evidence", failedRun));
    auto *history = window.findChild<QPushButton *>("overviewHistory");
    QVERIFY(history && history->menu());
    history->menu()->findChild<QAction *>("CommittedEvidence")->trigger();
    QCOMPARE(nav->currentRow(), 8);
    QCOMPARE(window.findChild<QTabWidget *>("reportTabs")->currentIndex(), 1);
    nav->setCurrentRow(0);
    history->menu()->findChild<QAction *>("ArchiveHub")->trigger();
    QCOMPARE(nav->currentRow(), 10);
    QCOMPARE(window.findChild<QTabWidget *>("archiveTabs")->currentIndex(), 0);
    nav->setCurrentRow(11);
    window.findChild<QAbstractButton *>("settingsDark")->click();
    auto *vietnamese = window.findChild<QComboBox *>("settingsLanguage");
    QVERIFY(vietnamese);
    vietnamese->setCurrentIndex(1);
    nav->setCurrentRow(0);
    QTRY_VERIFY(action("Evidence", failedRun));
    QCOMPARE(action("Evidence", failedRun)->accessibleName(), "integration-test");
    QVERIFY(action("Evidence", failedRun)->accessibleDescription().contains(QString::fromUtf8("Kiểm chứng thất bại")));
    if (!output.isEmpty())
        QVERIFY(window.grab().save(QDir(output).filePath("final-overview-dark-vi.png")));
}

void DashboardTest::developmentOverviewProjection()
{
    const QString workspace = "E:/cirnet-testing";
    const QString repository = "E:/product";
    const QJsonObject checkpoint{{"TaskId", "example"}, {"CheckpointId", QString(32, 'a')}, {"AgentFamily", "codex"}};
    const QJsonObject run{{"checkId", "test-build"}, {"repository", repository}, {"kind", "test"},
                          {"status", "FAIL"}, {"runId", QString(32, 'b')}};
    const QJsonObject capability{{"id", "test-build"}, {"kind", "test"}, {"availability", "BLOCKED"}, {"integration", "native"}};
    const QJsonArray plans{
        QJsonObject{{"id", "product-plan"}, {"repository", "product"}, {"state", "blocked"},
                    {"criteriaFailed", 1}, {"criteriaTotal", 1}},
        QJsonObject{{"id", "toolkit-plan"}, {"repository", "cirnet-testing"}, {"state", "verified"},
                    {"criteriaPassed", 1}, {"criteriaTotal", 1}}
    };
    OverviewSources sources{
        {{"status", "PASS"}, {"data", QJsonObject{{"planMetrics", plans}}}},
        {{"status", "PASS"}, {"data", QJsonObject{{"discovery", QJsonObject{
            {"Status", "AMBIGUOUS"}, {"Candidates", QJsonArray{checkpoint, checkpoint}}}}}}},
        {{"summary", QJsonObject{{"currentTestsPassed", 0}, {"currentTestFailures", 1}, {"currentBenchmarksMeasured", 0},
            {"overviewIssueCount", 1}, {"overviewIssues", QJsonArray{run}}}}},
        {{"result", QJsonObject{{"capabilities", QJsonArray{capability}}}}},
        repository, workspace, repository, true};
    const auto selected = projectDevelopmentOverview(sources);
    QCOMPARE(selected.issues.size(), 2);
    QCOMPARE(selected.issues.at(0).link.record, "product-plan");
    QCOMPARE(selected.issues.at(1).link.repository, repository);
    QVERIFY(selected.testsPassed.has_value() && *selected.testsPassed == 0);
    QVERIFY(!selected.checkpoints.has_value());
    QVERIFY(!selected.ownerAccepted.has_value());
    QCOMPARE(selected.progress->total, 1);
    QCOMPARE(selected.progress->failed, 1);

    const QString revision(40, 'a');
    QJsonObject report{{"repository", repository}, {"candidate", QString(40, 'b')},
                       {"acceptance", QJsonObject{{"ownerAccepted", true}}}};
    const auto envelope = [](const QJsonObject &result) {
        return QJsonObject{{"status", "PASS"}, {"data", QJsonObject{
            {"schemaVersion", 1}, {"authority", "quality-read-model"}, {"result", result}}}};
    };
    sources.revisions = {{repository, revision}};
    sources.acceptanceRead.state = OverviewReadState::Ready;
    sources.acceptance = envelope(report);
    const auto wrongCandidate = projectDevelopmentOverview(sources);
    QVERIFY(!wrongCandidate.ownerAccepted.has_value());
    QCOMPARE(wrongCandidate.acceptanceRead.state, OverviewReadState::OutOfScope);
    report.insert("candidate", revision);
    report.insert("repository", repository + "-other");
    sources.acceptance = envelope(report);
    const auto wrongRepository = projectDevelopmentOverview(sources);
    QVERIFY(!wrongRepository.ownerAccepted.has_value());
    QCOMPARE(wrongRepository.acceptanceRead.state, OverviewReadState::OutOfScope);
    report.insert("repository", repository);
    sources.acceptance = envelope(report);
    const auto accepted = projectDevelopmentOverview(sources);
    QVERIFY(accepted.ownerAccepted.value_or(false));
    QCOMPARE(accepted.acceptanceEvidence.route, "CommittedEvidence");
    QCOMPARE(accepted.progress->passed, 0);
    sources.acceptanceRead.state = OverviewReadState::Stale;
    QVERIFY(!projectDevelopmentOverview(sources).ownerAccepted.has_value());
    sources.acceptanceRead.state = OverviewReadState::Ready;
    report.insert("acceptance", QJsonObject{{"ownerAccepted", false}, {"readyForOwnerAcceptance", false}});
    sources.acceptance = envelope(report);
    auto noDecision = projectDevelopmentOverview(sources);
    QVERIFY(!noDecision.ownerAccepted.has_value());
    QCOMPARE(noDecision.acceptanceRead.state, OverviewReadState::Empty);
    QVERIFY(overviewCoverageLines(noDecision, false).join(' ').contains("No acceptance recorded"));
    sources.acceptanceRead.state = OverviewReadState::Stale;
    auto other = capability;
    other.insert("id", "other-check");
    other.insert("reason", "Compiler unavailable");
    auto benchmark = other;
    benchmark.insert("id", "benchmark");
    benchmark.insert("kind", "software-benchmark");
    sources.capabilities = {{"result", QJsonObject{{"capabilities", QJsonArray{other, benchmark, benchmark}}}}};
    const auto grouped = projectDevelopmentOverview(sources);
    const auto group = std::find_if(grouped.issues.cbegin(), grouped.issues.cend(), [](const auto &issue) {
        return issue.kind == OverviewIssueKind::Prerequisite;
    });
    QVERIFY(group != grouped.issues.cend());
    QCOMPARE(group->related.size(), 2);
    QCOMPARE(group->related.last().second.route, "Benchmark");

    sources.repository.clear();
    sources.multipleRepositories = true;
    sources.planRead.state = sources.checkpointRead.state = sources.verificationRead.state =
        sources.capabilityRead.state = OverviewReadState::Ready;
    const auto complete = projectDevelopmentOverview(sources);
    QVERIFY(complete.checkpointsLimitedScope && !complete.incomplete);
    QCOMPARE(complete.checkpointRead.state, OverviewReadState::Ready);
    sources.registryRead = OverviewObservation{OverviewReadState::Incomplete, {}, "Discovery reached its folder limit."};
    const auto partialRegistry = projectDevelopmentOverview(sources);
    QVERIFY(partialRegistry.incomplete);
    QCOMPARE(partialRegistry.verificationRead.state, OverviewReadState::Incomplete);
    QCOMPARE(partialRegistry.testsFailed, complete.testsFailed);
    sources.registryRead.reset();
    sources.activity.insert("truncated", true);
    const auto all = projectDevelopmentOverview(sources);
    QCOMPARE(all.checkpoints.value_or(-1), 1);
    QCOMPARE(all.verifiedPlans.value_or(-1), 1);
    QCOMPARE(all.progress->total, 2);
    QVERIFY(all.incomplete && !all.testsPassed.has_value());
    QVERIFY(!all.ownerAccepted.has_value());
    auto stalePlans = plans;
    stalePlans.append(QJsonObject{{"id", "stale-a"}, {"repository", "product"}, {"criteriaTotal", 3}, {"criteriaStale", 2}});
    stalePlans.append(QJsonObject{{"id", "stale-b"}, {"repository", "cirnet-testing"}, {"criteriaTotal", 5}, {"criteriaStale", 3}});
    sources.plans.insert("data", QJsonObject{{"planMetrics", stalePlans}});
    const auto recheck = projectDevelopmentOverview(sources);
    const auto reverify = std::find_if(recheck.issues.cbegin(), recheck.issues.cend(), [](const auto &issue) {
        return issue.kind == OverviewIssueKind::CriteriaStale;
    });
    QVERIFY(reverify != recheck.issues.cend());
    QCOMPARE(reverify->count, 5);
    QCOMPARE(reverify->related.size(), 2);
    QCOMPARE(reverify->related.first().second.record, "stale-a");
    QCOMPARE(reverify->related.last().second.record, "stale-b");
    QCOMPARE(recheck.progress->unverified, 3);
    sources.verificationRead.state = OverviewReadState::Stale;
    const auto stale = projectDevelopmentOverview(sources);
    QVERIFY(std::none_of(stale.issues.cbegin(), stale.issues.cend(), [](const auto &issue) {
        return issue.kind == OverviewIssueKind::VerificationFailed;
    }));
}

void DashboardTest::developmentOverviewRepositoryScope()
{
    QTemporaryDir workspace(root_.filePath("overview-workspace-XXXXXX"));
    QTemporaryDir product(root_.filePath("overview-product-XXXXXX"));
    QVERIFY(workspace.isValid() && product.isValid());
    const QDir source(workspace.path());
    const QDir target(product.path());
    QVERIFY(source.mkpath("desktop") && source.mkpath("scripts"));
    for (const auto &file : {"desktop/read-core.ps1", "scripts/run-verification.ps1", "large-catalog",
                             "overview-fixture", "trace-background"}) {
        QFile marker(source.filePath(file));
        QVERIFY(marker.open(QIODevice::WriteOnly));
    }
    QFile trace(target.filePath("trace-background"));
    QVERIFY(trace.open(QIODevice::WriteOnly));
    trace.close();
    QFile blocked(target.filePath("overview-blocked-workloads"));
    QVERIFY(blocked.open(QIODevice::WriteOnly));
    blocked.close();
    QCOMPARE(QProcess::execute("git", {"-C", product.path(), "init", "--quiet", "--template="}), 0);
    QCOMPARE(QProcess::execute("git", {"-C", product.path(), "-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
                                       "commit", "--quiet", "--allow-empty", "--no-gpg-sign", "-m", "Fixture"}), 0);
    QSettings preferences(source.filePath("preferences.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("workspace/repositories", QJsonDocument(QJsonArray{QJsonObject{{"path", product.path()}}}).toJson());
    auto connection = connection_;
    connection.repository = workspace.path();
    Dashboard window(connection, preferences);
    window.show();

    auto *scope = window.findChild<QComboBox *>("overviewRepository");
    auto *details = window.findChild<QLabel *>("overviewSourceDetails");
    QVERIFY(scope && details);
    const int productIndex = scope->findData(product.path());
    const int workspaceIndex = scope->findData(workspace.path());
    QVERIFY(productIndex > 0 && workspaceIndex > 0);
    const auto requests = [](const QDir &repository, const QByteArray &action) {
        QFile log(repository.filePath("background-requests.log"));
        return log.open(QIODevice::ReadOnly) ? log.readAll().count(action) : qsizetype(0);
    };
    QTRY_COMPARE(requests(source, "action:Discover\n"), 1);
    QTRY_COMPARE(requests(target, "action:Discover\n"), 1);
    auto *coverage = window.findChild<QToolButton *>("overviewCoverage");
    coverage->click();
    QTRY_VERIFY(details->text().contains(QFileInfo(product.path()).fileName() + " · Observed"));
    QTRY_COMPARE(coverage->text(), "Limited scope");
    QVERIFY(details->text().contains("Not configured"));
    QVERIFY(requests(source, "action:Run\n") == 0 && requests(target, "action:Run\n") == 0);
    scope->setCurrentIndex(workspaceIndex);
    const auto hasFailure = [&window] {
        for (const auto *button : window.findChildren<QPushButton *>("overviewAction"))
            if (button->isVisible() && button->property("record") == QString(32, 'e')) return true;
        return false;
    };
    QTRY_VERIFY(hasFailure());
    QTRY_VERIFY(details->text().contains("Testing workspace"));
    const auto workspaceReads = requests(source, "action:Activity\n");
    QVERIFY(workspaceReads > 0);
    scope->setCurrentIndex(productIndex);
    QTRY_VERIFY(!hasFailure());
    QTRY_VERIFY(details->text().contains("Outside selected scope"));
    QTRY_VERIFY(details->text().contains(QFileInfo(product.path()).fileName()));
    QCOMPARE(requests(target, "action:Discover\n"), 1);
    scope->setCurrentIndex(workspaceIndex);
    QTRY_VERIFY(hasFailure());
    QCOMPARE(requests(source, "action:Activity\n"), workspaceReads);
    QCOMPARE(requests(source, "action:Discover\n"), 1);

    QFile slowDiscovery(target.filePath("delay-overview-discovery"));
    QVERIFY(slowDiscovery.open(QIODevice::WriteOnly));
    slowDiscovery.close();
    scope->setCurrentIndex(productIndex);
    auto *refresh = window.findChild<QPushButton *>("refresh");
    QTRY_COMPARE(refresh->text(), "Refresh");
    refresh->click();
    QTRY_COMPARE(requests(target, "action:Discover\n"), 2);
    scope->setCurrentIndex(workspaceIndex);
    QTRY_VERIFY(hasFailure());
    QTest::qWait(1250);
    QVERIFY(!QFileInfo::exists(target.filePath("delayed-discovery-finished")));
    QCOMPARE(requests(target, "action:Run\n"), 0);

    auto *navigation = window.findChild<QListWidget *>("navigation");
    const auto workload = [&window](const QString &id) -> QPushButton * {
        for (auto *button : window.findChildren<QPushButton *>("overviewAction"))
            if (button->isVisible() && button->property("record") == id) return button;
        return nullptr;
    };
    const auto visibleText = [&window](const QString &text) {
        for (const auto *label : window.findChildren<QLabel *>())
            if (label->isVisible() && label->text().contains(text)) return true;
        return false;
    };
    scope->setCurrentIndex(productIndex);
    QTRY_VERIFY(workload("blocked-test"));
    workload("blocked-test")->click();
    QTRY_COMPARE(navigation->currentRow(), 6);
    QTRY_VERIFY(visibleText("Product test prerequisite missing"));
    auto *testing = window.findChild<QWidget *>("testingWorkspace");
    QVERIFY(testing && testing->isVisible());
    QVERIFY(!testing->findChild<QPushButton *>("verificationPreview")->isEnabled());
    QCOMPARE(testing->findChild<QComboBox *>("verificationCapability")->findData("blocked-test"), -1);
    navigation->setCurrentRow(0);
    QTRY_VERIFY(workload("blocked-benchmark"));
    workload("blocked-benchmark")->click();
    QTRY_COMPARE(navigation->currentRow(), 7);
    QTRY_VERIFY(visibleText("Blocked product benchmark") && visibleText("Product benchmark prerequisite missing"));
    auto *benchmark = window.findChild<QWidget *>("benchmarkWorkspace");
    QVERIFY(benchmark && benchmark->isVisible());
    QVERIFY(!benchmark->findChild<QPushButton *>("verificationPreview")->isEnabled());
    navigation->setCurrentRow(0);
    QTRY_VERIFY(workload("blocked-benchmark"));
    QCOMPARE(QProcess::execute("git", {"-C", product.path(), "-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
                                       "commit", "--quiet", "--allow-empty", "--no-gpg-sign", "-m", "Move HEAD"}), 0);
    workload("blocked-benchmark")->click();
    auto *notice = window.findChild<QLabel *>("workspaceToastMessage");
    QTRY_VERIFY(notice->text().contains("workload revision changed"));
    QCOMPARE(navigation->currentRow(), 0);
    QCOMPARE(requests(target, "action:Preview\n"), 0);
    QCOMPARE(requests(target, "action:Run\n"), 0);
}

void DashboardTest::planningToolbar_data()
{
    QTest::addColumn<bool>("vietnamese");
    QTest::newRow("en-light") << false;
    QTest::newRow("vi-dark") << true;
}

void DashboardTest::planningToolbar()
{
    QFETCH(bool, vietnamese);
    QSettings preferences(root_.filePath(QString("planning-toolbar-%1.ini").arg(QTest::currentDataTag())), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", vietnamese);
    preferences.setValue("appearance/mode", vietnamese ? "dark" : "light");
    Dashboard window(connection_, preferences);
    window.resize(1100, 780);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.findChild<QListWidget *>("navigation")->setCurrentRow(2);
    auto *search = window.findChild<QLineEdit *>("planSearch");
    auto *filters = window.findChild<QComboBox *>("planRepositoryFilter");
    auto *status = window.findChild<QComboBox *>("planStatusFilter");
    QVERIFY(!window.findChild<QToolButton *>("planMoreFilters"));
    auto *types = window.findChild<QComboBox *>("planTypeFilter");
    auto *approval = window.findChild<QComboBox *>("planApprovalFilter");
    auto *sort = window.findChild<QComboBox *>("planSort");
    QVERIFY(search && filters && status && types && approval && sort);
    const QList<QWidget *> toolbar{search, filters, types, status, approval, sort};
    const auto controlBounds = [search](const QWidget *field) {
        return QRect(field->mapTo(search->parentWidget(), QPoint{}), field->size());
    };
    const auto fitsToolbar = [&] {
        for (int i = 0; i < toolbar.size(); ++i) {
            if (!toolbar.at(i)->isVisible() || !search->parentWidget()->rect().contains(controlBounds(toolbar.at(i)))) return false;
            for (int j = i + 1; j < toolbar.size(); ++j)
                if (controlBounds(toolbar.at(i)).intersects(controlBounds(toolbar.at(j)))) return false;
        }
        return true;
    };
    const auto output = qEnvironmentVariable("CIRNET_PLANNING_TOOLBAR_SCREENSHOTS");
    window.resize(1640, 780);
    QTRY_COMPARE(search->width(), 280);
    QTRY_VERIFY(fitsToolbar());
    for (auto *field : toolbar) {
        QVERIFY(field->isVisible());
        QVERIFY(qAbs(controlBounds(field).center().y() - controlBounds(search).center().y()) <= 2);
    }
    if (!output.isEmpty()) QVERIFY(window.grab().save(QDir(output).filePath(QString("planning-toolbar-%1-wide.png").arg(QTest::currentDataTag()))));
    window.resize(790, 780);
    QTRY_VERIFY(search->width() < 280 && controlBounds(sort).top() > controlBounds(search).top());
    QCOMPARE(search->width(), 160);
    QTRY_VERIFY(fitsToolbar());
    QTRY_COMPARE(controlBounds(filters).left() - controlBounds(search).right(), 8);
    if (!output.isEmpty()) QVERIFY(window.grab().save(QDir(output).filePath(QString("planning-toolbar-%1-narrow.png").arg(QTest::currentDataTag()))));
    types->setCurrentIndex(types->findData("roadmap"));
    QVERIFY(!status->isVisible() && !approval->isVisible() && sort->isVisible());
    types->setCurrentIndex(0);
}

void DashboardTest::planningTree()
{
    QTemporaryDir fixture(root_.filePath("planning-XXXXXX"));
    QVERIFY(fixture.isValid());
    const QDir workspace(fixture.path());
    QVERIFY(workspace.mkpath("desktop") && workspace.mkpath("scripts"));
    for (const auto &path : {"desktop/read-core.ps1", "scripts/development-plan.ps1", "planning-tree-fixture"}) {
        QFile file(workspace.filePath(path));
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    auto connection = connection_;
    connection.repository = fixture.path();
    QSettings preferences(workspace.filePath("settings.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    Dashboard window(connection, preferences);
    window.resize(1100, 780);
    window.show();
    window.findChild<QListWidget *>("navigation")->setCurrentRow(2);
    auto *tree = window.findChild<QTreeWidget *>("planGroupedList");
    auto *search = window.findChild<QLineEdit *>("planSearch");
    auto *filters = window.findChild<QComboBox *>("planRepositoryFilter");
    auto *status = window.findChild<QComboBox *>("planStatusFilter");
    auto *refresh = window.findChild<QPushButton *>("planReload");
    const auto row = [tree](const QString &id) {
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole) == id) return *it;
        return static_cast<QTreeWidgetItem *>(nullptr);
    };
    QElapsedTimer elapsed;
    elapsed.start();
    QTRY_VERIFY(row("plan-398") && refresh->isEnabled());
    qInfo() << "400-plan IPC fixture loaded in" << elapsed.elapsed() << "ms";
    QCOMPARE(row("plan-1")->text(2), "Verified");
    QCOMPARE(row("plan-2")->text(2), "Reverification needed");
    QCOMPARE(row("plan-3")->text(2), "Unverified");
    QCOMPARE(row("milestone")->childCount(), 399);
    const auto readableRow = [tree](QTreeWidgetItem *item) {
        tree->scrollToItem(item, QAbstractItemView::PositionAtTop);
        const auto bounds = tree->visualItemRect(item);
        tree->setFocus();
        tree->setCurrentItem(item, 0);
        if (tree->currentItem() != item || !item->isSelected()) return false;
        const auto image = tree->viewport()->grab().toImage();
        const auto ratio = image.devicePixelRatio();
        const auto pixel = [&](int x, int y) { return image.pixelColor(qFloor(x * ratio), qFloor(y * ratio)); };
        const int end = qMin(bounds.left() + 170, tree->header()->sectionSize(0) - 20);
        const auto background = pixel(end + 5, bounds.center().y());
        int upper = 0, lower = 0;
        for (int y = bounds.top() + 3; y < bounds.bottom() - 3; ++y) {
            for (int x = bounds.left() + 33; x < end; ++x) {
                if (DashboardColorContrast::contrastRatio(pixel(x, y), background) >= 2.5)
                    ++(y < bounds.center().y() ? upper : lower);
            }
        }
        return upper > 12 && lower > 12;
    };
    QVERIFY2(readableRow(row("plan-1")), "Selecting a plan must keep both its title and metadata legible");
    auto *appearanceSettings = window.findChild<DashboardSettings *>();
    QVERIFY(appearanceSettings);
    auto appearance = DashboardAppearance::load(preferences);
    for (const auto mode : {DashboardAppearance::Mode::Dark, DashboardAppearance::Mode::Light}) {
        appearance.mode = mode;
        appearanceSettings->appearanceApplied(appearance);
        auto *hovered = row("plan-2");
        tree->scrollToItem(hovered);
        const auto bounds = tree->visualItemRect(hovered);
        QTest::mouseMove(tree->viewport(), QPoint(bounds.left() + 70, bounds.center().y()));
        QVERIFY(!hovered->isSelected());
        const auto capture = tree->viewport()->grab().toImage();
        const auto ratio = capture.devicePixelRatio();
        const auto sample = [&](int x) {
            return capture.pixelColor(qFloor(x * ratio), qFloor((bounds.top() + 3) * ratio));
        };
        const QColor surface = sample(bounds.left() + 6);
        QCOMPARE(surface.lightness() < 128, mode == DashboardAppearance::Mode::Dark);
        QCOMPARE(surface, sample(bounds.left() - 4));
        QCOMPARE(surface, sample(tree->header()->sectionViewportPosition(3) + 5));
        QVERIFY(DashboardColorContrast::contrastRatio(surface, appearance.effectiveForeground()) >= 4.5);
    }
    auto *type = window.findChild<QComboBox *>("planTypeFilter");
    QVERIFY(type);
    QCOMPARE(type->count(), 4);
    type->setCurrentIndex(type->findData("plan"));
    QVERIFY(!row("plan-1")->isHidden() && !row("plan-399")->isHidden());
    QCOMPARE(row("plan-1")->parent(), row("milestone"));
    QVERIFY(!row("roadmap")->isHidden());
    type->setCurrentIndex(type->findData("roadmap"));
    QVERIFY(!row("roadmap")->isHidden() && row("plan-1")->isHidden());
    type->setCurrentIndex(0);

    auto *detail = window.findChild<QWidget *>("planDetailView");
    auto *actionRow = row("plan-1");
    tree->scrollToItem(actionRow);
    const auto point = QPoint(tree->header()->sectionViewportPosition(3) + tree->header()->sectionSize(3) / 2,
                              tree->visualItemRect(actionRow).center().y());
    const auto inspectMenu = [&](const auto &trigger) {
        bool opened = false;
        QTimer observer;
        connect(&observer, &QTimer::timeout, &window, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) return;
            const auto capture = qEnvironmentVariable("CIRNET_PLANNING_MENU_CAPTURE");
            if (!capture.isEmpty()) menu->grab().save(capture);
            const auto actions = menu->actions();
            const bool iconsReady = std::all_of(actions.cbegin(), actions.cend(), [](const QAction *action) {
                if (action->isSeparator()) return true;
                const auto icon = action->icon().pixmap(QSize(16, 16), 2.0);
                if (icon.isNull() || icon.size() != QSize(32, 32)) return false;
                const auto image = icon.toImage();
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x)
                        if (image.pixelColor(x, y).alpha() > 0) return true;
                return false;
            });
            opened = menu->objectName() == "roadmapContextMenu" && iconsReady
                && menu->findChild<QAction *>("roadmapArchive")
                && menu->findChild<QAction *>("roadmapPermanentDelete")
                && !menu->findChild<QAction *>("roadmapAddChild");
            menu->close();
        });
        observer.setSingleShot(true);
        observer.start(0);
        trigger();
        return opened && !detail->isVisible() && tree->currentItem() == actionRow;
    };
    QTest::mouseMove(tree->viewport(), point);
    QVERIFY(inspectMenu([&] { QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, point); }));
    QCOMPARE(tree->currentColumn(), 3);
    QVERIFY(inspectMenu([&] { QTest::keyClick(tree, Qt::Key_Space); }));
    tree->setCurrentItem(actionRow, 0);
    QVERIFY(inspectMenu([&] { QTest::keyClick(tree, Qt::Key_F10, Qt::ShiftModifier); }));

    QVERIFY(!row("retired-roadmap") || row("retired-roadmap")->isHidden());
    filters->setCurrentIndex(filters->findData("cirnetlab/cirnet-testing"));
    QVERIFY(!row("plan-0")->isHidden() && !row("plan-1")->isHidden() && row("plan-399")->isHidden());
    filters->setCurrentIndex(filters->findData("organization"));
    QVERIFY(!row("roadmap")->isHidden() && row("plan-1")->isHidden());
    filters->setCurrentIndex(0);
    status->setCurrentIndex(status->findData("verified"));
    QVERIFY(!row("plan-1")->isHidden() && row("plan-2")->isHidden());
    status->setCurrentIndex(0);
    auto *roadmap = row("roadmap");
    tree->scrollToItem(roadmap, QAbstractItemView::PositionAtTop);
    const auto roadmapBounds = tree->visualItemRect(roadmap);
    const QPoint disclosure(roadmapBounds.left() - tree->indentation() / 2, roadmapBounds.center().y());
    QVERIFY(roadmap->isExpanded());
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, disclosure);
    QVERIFY(!roadmap->isExpanded());
    tree->setCurrentItem(roadmap);
    refresh->click();
    QTRY_VERIFY(refresh->isEnabled());
    QCOMPARE(tree->currentItem(), roadmap);
    QVERIFY(!roadmap->isExpanded());
    search->setText("plan-398");
    QTRY_VERIFY(roadmap->isExpanded());
    QVERIFY(!row("plan-398")->isHidden() && row("plan-397")->isHidden());
    QCOMPARE(row("plan-398")->parent(), row("milestone"));
    search->clear();
    QTRY_VERIFY(!roadmap->isExpanded());
    roadmap->setExpanded(true);
    tree->setCurrentItem(row("plan-398"));
    tree->scrollToItem(row("plan-398"));
    const auto scroll = tree->verticalScrollBar()->value();
    QVERIFY(scroll > 0);
    refresh->click();
    QTRY_VERIFY(refresh->isEnabled());
    QCOMPARE(tree->currentItem(), row("plan-398"));
    QCOMPARE(tree->verticalScrollBar()->value(), scroll);

    auto *tabs = detail->findChild<QTabWidget *>("planDetailTabs");
    auto *back = detail->findChild<QPushButton *>("planBack");
    auto *root = detail->findChild<QPushButton *>("planBackToList");
    QVERIFY(tabs && back && root);
    const auto breadcrumbs = [detail] {
        QStringList ids;
        for (auto *link : detail->findChildren<QPushButton *>("planBreadcrumbAncestor"))
            ids.append(link->property("recordId").toString());
        return ids;
    };
    const auto clickRecord = [tree](QTreeWidgetItem *item) {
        tree->scrollToItem(item);
        const auto bounds = tree->visualItemRect(item);
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
                          QPoint(bounds.left() + 45, bounds.center().y()));
    };
    const auto childIds = [tabs] {
        QStringList ids;
        for (auto *button : tabs->widget(1)->findChildren<QPushButton *>("planRelatedRecord"))
            ids.append(button->property("recordId").toString());
        return ids;
    };
    const auto chooseChild = [tabs](const QString &id) {
        for (auto *button : tabs->widget(1)->findChildren<QPushButton *>("planRelatedRecord")) {
            if (button->property("recordId") != id) continue;
            button->setFocus();
            button->click();
            return true;
        }
        return false;
    };
    auto *roadmapB = row("roadmap-b");
    tree->scrollToItem(roadmapB);
    const auto bounds = tree->visualItemRect(roadmapB);
    const int recordRight = tree->header()->sectionViewportPosition(0) + tree->header()->sectionSize(0);
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
                      QPoint(recordRight - 15, bounds.center().y()));
    QCOMPARE(tree->currentItem(), roadmapB);
    QVERIFY(!detail->isVisible());
    clickRecord(roadmap);
    QTRY_VERIFY(detail->isVisible());
    tabs->setCurrentIndex(1);
    QCOMPARE(childIds(), QStringList{"milestone"});
    QVERIFY(back->isEnabled() && root->isVisible() && breadcrumbs().isEmpty());
    back->click();
    QVERIFY(!detail->isVisible());

    clickRecord(roadmapB);
    QTRY_VERIFY(detail->isVisible());
    tabs->setCurrentIndex(1);
    QCOMPARE(childIds(), (QStringList{"milestone-b", "milestone-empty"}));
    QVERIFY(chooseChild("milestone-empty"));
    QTRY_COMPARE(breadcrumbs(), QStringList{"roadmap-b"});
    QVERIFY(back->isEnabled() && root->isVisible());
    tabs->setCurrentIndex(1);
    QVERIFY(childIds().isEmpty());
    back->click();
    QTRY_COMPARE(childIds(), (QStringList{"milestone-b", "milestone-empty"}));
    QCOMPARE(tabs->currentIndex(), 1);

    // The source changed after the catalog was read, but the record revision did not.
    QCOMPARE(row("plan-1")->text(2), "Verified");
    QFile revised(workspace.filePath("revised-planning-tree"));
    QVERIFY(revised.open(QIODevice::WriteOnly));
    revised.close();
    QVERIFY(chooseChild("milestone-b"));
    QTRY_VERIFY(tabs->tabText(1).contains("Development plans"));
    tabs->setCurrentIndex(1);
    QCOMPARE(childIds(), (QStringList{"b-zulu", "b-alpha", "b-new"}));
    const auto childLabels = tabs->widget(1)->findChildren<QLabel *>();
    QVERIFY(std::any_of(childLabels.cbegin(), childLabels.cend(),
        [](const auto *label) { return label->objectName() == "planRecordBadge" && label->text() == "Verified"; }));
    QVERIFY(std::any_of(childLabels.cbegin(), childLabels.cend(),
        [](const auto *label) { return label->text() == "cirnet-testing"; }));
    QVERIFY(chooseChild("b-zulu"));
    QTRY_VERIFY(tabs->tabText(1).contains("Requirements"));
    QCOMPARE(breadcrumbs(), (QStringList{"roadmap-b", "milestone-b"}));
    auto *reference = detail->findChild<QToolButton *>("planReferenceDetails");
    QVERIFY(reference && reference->text() == "behavior.md" && !reference->isChecked());
    reference->click();
    const auto copyButtons = detail->findChildren<QPushButton *>("planCopyValue");
    const auto sha = std::find_if(copyButtons.cbegin(), copyButtons.cend(), [](auto *button) {
        return button->accessibleName().contains("SHA-256");
    });
    QVERIFY(sha != copyButtons.cend() && (*sha)->isVisible());
    const auto priorClipboard = QApplication::clipboard()->text();
    (*sha)->click();
    const auto copied = QApplication::clipboard()->text();
    QApplication::clipboard()->setText(priorClipboard);
    QCOMPARE(copied, QString(64, '9'));
    tabs->setCurrentIndex(2);
    const auto ancestorLinks = detail->findChildren<QPushButton *>("planBreadcrumbAncestor");
    ancestorLinks.constFirst()->click();
    QTRY_VERIFY(tabs->tabText(1).contains("Milestones"));
    QVERIFY(breadcrumbs().isEmpty());
    back->click();
    QTRY_COMPARE(tabs->currentIndex(), 2);
    QCOMPARE(breadcrumbs(), (QStringList{"roadmap-b", "milestone-b"}));
    back->click();
    QTRY_COMPARE(tabs->currentIndex(), 1);
    QCOMPARE(childIds(), (QStringList{"b-zulu", "b-alpha", "b-new"}));
    back->click();
    QTRY_VERIFY(tabs->tabText(1).contains("Milestones"));
    QCOMPARE(tabs->currentIndex(), 1);
    root->click();
    QVERIFY(!detail->isVisible());
    QCOMPARE(tree->currentItem(), roadmapB);
    QCOMPARE(row("plan-1")->text(2), "Reverification needed");

    clickRecord(row("milestone"));
    QTRY_VERIFY(detail->isVisible() && tabs->tabText(1).contains("Development plans"));
    auto *viewAll = tabs->widget(0)->findChild<QPushButton *>("planViewAllChildren");
    QVERIFY(viewAll && viewAll->isVisible());
    QCOMPARE(viewAll->text(), "View all 399 plans");
    viewAll->click();
    QCOMPARE(tabs->currentIndex(), 1);
    auto *childScroll = qobject_cast<QScrollArea *>(tabs->widget(1));
    QVERIFY(childScroll);
    auto *last = [&] () -> QPushButton * {
        for (auto *link : childScroll->findChildren<QPushButton *>("planRelatedRecord"))
            if (link->property("recordId") == "plan-398") return link;
        return nullptr;
    }();
    QVERIFY(last);
    QTRY_VERIFY(childScroll->verticalScrollBar()->maximum() > 0);
    childScroll->ensureWidgetVisible(last);
    last->setFocus();
    const int childOffset = childScroll->verticalScrollBar()->value();
    QVERIFY(childOffset > 0);
    const QPoint endOfRow(last->width() - 10, last->height() / 2);
    QCOMPARE(childScroll->viewport()->childAt(last->mapTo(childScroll->viewport(), endOfRow)),
             static_cast<QWidget *>(last));
    QTest::mouseClick(last, Qt::LeftButton, Qt::NoModifier, endOfRow);
    QTRY_VERIFY(tabs->tabText(1).contains("Requirements"));
    back->click();
    QTRY_COMPARE(tabs->currentIndex(), 1);
    QTRY_COMPARE(childScroll->verticalScrollBar()->value(), childOffset);
    QTRY_VERIFY(window.focusWidget() && window.focusWidget()->property("recordId").toString() == "plan-398");
    root->click();
    QVERIFY(!detail->isVisible());

    clickRecord(row("plan-399"));
    QTRY_VERIFY(detail->isVisible());
    QVERIFY(breadcrumbs().isEmpty() && back->isEnabled());
    QVERIFY(!detail->findChild<QToolButton *>("planDetailTechnical"));
    QVERIFY(!detail->findChild<QToolButton *>("planReferenceDetails"));
    root->click();
    clickRecord(row("orphan-plan"));
    QTRY_VERIFY(detail->isVisible());
    QVERIFY(breadcrumbs().isEmpty());
    const auto crumbs = detail->findChildren<QLabel *>("planBreadcrumbCurrent");
    QVERIFY(std::any_of(crumbs.cbegin(), crumbs.cend(),
        [](const auto *label) { return label->text().startsWith("Parent unavailable"); }));
    root->click();
    tree->setCurrentItem(row("plan-1"), 0);
    QTest::keyClick(tree, Qt::Key_Space);
    QTRY_VERIFY(detail->isVisible());
    auto *edit = detail->findChild<QPushButton *>("planEdit");
    auto *recordActions = detail->findChild<QPushButton *>("planDetailMenu");
    QVERIFY(edit && edit->isVisible() && recordActions && recordActions->isVisible());
    QCOMPARE(recordActions->height(), edit->height());
    QCOMPARE(recordActions->y(), edit->y());
    const auto labels = detail->findChildren<QLabel *>();
    QVERIFY(std::any_of(labels.cbegin(), labels.cend(),
        [](const auto *label) { return label->text().contains("Reverification needed"); }));
}

void DashboardTest::projectCatalog()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir(".cirnet"));
    QString error;
    const auto initial = DashboardTools::loadCatalog(root.path(), &error);
    QVERIFY(!initial.isEmpty() && error.isEmpty());
    const auto load = [&](QByteArray rows) {
        QFile file(root.filePath(".cirnet/environment-tools.json"));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return QList<DashboardTools::ToolDefinition>{};
        file.write("{\"schemaVersion\":1,\"tools\":[" + rows + "]}");
        file.close();
        return DashboardTools::loadCatalog(root.path(), &error);
    };
    const QByteArray tool = R"({"id":"demo","program":"demo","name":"Example","minimumVersion":"1.2","path":"bin/demo","dependencies":["cargo"]})";
    const auto extended = load(tool);
    QCOMPARE(extended.size(), initial.size() + 1);
    QVERIFY(error.isEmpty() && extended.last().discoveryOnly && extended.last().adapter.isEmpty());
    for (const auto &bad : {tool + "," + tool, QByteArray(tool).replace("bin/demo","../demo"),
                            QByteArray(tool).replace("cargo","demo"), QByteArray(tool).replace("name","command")}) {
        QCOMPARE(load(bad).size(), initial.size());
        QVERIFY(!error.isEmpty());
    }
    QCOMPARE(load(tool).size(), extended.size());
    QVERIFY(error.isEmpty());
}

void DashboardTest::toolsWorkspaceLayout()
{
    const QJsonArray checks{
        QJsonObject{{"adapter", "cargo-test"}, {"id", "a"}, {"executable", "bin/cargo"}},
        QJsonObject{{"adapter", "cargo-test"}, {"id", "b"}, {"executable", "bin/cargo"}},
        QJsonObject{{"adapter", "cargo-test"}, {"id", "c"}, {"executable", "other/cargo"}}};
    const auto counts = DashboardTools::readiness(checks, {"a", "c"}, "cargo-test", "bin/cargo");
    QCOMPARE(counts.total, 3);
    QCOMPARE(counts.matched, 2);
    QCOMPARE(counts.ready, 1);
    QJsonObject identity{{"tool", "rustc"}, {"version", "1.9"}, {"executable", "bin/rustc"}};
    const auto inventory = DashboardTools::environmentRows({{"rustc", identity}, {"clang", QJsonValue::Null}}, true, false);
    const auto resolved = DashboardTools::environmentRows({{"tools", QJsonArray{identity}},
                                                          {"missing", QJsonObject{{"clang", QJsonObject{}}}}}, false, true);
    QCOMPARE(inventory.size(), 2);
    QCOMPARE(resolved.size(), 2);
    QCOMPARE(resolved.first().at(1), "Chưa đầy đủ");
    const auto unresolved = DashboardTools::environmentRows(
        {{"missing", QJsonObject{{"cargo", QJsonObject{{"minimum", "1.88"}}}}}}, false, false);
    QVERIFY(unresolved.first().at(2).contains("1.88"));
    QCOMPARE(DashboardTools::environmentCounts(inventory).detected, 1);
    QCOMPARE(DashboardTools::environmentCounts(resolved).missing, 1);
    QCOMPARE(DashboardTools::environmentCounts({}).detected, 0);
    QVERIFY(DashboardTools::environmentRows({}, false, false).isEmpty());
    const auto preview = DashboardTools::reviewSummary({{"commands", QJsonArray{QJsonObject{
        {"executable", "bin/cargo"}, {"arguments", QJsonArray{"test", "--offline"}}}}}}, true, false);
    QVERIFY(preview.contains("bin/cargo") && preview.contains("--offline"));
    QSettings prefs(root_.filePath("tools-layout.ini"), QSettings::IniFormat);
    const QString overrideKey = "workspace/tools/vitest";
    prefs.setValue(overrideKey, root_.filePath("missing-node.exe"));
    Testing::ProductEditor profileHost(connection_, false);
    ToolsWorkspace page(connection_, prefs, false);
    profileHost.bind(page);
    QVERIFY(!page.findChild<Testing::ProductEditor *>());
    page.setRepository({root_.path(), QString(40, 'd'), {}});
    page.resize(1220, 680);
    page.show();
    auto *tabs = page.findChild<QTabWidget *>();
    QVERIFY(qobject_cast<DashboardTabWidget *>(tabs));
    QCOMPARE(tabs->tabText(0), "Requirements");
    QCOMPARE(tabs->tabText(1), "Inventory");
    QCOMPARE(tabs->tabText(2), "Profiles");
    QSignalSpy editorRequest(&page, &ToolsWorkspace::productEditorRequested);
    page.showProfiles();
    QCOMPARE(editorRequest.count(), 1);
    auto *editor = &profileHost;
    editor->setGeometry(page.rect());
    editor->show();
    editor->raise();
    auto *advanced = editor->findChild<QToolButton *>("profileAdvanced");
    auto *executable = editor->findChild<QLineEdit *>("productProfileExecutable");
    QVERIFY(advanced && executable && !executable->isVisible());
    advanced->setFocus();
    QTest::keyClick(advanced, Qt::Key_Space);
    QVERIFY(advanced->isChecked() && executable->isVisible());
    QTest::keyClick(advanced, Qt::Key_Space);
    QVERIFY(!executable->isVisible());
    auto *field = editor->findChild<QLineEdit *>("productProfileCheckId");
    auto *output = editor->findChild<QPlainTextEdit *>("productProfileResult");
    output->setPlainText("stale");
    QTest::keyClicks(field, "draft");
    QVERIFY(output->toPlainText().isEmpty());
    QVERIFY(!editor->findChild<QPushButton *>("productProfileNewCheck"));
    QVERIFY(!editor->findChild<QPushButton *>("productProfileLoad")->isEnabled());
    QVERIFY(!editor->findChild<QComboBox *>("profileCheckList")->isEnabled());
    page.retranslate(true);
    QCOMPARE(field->text(), "draft");
    page.setRepository({root_.path(), QString(40, 'e'), {}});
    QVERIFY(field->text().isEmpty());
    page.setRepository({root_.path(), QString(40, 'd'), {}});
    QCOMPARE(field->text(), "draft");
    QVERIFY(!editor->findChild<QPushButton *>("productProfileSave")->isEnabled());
    auto *table = page.findChild<QTableView *>("toolTable");
    auto *filter = page.findChild<QComboBox *>("toolStatusFilter");
    QVERIFY(filter);
    editor->hide();
    tabs->setCurrentIndex(2);
    QVERIFY(!page.findChild<QPushButton *>("toolScan"));
    QCOMPARE(table->model()->columnCount(), 4);
    QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton *>("toolRefresh")->isEnabled(), 20000);
    auto *scanStatus = page.findChild<QLabel *>("toolScanStatus");
    QVERIFY(scanStatus && scanStatus->isHidden() && scanStatus->text().isEmpty());
    auto *state = page.findChild<QLabel *>("toolState");
    QVERIFY(!state->text().isEmpty());
    QVERIFY(!state->text().contains("Đang quét"));
    filter->setCurrentIndex(3);
    QVERIFY(table->model()->rowCount() > 0);
    auto *search = page.findChild<QLineEdit *>("toolSearch");
    search->setText("Vitest");
    QCOMPARE(table->model()->rowCount(), 0);
    filter->setCurrentIndex(0);
    QCOMPARE(table->model()->rowCount(), 1);
    auto *reset = page.findChild<QPushButton *>("toolRepair");
    QVERIFY(reset && reset->isVisible());
    auto *scope = page.findChild<QComboBox *>("environmentScope");
    QVERIFY(scope && scope->isEnabled());
    QCOMPARE(scope->currentIndex(), 0);
    scope->setCurrentIndex(1);
    emit scope->activated(1);
    const auto scopedKey = dashboardToolSettingsKey(prefs, root_.path(), "vitest");
    QVERIFY(scopedKey != overrideKey);
    QCOMPARE(dashboardToolSettingsKey(prefs, root_.filePath("other"), "vitest"), overrideKey);
    QTRY_VERIFY_WITH_TIMEOUT(page.findChild<QPushButton *>("toolRefresh")->isEnabled(), 20000);
    QVERIFY(!reset->isVisible() && prefs.contains(overrideKey));
    scope->setCurrentIndex(0);
    emit scope->activated(0);
    QTRY_VERIFY_WITH_TIMEOUT(reset->isVisible() && reset->isEnabled(), 20000);
    QCOMPARE(dashboardToolSettingsKey(prefs, root_.path(), "vitest"), overrideKey);
    const auto answerReset = [&](QMessageBox::StandardButton answer) {
        QTimer::singleShot(0, &page, [answer] {
            auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            if (auto *button = dialog->button(answer)) button->click();
            else dialog->reject();
        });
        reset->click();
    };
    answerReset(QMessageBox::Cancel);
    QVERIFY(prefs.contains(overrideKey));
    answerReset(QMessageBox::Yes);
    QVERIFY(!prefs.contains(overrideKey));
    QTRY_VERIFY(!reset->isVisible());
    auto *split = page.findChild<QSplitter *>("toolSplit");
    QVERIFY(split);
    QTRY_COMPARE(split->orientation(), Qt::Horizontal);
    auto *handle = split->handle(1);
    const auto centerColor = [handle] {
        const auto snapshot = handle->grab().toImage();
        return snapshot.pixelColor(snapshot.rect().center()).rgba();
    };
    const auto accent = handle->palette().color(QPalette::Highlight);
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(handle, &leave);
    const auto restingColor = centerColor();
    QVERIFY(restingColor != accent.rgba());
    const auto center = handle->rect().center();
    QEnterEvent enter(center, handle->mapTo(&page, center), handle->mapToGlobal(center));
    QCoreApplication::sendEvent(handle, &enter);
    QCOMPARE(centerColor(), accent.rgba());
    const auto grip = handle->grab().toImage();
    QCOMPARE(grip.pixelColor(grip.width() / 2, 8).rgba(), accent.rgba());
    QCOMPARE(grip.pixelColor(grip.width() / 2, grip.height() - 9).rgba(), accent.rgba());
    QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, center);
    QCoreApplication::sendEvent(handle, &leave);
    QCOMPARE(centerColor(), accent.lighter(125).rgba());
    QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, QPoint(-2, center.y()));
    QCOMPARE(centerColor(), restingColor);

    const int paneWidth = split->sizes().front();
    handle->setFocus();
    QCOMPARE(centerColor(), restingColor);
    QTest::keyClick(handle, Qt::Key_Left);
    QVERIFY(split->sizes().front() < paneWidth);
    page.resize(770, 600);
    QTRY_COMPARE(split->orientation(), Qt::Vertical);
    QVERIFY(page.width() <= 770);
    search->clear();
    auto *verticalScroll = dashboardVerticalScrollBar(table);
    const auto viewport = table->viewport();
    const auto header = table->horizontalHeader();
    QTRY_VERIFY(verticalScroll->isVisible() && verticalScroll->maximum() > 0);
    QCOMPARE(header->geometry().right(), viewport->geometry().right());
    QCOMPARE(viewport->geometry().right(), table->contentsRect().right());
    QVERIFY(verticalScroll->mapTo(table, QPoint(0, 0)).x() <= viewport->geometry().right());
    QVERIFY(verticalScroll->mapTo(table, QPoint(0, 0)).y() >= header->geometry().bottom());
    const auto populatedWidth = viewport->width();
    verticalScroll->setValue(verticalScroll->maximum());
    QCOMPARE(verticalScroll->value(), verticalScroll->maximum());
    search->setText("Vitest");
    QTRY_VERIFY(!verticalScroll->isVisible());
    QCOMPARE(viewport->width(), populatedWidth);
    const auto folder = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    if (!folder.isEmpty()) {
        for (const bool vi : {false, true}) {
            const QString locale = vi ? "vi" : "en";
            QSettings settings(root_.filePath("tools-shots-" + locale + ".ini"), QSettings::IniFormat);
            settings.setValue("appearance/mode", vi ? "dark" : "light");
            settings.setValue("vietnamese", vi);
            settings.setValue("autoRefresh", false);
            Dashboard window(connection_, settings);
            window.resize(1366, 768);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            auto *nav = window.findChild<QListWidget *>("navigation");
            nav->setCurrentRow(12);
            auto *tools = window.findChild<ToolsWorkspace *>();
            QVERIFY(tools);
            auto *views = tools->findChild<DashboardTabWidget *>();
            QTRY_VERIFY_WITH_TIMEOUT(tools->findChild<QPushButton *>("toolRefresh")->isEnabled(), 20000);
            for (const bool compact : {false, true}) {
                const QString width = compact ? "compact" : "wide";
                // Stay inside the Windows work area at 125% scale.
                const QSize requested = compact ? QSize(1000, 720) : QSize(1600, 840);
                window.resize(requested);
                for (int i = 0; i < views->count(); ++i) {
                    views->setCurrentIndex(i);
                    if (i == 2) QVERIFY(tools->findChild<QLineEdit *>("toolSearch")->isVisible());
                    QCoreApplication::processEvents();
                    QCOMPARE(window.size(), requested);
                    QVERIFY(window.grab().save(QDir(folder).filePath(
                        QString("tools-%1-%2-%3.png").arg(locale, width).arg(i))));
                    if (i == 2) {
                        auto *toolsTable = tools->findChild<QTableView *>("toolTable");
                        QCOMPARE(toolsTable->horizontalHeader()->geometry().right(), toolsTable->contentsRect().right());
                        QCOMPARE(toolsTable->viewport()->geometry().right(), toolsTable->contentsRect().right());
                        if (!compact) {
                            auto *grip = tools->findChild<QSplitter *>("toolSplit")->handle(1);
                            const auto position = grip->rect().center();
                            QEnterEvent hover(position, grip->mapTo(&window, position), grip->mapToGlobal(position));
                            QCoreApplication::sendEvent(grip, &hover);
                            QVERIFY(window.grab().save(QDir(folder).filePath("splitter-hover-" + locale + ".png")));
                            QEvent exitHover(QEvent::Leave);
                            QCoreApplication::sendEvent(grip, &exitHover);
                        }
                    }
                }
            }
            window.resize(1366, 768);
            nav->setCurrentRow(10);
            auto *archive = window.findChild<DashboardTabWidget *>("archiveTabs");
            QVERIFY(archive);
            archive->setCurrentIndex(2);
            auto *history = window.findChild<QTableView *>("records");
            QTRY_COMPARE(history->model()->rowCount(), 2);
            QTRY_VERIFY(window.findChild<QLabel *>("taskTableStatus")->isHidden());
            QVERIFY(window.grab().save(QDir(folder).filePath("archive-" + locale + ".png")));
            nav->setCurrentRow(6);
            auto *testing = window.findChild<DashboardTabWidget *>("testingWorkspaceTabs");
            QVERIFY(testing && testing->isVisible());
            QVERIFY(window.grab().save(QDir(folder).filePath("testing-" + locale + ".png")));
            tools->showProfiles();
            auto *profileEditor = testing->findChild<QWidget *>("testingProfileEditor");
            QVERIFY(profileEditor && profileEditor->isVisible() && testing->isAncestorOf(profileEditor));
            auto *review = profileEditor->findChild<QLabel *>("profileReview");
            QTRY_VERIFY(review && review->isVisible());
            QCOMPARE(review->font().family(), tools->font().family());
            const auto background = review->grab().toImage().pixelColor(5, 5);
            const auto ink = review->palette().color(QPalette::WindowText);
            QVERIFY(qAbs(background.lightness() - ink.lightness()) > 90);
            QCOMPARE(background.lightness() < 128, vi);
            QVERIFY(window.grab().save(QDir(folder).filePath("profiles-" + locale + ".png")));
            nav->setCurrentRow(8);
            auto *reports = window.findChild<DashboardTabWidget *>("reportTabs");
            QVERIFY(reports && reports->isVisible());
            QVERIFY(window.grab().save(QDir(folder).filePath("reports-" + locale + ".png")));
        }
    }
}

void DashboardTest::managedToolchainsRevision()
{
    const auto original = qgetenv("CIRNET_TOOLCHAINS_EXE");
    const auto originalRoot = qgetenv("CIRNET_TOOLCHAINS_ROOT");
    const auto originalHash = qgetenv("CIRNET_TOOLCHAINS_SHA256");
    const auto restore = qScopeGuard([&] {
        for (const auto &[name, value] : {std::pair{"CIRNET_TOOLCHAINS_EXE", original},
                 std::pair{"CIRNET_TOOLCHAINS_ROOT", originalRoot}, std::pair{"CIRNET_TOOLCHAINS_SHA256", originalHash}}) {
            if (value.isNull()) qunsetenv(name);
            else qputenv(name, value);
        }
    });
    auto executable = QCoreApplication::applicationDirPath() + "/dashboard_ipc_fixture";
#ifdef Q_OS_WIN
    executable += ".exe";
#endif
    QTemporaryDir deployment(QDir::temp().filePath("c-XXXXXX"));
    QVERIFY(deployment.isValid());
    QFile file(executable);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QVERIFY(hash.addData(&file));
    file.close();
    const auto digest = QString::fromLatin1(hash.result().toHex());
    const QDir state(deployment.path());
    const auto directory = "clients/" + digest;
    QVERIFY(state.mkpath(directory));
    auto client = state.filePath(directory + "/cirnet-toolchains");
#ifdef Q_OS_WIN
    client += ".exe";
#endif
    QVERIFY(QFile::copy(executable, client));
    QFile selection(state.filePath("client.json"));
    QVERIFY(selection.open(QIODevice::WriteOnly));
    QVERIFY(selection.write(QJsonDocument(QJsonObject{{"schema", 1}, {"sha256", digest}}).toJson()) > 0);
    selection.close();
    qunsetenv("CIRNET_TOOLCHAINS_EXE");
    qunsetenv("CIRNET_TOOLCHAINS_SHA256");
    QVERIFY(qputenv("CIRNET_TOOLCHAINS_ROOT", QFile::encodeName(state.path())));
    QSettings preferences(root_.filePath("toolchains.ini"), QSettings::IniFormat);
    preferences.setValue("appearance/mode", "light");
    Dashboard window(connection_, preferences);
    window.findChild<QListWidget *>("navigation")->setCurrentRow(12);
    auto *page = window.findChild<ToolsWorkspace *>();
    QVERIFY(page);
    auto *environmentTabs = page->findChild<DashboardTabWidget *>();
    environmentTabs->setCurrentIndex(0);
    window.resize(1366, 768);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const QString path = root_.path();
    const QString revision(40, 'b');
    page->setRepository({path, revision, {}});
    auto *resolve = page->findChild<QPushButton *>("managedToolchainsRefresh");
    auto *result = page->findChild<QPlainTextEdit *>("managedToolchainsResult");
    QVERIFY(resolve && result);
    resolve->click();
    QTRY_VERIFY2_WITH_TIMEOUT(result->toPlainText().contains(revision), qPrintable(result->toPlainText()), 6000);
    const auto request = QJsonDocument::fromJson(result->toPlainText().toUtf8()).object();
    QCOMPARE(request.value("repository").toString(), path);
    QCOMPARE(request.value("revision").toString(), revision);
    QVERIFY(request.value("verification").toBool());
    auto *detected = page->findChild<QLabel *>("environmentDetected");
    auto *missing = page->findChild<QLabel *>("environmentMissing");
    QCOMPARE(detected->text(), "Detected 1");
    QCOMPARE(missing->text(), "Missing 1");
    QVERIFY(detected->isVisible() && missing->isVisible());
    QCOMPARE(page->findChild<QTableView *>("environmentTools")->model()->rowCount(), 2);
    page->retranslate(true);
    QCOMPARE(missing->text(), "Còn thiếu 1");
    page->retranslate(false);
    auto *disclosure = page->findChild<QToolButton *>("environmentRaw");
    QVERIFY(disclosure && !result->isVisible());
    QTest::mouseClick(disclosure, Qt::LeftButton);
    QVERIFY(result->isVisible());
    const QRect viewportBefore = result->viewport()->geometry();
    result->setFocus();
    QCOMPARE(result->viewport()->geometry(), viewportBefore);
    disclosure->setFocus();
    QCOMPARE(result->viewport()->geometry(), viewportBefore);
    const auto screenshots = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    if (!screenshots.isEmpty()) {
        QCoreApplication::processEvents();
        QVERIFY(window.grab().save(QDir(screenshots).filePath("environment-resolved.png")));
    }
    QTest::mouseClick(disclosure, Qt::LeftButton);
    QVERIFY(!result->isVisible());
    auto *filter = page->findChild<QLineEdit *>("environmentSearch");
    auto *table = page->findChild<QTableView *>("environmentTools");
    filter->setText("rustc");
    QCOMPARE(table->model()->rowCount(), 1);
    environmentTabs->setCurrentIndex(1);
    QVERIFY(result->toPlainText().isEmpty() && !table->isVisible());
    resolve->click();
    QTRY_VERIFY_WITH_TIMEOUT(result->toPlainText().contains("fixture-tool"), 6000);
    QCOMPARE(table->model()->rowCount(), 1);
    environmentTabs->setCurrentIndex(0);
    page->setRepository({path, QString(40, 'e'), {}});
    resolve->click();
    QTRY_VERIFY_WITH_TIMEOUT(result->toPlainText().contains("stale"), 6000);
    QVERIFY(!table->isVisible());
    QVERIFY(qputenv("CIRNET_TOOLCHAINS_EXE", QFile::encodeName(executable)));
    QVERIFY(qputenv("CIRNET_TOOLCHAINS_SHA256", QByteArray(64, '0')));
    resolve->click();
    QVERIFY(result->toPlainText().contains("checksum changed"));
}

void DashboardTest::repositoryRegistry()
{
    QTemporaryDir fixture(root_.filePath("registry-XXXXXX"));
    QVERIFY(fixture.isValid());
    const QDir base(fixture.path());
    const auto discovery = base.filePath("checkouts");
    const auto toolkit = base.filePath("toolkit");
    const auto storage = base.filePath("storage");
    const auto storageSettings = base.filePath("storage/.cirnet/storage-archives/cirnet-devkit/dashboard");
    QVERIFY(QDir().mkpath(discovery) && QDir().mkpath(toolkit + "/desktop") && QDir().mkpath(toolkit + "/scripts")
        && QDir().mkpath(storageSettings));
    const auto save = [](const QString &path, const QByteArray &contents) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(contents) == contents.size();
    };
    QVERIFY(save(toolkit + "/desktop/read-core.ps1", {}) && save(toolkit + "/scripts/run-verification.ps1", {}));
    const auto setDiscoveryRoot = [&](const QString &root) {
        return save(storageSettings + "/storage.json", QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"directory", root}}).toJson());
    };
    QVERIFY(setDiscoveryRoot(discovery));
    const auto git = [](const QString &path, const QStringList &args) {
        QProcess command;
        command.start("git", QStringList{"-C", path, "-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
            "-c", "commit.gpgsign=false"} + args);
        if (!command.waitForFinished(5000) || command.exitStatus() != QProcess::NormalExit || command.exitCode() != 0) return QString{};
        return QString::fromUtf8(command.readAllStandardOutput()).trimmed();
    };
    const auto create = [&](const QString &path, const QString &identity) {
        QDir().mkpath(path);
        git(path, {"init", "--quiet", "--template="});
        git(path, {"remote", "add", "origin", "https://github.com/cirnetlab/" + identity + ".git"});
        save(path + "/package.json", "{}\n");
        git(path, {"add", "--", "package.json"});
        git(path, {"commit", "--no-verify", "--quiet", "-m", identity});
        return git(path, {"rev-parse", "HEAD"});
    };
    const auto alpha = discovery + "/alpha";
    const auto beta = discovery + "/beta";
    const auto outside = base.filePath("manual-checkout");
    const auto pinned = create(alpha, "alpha");
    QVERIFY(pinned.size() == 40 && create(beta, "beta").size() == 40 && create(outside, "manual-checkout").size() == 40);
    const auto profile = base.filePath("alpha-profile.json");
    QVERIFY(save(profile, QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"repository", alpha}, {"revision", pinned},
        {"checks", QJsonArray{QJsonObject{{"id", "fixture"}}}}}).toJson()));
    const auto settingsDir = base.filePath("settings");
    QVERIFY(QDir().mkpath(settingsDir));
    QSettings preferences(settingsDir + "/registry.ini", QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("workspace/repositories", QJsonDocument(QJsonArray{
        QJsonObject{{"path", alpha}, {"revision", pinned}, {"profile", profile}}}).toJson());
    auto connection = connection_;
    connection.repository = toolkit;
    connection.storageRoot = storage;
    Dashboard window(connection, preferences);
    window.resize(1100, 850);
    window.show();
    auto *nav = window.findChild<QListWidget *>("navigation");
    nav->setCurrentRow(1);
    auto *registry = window.findChild<RepositoryWorkspace *>();
    auto *table = registry->findChild<QTableView *>("repositoryTable");
    auto *refresh = registry->findChild<QPushButton *>("repositoryRefresh");
    auto *activate = registry->findChild<QPushButton *>("repositoryActivate");
    auto *head = registry->findChild<QLabel *>("repositoryHead");
    auto *scope = registry->findChild<QLabel *>("repositoryScope");
    auto *lastObserved = registry->findChild<QLabel *>("repositoryLastObserved");
    auto *status = registry->findChild<QWidget *>("repositoryStatus");
    auto *reason = registry->findChild<QLabel *>("repositoryIssue");
    const auto choose = [&](const QString &path) {
        for (int i = 0; i < table->model()->rowCount(); ++i) {
            if (QDir::fromNativeSeparators(table->model()->index(i, 1).data().toString()) != path) continue;
            table->setCurrentIndex(table->model()->index(i, 0));
            return true;
        }
        return false;
    };
    const auto removeEnabled = [&](QMessageBox::StandardButton answer = QMessageBox::NoButton, QString *reason = nullptr) {
        int enabled = -1;
        table->scrollTo(table->currentIndex());
        const auto at = table->visualRect(table->currentIndex()).center();
        if (table->indexAt(at) != table->currentIndex()) return enabled;
        QTimer::singleShot(0, &window, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) return;
            const QPointer<QMenu> popup(menu);
            for (auto *action : menu->actions()) {
                if (!action->text().startsWith("Remove obsolete binding")) continue;
                enabled = action->isEnabled();
                if (reason) *reason = action->toolTip();
                if (enabled == 1 && answer != QMessageBox::NoButton) {
                    QTimer::singleShot(0, &window, [answer] {
                        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                            if (auto *button = dialog->button(answer)) button->click();
                    });
                    action->trigger();
                }
                break;
            }
            if (popup) popup->close();
        });
        table->customContextMenuRequested(at);
        return enabled;
    };
    const auto activeRevision = [&] { return registry->selection().revision; };
    QTRY_COMPARE(table->model()->rowCount(), 2);
    QVERIFY(!registry->registeredPaths().contains(outside));
    QVERIFY(choose(alpha));
    QTRY_COMPARE(head->text(), pinned);
    QTRY_VERIFY(activate->isEnabled());
    QVERIFY(!lastObserved->text().isEmpty() && lastObserved->text() != "Not observed");
    QCOMPARE(scope->text(), "Within current discovery root");
    const auto allObserved = [&] {
        const auto bindings = registry->registeredRepositories();
        return std::all_of(bindings.cbegin(), bindings.cend(), [](const auto &binding) { return !binding.revision.isEmpty(); });
    };
    QTRY_VERIFY(allObserved());
    QVERIFY(registry->selection().path.isEmpty());
    QString removalReason;
    QCOMPARE(removeEnabled(QMessageBox::NoButton, &removalReason), 0);
    QVERIFY(removalReason.contains("inside the discovery root"));
    QVERIFY(choose(beta));
    const auto observedBeta = head->text();
    git(beta, {"commit", "--allow-empty", "--quiet", "--no-verify", "-m", "Advance tracked HEAD"});
    const auto newBeta = git(beta, {"rev-parse", "HEAD"});
    QVERIFY(newBeta.size() == 40 && newBeta != observedBeta);
    QCOMPARE(head->text(), observedBeta);
    activate->click();
    QTRY_COMPARE(activeRevision(), newBeta);
    QCOMPARE(head->text(), newBeta);
    QVERIFY(choose(alpha));
    activate->click();
    QTRY_COMPARE(activeRevision(), pinned);
    QVERIFY(choose(beta));
    QCOMPARE(registry->selection().path, alpha);
    QVERIFY(!registry->findChild<QPushButton *>("repositoryAdd"));
    QVERIFY(!registry->findChild<QPlainTextEdit *>("repositoryDetails"));

    QVERIFY(choose(alpha));
    QCOMPARE(table->model()->index(table->currentIndex().row(), 3).data().toString(), pinned.left(10));
    auto *viewport = table->viewport();
    auto *header = table->horizontalHeader();
    auto *scroll = dashboardVerticalScrollBar(table);
    QVERIFY(scroll != table->verticalScrollBar());
    const auto width = viewport->width();
    const auto defaultRowHeight = table->verticalHeader()->defaultSectionSize();
    table->verticalHeader()->setDefaultSectionSize(viewport->height() * 3 / 4);
    const auto horizontalPolicy = table->horizontalScrollBarPolicy();
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    QTRY_VERIFY(scroll->isVisible() && table->horizontalScrollBar()->isVisible());
    QTRY_COMPARE(viewport->width(), width);
    QCOMPARE(header->geometry().right(), table->contentsRect().right());
    const auto barBelowHeader = [&] {
        return scroll->mapTo(table, QPoint(0, 0)).y() >= viewport->geometry().top();
    };
    QTRY_VERIFY(barBelowHeader());
    QTRY_VERIFY(!QApplication::activePopupWidget());
    window.activateWindow();
    QTRY_VERIFY(window.isActiveWindow());
    registry->findChild<QLineEdit *>("repositorySearch")->setFocus();
    table->setFocus();
    QCOMPARE(viewport->width(), width);
    QVERIFY(barBelowHeader());
    const auto slider = [](QScrollBar *bar) {
        QStyleOptionSlider option;
        option.initFrom(bar);
        option.orientation = Qt::Vertical;
        option.minimum = bar->minimum();
        option.maximum = bar->maximum();
        option.pageStep = bar->pageStep();
        option.sliderPosition = bar->sliderPosition();
        option.sliderValue = bar->value();
        return option;
    };
    const auto assertStyled = [&slider](QScrollBar *bar) {
        const auto option = slider(bar);
        QCOMPARE(bar->width(), 13);
        QCOMPARE(bar->style()->subControlRect(QStyle::CC_ScrollBar, &option,
                     QStyle::SC_ScrollBarSubLine, bar).height(), 0);
        QCOMPARE(bar->style()->subControlRect(QStyle::CC_ScrollBar, &option,
                     QStyle::SC_ScrollBarAddLine, bar).height(), 0);
    };
    assertStyled(scroll);
    QListWidget list(&window);
    for (int i = 0; i < 20; ++i) list.addItem(QString::number(i));
    list.resize(180, 110);
    list.show();
    QTRY_VERIFY(list.verticalScrollBar()->isVisible());
    assertStyled(list.verticalScrollBar());
    list.hide();

    const auto dragTo = [&](int y) {
        const auto option = slider(scroll);
        const auto thumb = scroll->style()->subControlRect(QStyle::CC_ScrollBar, &option,
                                                           QStyle::SC_ScrollBarSlider, scroll);
        QVERIFY(!thumb.isEmpty());
        QTest::mousePress(scroll, Qt::LeftButton, Qt::NoModifier, thumb.center());
        const QPoint target(thumb.center().x(), y);
        QMouseEvent move(QEvent::MouseMove, target, scroll->mapToGlobal(target),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(scroll, &move);
        QTest::mouseRelease(scroll, Qt::LeftButton, Qt::NoModifier, target);
    };
    dragTo(scroll->height() - 1);
    QCOMPARE(scroll->value(), scroll->maximum());
    QCOMPARE(table->verticalScrollBar()->value(), scroll->maximum());
    dragTo(0);
    QCOMPARE(scroll->value(), scroll->minimum());
    QCOMPARE(table->verticalScrollBar()->value(), scroll->minimum());
    QCOMPARE(table->rowAt(0), 0);
    const QRect first = table->visualRect(table->model()->index(0, 0));
    QCOMPARE(first.top(), 0);
    QVERIFY(viewport->rect().contains(first));
    const auto hoverEvidence = qEnvironmentVariable("CIRNET_DESKTOP_REGISTRY_EVIDENCE");
    if (!hoverEvidence.isEmpty())
        QVERIFY(window.grab().save(QDir(hoverEvidence).filePath("repository-scrollbar-at-top.png")));

    table->verticalHeader()->setDefaultSectionSize(defaultRowHeight);
    table->setHorizontalScrollBarPolicy(horizontalPolicy);
    QCoreApplication::processEvents();
    const int hoverRow = table->currentIndex().row() == 0 ? 1 : 0;
    const auto rowCell = [&](int column) { return table->visualRect(table->model()->index(hoverRow, column)); };
    const auto sample = [&](const QImage &image, int column) {
        const auto rect = rowCell(column);
        const auto point = QPointF(rect.right() - 9, rect.top() + 3) * image.devicePixelRatio();
        return image.pixelColor(point.toPoint()).rgba();
    };
    const auto target = rowCell(0).center();
    QEvent leaveViewport(QEvent::Leave);
    QCoreApplication::sendEvent(viewport, &leaveViewport);
    const auto beforeHover = viewport->grab().toImage();
    QMouseEvent hover(QEvent::MouseMove, target, viewport->mapToGlobal(target), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(viewport, &hover);
    const auto afterHover = viewport->grab().toImage();
    const auto hoverColor = sample(afterHover, 0);
    QVERIFY(hoverColor != sample(beforeHover, 0));
    const int branchColumn = 2;
    QVERIFY(viewport->rect().contains(rowCell(branchColumn).center()));
    QCOMPARE(sample(afterHover, branchColumn), hoverColor);
    const int statusColumn = 4;
    QVERIFY(viewport->rect().contains(rowCell(statusColumn).center()));
    QCOMPARE(sample(afterHover, statusColumn), hoverColor);
    if (!hoverEvidence.isEmpty())
        QVERIFY(window.grab().save(QDir(hoverEvidence).filePath("repository-row-hover.png")));
    QCoreApplication::sendEvent(viewport, &leaveViewport);
    QCOMPARE(sample(viewport->grab().toImage(), branchColumn), sample(beforeHover, branchColumn));
    const auto evidence = qEnvironmentVariable("CIRNET_DESKTOP_REGISTRY_EVIDENCE");
    if (!evidence.isEmpty()) QVERIFY(window.grab().save(QDir(evidence).filePath("repository-registry-light.png")));
    git(alpha, {"commit", "--allow-empty", "--quiet", "--no-verify", "-m", "Advance HEAD"});
    const auto newHead = git(alpha, {"rev-parse", "HEAD"});
    QVERIFY(newHead.size() == 40 && newHead != pinned);
    QVERIFY(save(alpha + "/local-change.txt", "changed"));
    const auto gamma = discovery + "/gamma";
    QVERIFY(create(gamma, "gamma").size() == 40);
    refresh->click();
    QTRY_COMPARE(table->model()->rowCount(), 3);
    QTRY_COMPARE(head->text(), newHead);
    QCOMPARE(activeRevision(), pinned);
    QCOMPARE(registry->selection().profile, profile);
    auto *filter = registry->findChild<QComboBox *>("repositoryStatusFilter");
    filter->setCurrentIndex(filter->findData("modified"));
    QTRY_COMPARE(table->model()->rowCount(), 1);
    filter->setCurrentIndex(0);
    QTRY_COMPARE(table->model()->rowCount(), 3);

    for (const auto &[page, object] : QList<QPair<int, QString>>{{6, "testingWorkspace"}, {7, "benchmarkWorkspace"}}) {
        nav->setCurrentRow(page);
        auto *workspace = window.findChild<QWidget *>(object);
        QVERIFY(workspace && workspace->isVisible());
        QCOMPARE(QDir::fromNativeSeparators(workspace->findChild<QLineEdit *>("verificationRepository")->text()), alpha);
        QCOMPARE(workspace->findChild<QLineEdit *>("verificationRevision")->text(), pinned);
        QCOMPARE(QDir::fromNativeSeparators(workspace->findChild<QLineEdit *>("verificationProductProfile")->text()), profile);
    }
    nav->setCurrentRow(8);
    auto *reports = window.findChild<QWidget *>("reportLibrary");
    QVERIFY(reports);
    QVERIFY(reports->findChild<QComboBox *>("activityRepositoryFilter")->findData(alpha) >= 0);
    nav->setCurrentRow(12);
    auto *tools = window.findChild<ToolsWorkspace *>();
    QVERIFY(tools && tools->isVisible());
    QVERIFY(!tools->findChild<QLabel *>("profileRepositoryBinding"));
    QVERIFY(!tools->findChild<QPushButton *>("toolsRepository"));
    QCOMPARE(registry->selection().revision, pinned);
    nav->setCurrentRow(0);
    auto *overviewRepository = window.findChild<QComboBox *>("overviewRepository");
    auto *coverage = window.findChild<QToolButton *>("overviewCoverage");
    auto *sourceDetails = window.findChild<QLabel *>("overviewSourceDetails");
    QTRY_VERIFY(overviewRepository->findData(gamma) >= 0);
    nav->setCurrentRow(1);
    QVERIFY(choose(alpha));

    const auto newRoot = base.filePath("new-root");
    QVERIFY(QDir().mkpath(newRoot));
    for (int i = 0; i < 257; ++i) QVERIFY(QDir().mkdir(newRoot + "/folder-" + QString::number(i)));
    QVERIFY(setDiscoveryRoot(newRoot));
    refresh->click();
    QTRY_COMPARE(registry->discoveryObservation().state, RepositoryDiscovery::State::Incomplete);
    QTRY_VERIFY(allObserved());
    QTRY_COMPARE(scope->text(), "Registered outside current discovery root");
    QCOMPARE(removeEnabled(QMessageBox::NoButton, &removalReason), 0);
    QVERIFY(removalReason.contains("Choose another repository"));
    QVERIFY(choose(beta));
    QTRY_COMPARE(removeEnabled(), 1);
    QCOMPARE(registry->selection().profile, profile);
    if (!evidence.isEmpty()) QVERIFY(window.grab().save(QDir(evidence).filePath("repository-registry-outside-root.png")));
    nav->setCurrentRow(0);
    QTRY_VERIFY(sourceDetails->text().contains("Discovery reached its folder limit."));
    QCOMPARE(coverage->text(), "Partial coverage");
    QVERIFY(overviewRepository->itemText(overviewRepository->findData(beta)).contains("Outside root"));
    coverage->setChecked(true);
    const auto qualityFits = [&window] {
        const auto rows = window.findChildren<QWidget *>("overviewQualityRow");
        if (rows.size() != 2) return false;
        for (const auto *row : rows) {
            const auto *reportsLink = row->parentWidget()->findChild<QPushButton *>("textAction", Qt::FindDirectChildrenOnly);
            if (!reportsLink || row->geometry().bottom() >= reportsLink->geometry().top()) return false;
            for (const auto *badge : row->findChildren<QLabel *>("overviewStatusBadge"))
                if (!row->rect().contains(badge->geometry())) return false;
        }
        return true;
    };
    QTRY_VERIFY(qualityFits());
    if (!evidence.isEmpty()) QVERIFY(window.grab().save(QDir(evidence).filePath("repository-registry-partial-coverage.png")));
    overviewRepository->setCurrentIndex(overviewRepository->findData(beta));
    QTRY_VERIFY(!sourceDetails->text().contains("Repository discovery"));
    overviewRepository->setCurrentIndex(0);

    QVERIFY(setDiscoveryRoot(base.filePath("missing-root")));
    refresh->click();
    QTRY_COMPARE(registry->discoveryObservation().state, RepositoryDiscovery::State::Unavailable);
    QTRY_VERIFY(sourceDetails->text().contains("The repository discovery root is unavailable."));
    QCOMPARE(coverage->text(), "Partial coverage");
    QVERIFY(registry->registeredPaths().contains(alpha));
    QCOMPARE(registry->selection().revision, pinned);

    nav->setCurrentRow(1);
    const auto parkedGamma = base.filePath("parked-gamma");
    QVERIFY(QDir().rename(gamma, parkedGamma));
    QVERIFY(choose(gamma));
    QTRY_COMPARE(removeEnabled(), 1);
    const auto savedBeforeCancel = preferences.value("workspace/repositories");
    preferences.sync();
    QCOMPARE(preferences.status(), QSettings::NoError);
    const auto savedSettings = base.filePath("settings-backup");
    QVERIFY(QDir().rename(settingsDir, savedSettings));
    QVERIFY(save(settingsDir, "A file prevents the settings directory from being created"));
    const auto restoreSettings = qScopeGuard([&] {
        if (QFileInfo(settingsDir).isFile()) {
            QFile::remove(settingsDir);
            QDir().rename(savedSettings, settingsDir);
        }
    });
    QSignalSpy persistenceFailures(registry, &RepositoryWorkspace::persistenceFailed);
    QSignalSpy bindingChanges(registry, &RepositoryWorkspace::repositoriesChanged);
    QCOMPARE(removeEnabled(QMessageBox::Yes), 1);
    QCOMPARE(persistenceFailures.size(), 1);
    QCOMPARE(status->property("statusState").toString(), "error");
    QVERIFY(registry->registeredPaths().contains(gamma));
    QCOMPARE(bindingChanges.size(), 0);
    QCOMPARE(registry->setProfile(alpha, {}), RepositoryWorkspace::ProfileUpdate::SaveFailed);
    QCOMPARE(registry->selection().profile, profile);
    QCOMPARE(bindingChanges.size(), 0);
    QSignalSpy activationChanges(registry, &RepositoryWorkspace::selectionChanged);
    std::optional<QString> activationError;
    registry->focusRepository(beta, {}, [&](const QString &error) { activationError = error; });
    QTRY_VERIFY(activationError.has_value());
    QVERIFY(activationError->contains("Could not save"));
    QCOMPARE(registry->selection().path, alpha);
    QCOMPARE(activationChanges.size(), 0);
    QVERIFY(QFile::remove(settingsDir));
    QVERIFY(QDir().rename(savedSettings, settingsDir));
    preferences.sync();
    QCOMPARE(preferences.value("workspace/repositories"), savedBeforeCancel);

    QCOMPARE(removeEnabled(QMessageBox::No), 1);
    QCOMPARE(preferences.value("workspace/repositories"), savedBeforeCancel);
    QCOMPARE(removeEnabled(QMessageBox::Yes), 1);
    QVERIFY(!registry->registeredPaths().contains(gamma));
    const auto savedAfterRemoval = QJsonDocument::fromJson(preferences.value("workspace/repositories").toByteArray()).array();
    QCOMPARE(savedAfterRemoval.size(), 2);
    QVERIFY(QFile::exists(parkedGamma + "/package.json"));
    QVERIFY(QFile::exists(profile));
    QCOMPARE(registry->selection().path, alpha);
    QVERIFY(QDir().rename(parkedGamma, gamma));
    QVERIFY(setDiscoveryRoot(discovery));
    nav->setCurrentRow(1);
    QVERIFY(choose(alpha));
    refresh->click();
    QTRY_COMPARE(registry->discoveryObservation().state, RepositoryDiscovery::State::Ready);
    QTRY_COMPARE(scope->text(), "Within current discovery root");
    QTRY_COMPARE(head->text(), newHead);
    QTRY_VERIFY(status->isHidden());

    const auto parked = base.filePath("parked-alpha");
    QVERIFY(QDir().rename(alpha, parked));
    refresh->click();
    QTRY_VERIFY(activeRevision().isEmpty());
    QVERIFY(!activate->isEnabled());
    QVERIFY(registry->registeredPaths().contains(alpha));
    QVERIFY(create(alpha, "replacement").size() == 40);
    refresh->click();
    QTRY_VERIFY(reason->text().contains("different repository identity"));
    QVERIFY(activeRevision().isEmpty());
    QVERIFY(QDir().rename(alpha, base.filePath("parked-replacement")));
    QVERIFY(QDir().rename(parked, alpha));
    refresh->click();
    QTRY_COMPARE(activeRevision(), pinned);

    auto *edit = registry->findChild<QPushButton *>("repositoryEdit");
    const auto updatedProfile = base.filePath("alpha-profile-new.json");
    const auto wrongProfile = base.filePath("beta-profile.json");
    const auto makeProfile = [&](const QString &path, const QString &repository) {
        return save(path, QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"repository", repository}, {"revision", newHead},
            {"checks", QJsonArray{QJsonObject{{"id", "fixture"}}}}}).toJson());
    };
    QVERIFY(makeProfile(updatedProfile, alpha) && makeProfile(wrongProfile, beta));
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = window.findChild<QDialog *>("repositoryBindingDialog");
        QVERIFY(dialog);
        const auto close = qScopeGuard([dialog] { dialog->reject(); });
        auto *revision = dialog->findChild<QLineEdit *>("repositoryPinnedRevision");
        auto *profileField = dialog->findChild<QLineEdit *>("repositoryBindingProfile");
        auto *mode = dialog->findChild<QComboBox *>("repositoryRevisionMode");
        auto *saveCommit = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save);
        const auto *message = dialog->findChild<QLabel *>("repositoryBindingError");
        const auto before = preferences.value("workspace/repositories");
        mode->setCurrentIndex(0);
        QVERIFY(revision->isHidden() || !revision->isVisible());
        saveCommit->click();
        QTRY_VERIFY(message->text().contains("different revision"));
        QCOMPARE(preferences.value("workspace/repositories"), before);
        mode->setCurrentIndex(1);
        QVERIFY(revision->isVisible());
        QCOMPARE(revision->text(), pinned);
        revision->setText(QString(40, 'f'));
        saveCommit->click();
        QTRY_VERIFY(saveCommit->isEnabled());
        QVERIFY(message->text().contains("commit is unavailable"));
        QCOMPARE(activeRevision(), pinned);
        auto *dropdown = dialog->findChild<QToolButton *>("repositoryPinnedRevisionDropdown");
        dropdown->click();
        auto *list = dialog->findChild<QListView *>("revisionCommitList");
        QTRY_VERIFY(list->model()->rowCount() >= 2);
        auto *search = dialog->findChild<QLineEdit *>("revisionSearch");
        search->setText(newHead.toUpper());
        QTRY_COMPARE(list->model()->rowCount(), 1);
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_COMPARE(revision->text(), newHead);
        saveCommit->click();
        QTRY_VERIFY(message->text().contains("different revision"));
        QCOMPARE(activeRevision(), pinned);
        QCOMPARE(registry->selection().profile, profile);
        QCOMPARE(preferences.value("workspace/repositories"), before);
        if (!evidence.isEmpty()) QVERIFY(dialog->grab().save(QDir(evidence).filePath("repository-binding-profile-mismatch.png")));
        profileField->setText(wrongProfile);
        saveCommit->click();
        QTRY_VERIFY(message->text().contains("different checkout"));
        QCOMPARE(preferences.value("workspace/repositories"), before);
        profileField->setText(updatedProfile);
        saveCommit->click();
        QTRY_VERIFY(!dialog->isVisible());
    });
    edit->click();
    QTRY_COMPARE(activeRevision(), newHead);
    auto saved = QJsonDocument::fromJson(preferences.value("workspace/repositories").toByteArray()).array();
    QCOMPARE(saved.size(), 3);
    QCOMPARE(saved.first().toObject().value("revision").toString(), newHead);
    QCOMPARE(saved.first().toObject().value("profile").toString(), updatedProfile);
    auto obsolete = saved.first().toObject();
    obsolete.insert("revision", QString(40, 'f'));
    saved.replace(0, obsolete);
    for (int i = 1; i < saved.size(); ++i) {
        auto binding = saved.at(i).toObject();
        if (binding.value("path").toString() != beta) continue;
        binding.insert("revision", newBeta);
        binding.insert("profile", updatedProfile);
        saved.replace(i, binding);
    }
    QVERIFY(QFile::remove(alpha + "/local-change.txt"));
    preferences.setValue("workspace/repositories", QJsonDocument(saved).toJson());
    preferences.setValue("appearance/mode", "dark");
    preferences.setValue("vietnamese", true);
    Dashboard restarted(connection, preferences);
    restarted.resize(920, 850);
    restarted.show();
    restarted.findChild<QListWidget *>("navigation")->setCurrentRow(1);
    auto *reloaded = restarted.findChild<RepositoryWorkspace *>();
    QTRY_COMPARE(reloaded->registeredPaths().size(), 3);
    QCOMPARE(reloaded->selection().path, alpha);
    QVERIFY(reloaded->selection().revision.isEmpty());
    QVERIFY(reloaded->selection().profile.isEmpty());
    QTRY_VERIFY(reloaded->findChild<QLabel *>("repositoryIssue")->text().contains(QString::fromUtf8("Commit đã ghim")));
    QCOMPARE(QDir::fromNativeSeparators(reloaded->findChild<QLabel *>("repositoryProductProfile")->text()), updatedProfile);
    auto *reloadedTable = reloaded->findChild<QTableView *>("repositoryTable");
    auto *attention = reloaded->findChild<QComboBox *>("repositoryStatusFilter");
    attention->setCurrentIndex(attention->findData("verification-attention"));
    QTRY_COMPARE(reloadedTable->model()->rowCount(), 2);
    auto *model = reloadedTable->model();
    for (int i = 0; i < model->rowCount(); ++i) {
        QCOMPARE(model->index(i, 4).data(Qt::UserRole).toString(), "clean");
        QCOMPARE(model->index(i, 8).data(Qt::UserRole).toString(), "verification-attention");
    }
    const auto betaStatus = model->index(1, 8);
    QVERIFY(betaStatus.data(Qt::ToolTipRole).toString().contains(QString::fromUtf8("thuộc checkout khác")));
    restarted.findChild<QListWidget *>("navigation")->setCurrentRow(6);
    auto *testing = restarted.findChild<QWidget *>("testingWorkspace");
    QTRY_VERIFY(!testing->findChild<QPushButton *>("verificationDiscover")->isEnabled());
    restarted.findChild<QListWidget *>("navigation")->setCurrentRow(1);
    QCOMPARE(reloaded->findChild<QSplitter *>("repositorySplitter")->orientation(), Qt::Vertical);
    if (!evidence.isEmpty()) QVERIFY(restarted.grab().save(QDir(evidence).filePath("repository-registry-dark-vi.png")));
}

void DashboardTest::shellAndMonitoring()
{
    QVERIFY(QDir(connection_.repository).mkpath("scripts"));
    for (const auto &path : {"scripts/development-plan.ps1", "scripts/run-verification.ps1", "large-catalog"}) {
        QFile marker(QDir(connection_.repository).filePath(path));
        QVERIFY(marker.open(QIODevice::WriteOnly));
    }
    QSettings preferences(root_.filePath("workspace-shell.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    const auto openAction = [](const QString &title, const QString &sub = {}) {
        QTimer::singleShot(0, qApp, [title, sub] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) return;
            for (auto *action : menu->actions()) {
                if (!action->text().contains(title)) continue;
                if (sub.isEmpty()) {
                    action->trigger();
                } else if (action->menu()) {
                    for (auto *child : action->menu()->actions()) {
                        if (child->text() != sub) continue;
                        child->trigger();
                        break;
                    }
                }
                break;
            }
            menu->close();
        });
    };
    {
        Dashboard window(connection_, preferences);
        window.resize(1200, 760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *nav = window.findChild<QListWidget *>("navigation");
        nav->setCurrentRow(8);
        auto *evidenceTabs = window.findChild<QTabWidget *>("reportTabs");
        QVERIFY(evidenceTabs);
        evidenceTabs->setCurrentIndex(2);
        auto *activity = window.findChild<QWidget *>("monitoringActivity");
        QVERIFY(activity);
        auto *status = activity->findChild<QLabel *>("activitySummary");
        QTRY_VERIFY_WITH_TIMEOUT(status && status->text().contains("1"), 10000);
        auto *scope = activity->findChild<QComboBox *>("activityRepositoryFilter");
        auto *search = activity->findChild<QLineEdit *>("activitySearch");
        auto *tableOnHome = activity->findChild<QTableView *>("activityRuns");
        QVERIFY(scope && search && tableOnHome && !tableOnHome->isColumnHidden(2));
        QVERIFY(!activity->findChild<QLabel *>("activityPlans"));
        QTRY_COMPARE(tableOnHome->model()->rowCount(), 1);
        QCOMPARE(tableOnHome->model()->index(0, 2).data().toString(), "Running · 1/2");
        const auto evidence = qEnvironmentVariable("CIRNET_DESKTOP_CORRECTIVE_EVIDENCE");
        if (!evidence.isEmpty())
            QVERIFY(window.grab().save(QDir(evidence).filePath("dashboard-monitoring-fixture.png")));
        scope->setCurrentIndex(scope->findData("*"));
        search->setText("software-workload");
        QTRY_COMPARE(tableOnHome->model()->rowCount(), 0);
        search->setText("live-test");
        QTRY_COMPARE(tableOnHome->model()->rowCount(), 1);
        tableOnHome->selectRow(0);
        tableOnHome->setFocus();
        QTest::keyClick(tableOnHome, Qt::Key_Return);
        auto *reports = window.findChild<QWidget *>("reportLibrary");
        QTRY_VERIFY(reports && reports->isVisible());
        auto *reportScope = reports->findChild<QComboBox *>("activityRepositoryFilter");
        QCOMPARE(reportScope->currentData().toString(), connection_.repository);
        auto *back = reports->findChild<QPushButton *>("activityReturnToDashboard");
        QVERIFY(back && back->isVisible());
        back->click();
        QVERIFY(activity->isVisible());
        QCOMPARE(scope->currentData().toString(), "*");
        QCOMPARE(search->text(), "live-test");

        QFile finished(QDir(connection_.repository).filePath("finish-live-test"));
        QVERIFY(finished.open(QIODevice::WriteOnly));
        finished.close();
        activity->findChild<QPushButton *>("activityRefresh")->click();
        QTRY_COMPARE(tableOnHome->model()->rowCount(), 0);
        auto *notices = window.findChild<QPushButton *>("workspaceNotifications");
        QTRY_VERIFY(notices->text().startsWith("1"));
        openAction("live-test");
        notices->click();
        QVERIFY(reports->isVisible());
        auto *runs = reports->findChild<QTableView *>("activityRuns");
        auto *detail = reports->findChild<QPlainTextEdit *>("activityDetail");
        QTRY_VERIFY(runs->currentIndex().isValid());
        QTRY_VERIFY(detail->toPlainText().contains(QString(32, 'd')) && detail->toPlainText().contains("PASS"));

        window.activateWindow();
        window.findChild<QPushButton *>("workspaceSearch")->click();
        auto *query = window.findChild<QLineEdit *>("workspaceSearchInput");
        QVERIFY(query->isVisible());
        if (QGuiApplication::platformName() != "offscreen") QTRY_VERIFY(query->hasFocus());
        QTest::keyClicks(query, "NV-002");
        auto *matches = window.findChild<QListWidget *>("workspaceSearchResults");
        QTRY_COMPARE_WITH_TIMEOUT(matches->count(), 1, 10000);
        if (!evidence.isEmpty())
            QVERIFY(window.grab().save(QDir(evidence).filePath("global-search-fixture.png")));
        QTest::keyClick(query, Qt::Key_Return);
        QTRY_VERIFY(!query->isVisible());
        auto *table = window.findChild<QTableView *>("records");
        QTRY_COMPARE_WITH_TIMEOUT(table->model()->rowCount(), 4002, 10000);
        QCOMPARE(table->currentIndex().siblingAtColumn(2).data().toString(), QString("NV-002"));
        QTRY_VERIFY(window.findChild<QTextBrowser *>("detail")->toPlainText().contains("Requirements from test snapshot"));
        auto *columns = window.findChild<QPushButton *>("taskTableColumns");
        QVERIFY(table->isColumnHidden(3));
        openAction("Revision");
        columns->click();
        QVERIFY(!table->isColumnHidden(3));
        openAction("Revision");
        columns->click();
        QVERIFY(table->isColumnHidden(3));
        table->sortByColumn(0, Qt::DescendingOrder);
        auto *filter = window.findChild<QLineEdit *>("filter");
        filter->setText("Additional task 399");
        QTRY_COMPARE(table->model()->rowCount(), 11);
        window.resize(780, 560);
        QTRY_VERIFY(columns->isVisible() && columns->geometry().right() < columns->parentWidget()->width());
        window.close();
    }

    Dashboard reopened(connection_, preferences);
    reopened.show();
    reopened.findChild<QListWidget *>("navigation")->setCurrentRow(8);
    reopened.findChild<QTabWidget *>("reportTabs")->setCurrentIndex(2);
    QVERIFY(reopened.findChild<QWidget *>("monitoringActivity")->isVisible());
    reopened.findChild<QListWidget *>("navigation")->setCurrentRow(3);
    auto *table = reopened.findChild<QTableView *>("records");
    QTRY_COMPARE(table->model()->rowCount(), 11);
    QVERIFY(table->isColumnHidden(3));
}

void DashboardTest::nativeOperationalProduct()
{
    const auto setup = qEnvironmentVariable("CIRNET_OPERATIONAL_DEMO");
    if (setup.isEmpty())
        QSKIP("No reviewed product profiles selected.");
    QVERIFY(QGuiApplication::platformName() == "windows");
    QFile input(setup);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto config = QJsonDocument::fromJson(input.readAll()).object();
    const auto folder = qEnvironmentVariable("CIRNET_DASHBOARD_NATIVE_OUTPUT");
    const bool publishFixture = config.value("publishFixture").toBool();
    const DashboardConnection actual{
        qEnvironmentVariable("CIRNET_DASHBOARD_REPOSITORY"), qEnvironmentVariable("CIRNET_DASHBOARD_REVISION"),
        qEnvironmentVariable("CIRNET_DASHBOARD_ENGINE"), qEnvironmentVariable("CIRNET_DASHBOARD_SHELL"),
        {}, false, false, publishFixture, QDir(folder).filePath("dashboard-product-runs")
    };
    QTemporaryDir settingsScope(QDir(folder).filePath("operational-settings-XXXXXX"));
    QVERIFY(settingsScope.isValid());
    QSettings preferences(settingsScope.filePath("workspace.ini"), QSettings::IniFormat);
    preferences.setValue("autoRefresh", false);
    preferences.setValue("vietnamese", true);
    preferences.setValue("light", false);
    preferences.remove("verificationProductProfile");
    const auto registryTargets = config.value("registryTargets").toArray();
    QJsonArray legacyBindings;
    for (const auto &entry : registryTargets) {
        auto binding = entry.toObject();
        binding.insert("path", binding.take("repository"));
        legacyBindings.append(binding);
    }
    if (!legacyBindings.isEmpty())
        preferences.setValue("workspace/repositories", QJsonDocument(legacyBindings).toJson());
    Dashboard window(actual, preferences);
    window.setAttribute(Qt::WA_ShowWithoutActivating);
    window.resize(1200, 850);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto chooseYes = [] {
        QTimer::singleShot(0, [] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                if (auto *yes = box->button(QMessageBox::Yes))
                    yes->click();
        });
    };
    auto *nav = window.findChild<QListWidget *>("navigation");
    if (!registryTargets.isEmpty()) {
        nav->setCurrentRow(1);
        auto *registry = window.findChild<RepositoryWorkspace *>("repositoryWorkspace");
        QVERIFY(registry && registry->isVisible());
        for (const auto &entry : registryTargets) {
            const auto target = entry.toObject();
            const auto expected = target.value("revision").toString();
            std::optional<QString> activationError;
            registry->focusRepository(target.value("repository").toString(), expected,
                                      [&](const QString &error) { activationError = error; });
            QTRY_VERIFY_WITH_TIMEOUT(activationError.has_value(), 25000);
            QVERIFY2(activationError->isEmpty(), qPrintable(*activationError));
            QTRY_COMPARE_WITH_TIMEOUT(registry->selection().revision, expected, 25000);
        }
        QVERIFY(window.grab().save(QDir(folder).filePath("workspace-repositories.png")));
        nav->setCurrentRow(12);
        auto *tools = window.findChild<ToolsWorkspace *>("toolsWorkspace");
        QVERIFY(tools && tools->isVisible());
        QVERIFY(tools->findChild<QTableView *>("toolTable")->model()->rowCount() > 6);
        QVERIFY(window.grab().save(QDir(folder).filePath("workspace-tools.png")));
        if (config.value("profileExercise").toBool()) {
            QFile reviewed(registry->selection().profile);
            QVERIFY(reviewed.open(QIODevice::ReadOnly));
            const auto checks = QJsonDocument::fromJson(reviewed.readAll()).object().value("checks").toArray();
            QVERIFY(!checks.isEmpty());
            const auto check = checks.first().toObject();
            tools->showProfiles();
            auto *editor = window.findChild<QWidget *>("testingProfileEditor");
            QVERIFY(editor->isVisible());
            editor->findChild<QComboBox *>("profileCheckList")->setCurrentIndex(0);
            auto *adapter = editor->findChild<QComboBox *>("productProfileAdapter");
            const auto adapterId = adapter->findData(check.value("adapter").toString());
            QVERIFY(adapterId >= 0);
            adapter->setCurrentIndex(adapterId);
            auto *selector = editor->findChild<QComboBox *>("productProfileSelector");
            selector->setEditText(check.value("selector").toString());
            auto *program = editor->findChild<QLineEdit *>("productProfileExecutable");
            program->setText(QDir(folder).filePath("missing-tool.exe"));
            editor->findChild<QLineEdit *>("productProfileOwnerGuide")->setText(check.value("ownerGuide").toString());
            editor->findChild<QLineEdit *>("productProfileDependencyRoot")->setText(check.value("dependencyRoot").toString());
            auto *store = editor->findChild<QPushButton *>("productProfileStoreCheck");
            auto *profileStatus = editor->findChild<QLabel *>("productProfileStatus");
            store->click();
            QVERIFY(profileStatus->text().contains(QString::fromUtf8("tệp thực thi hiện có")));
            program->setText(check.value("executable").toString());
            editor->findChild<QLineEdit *>("productProfileCheckId")->setText("desktop-reviewed-check");
            store->click();
            auto *validate = editor->findChild<QPushButton *>("productProfileValidate");
            auto *save = editor->findChild<QPushButton *>("productProfileSave");
            QVERIFY(validate->isEnabled());
            validate->click();
            QTRY_VERIFY_WITH_TIMEOUT(validate->isEnabled(), 185000);
            QVERIFY2(save->isEnabled(), qPrintable(profileStatus->text()));
            auto *preview = editor->findChild<QPushButton *>("productProfilePreview");
            QVERIFY(preview->isEnabled());
            preview->click();
            QTRY_VERIFY_WITH_TIMEOUT(preview->isEnabled(), 185000);
            QVERIFY(editor->findChild<QPlainTextEdit *>("productProfileResult")->toPlainText().contains("fingerprint"));
            QVERIFY(window.grab().save(QDir(folder).filePath("workspace-profile-editor.png")));
            chooseYes();
            save->click();
            QVERIFY(QFileInfo::exists(registry->selection().profile));
            QVERIFY(registry->selection().profile.contains("profile-"));
        }
        nav->setCurrentRow(6);
        auto *testing = window.findChild<QWidget *>("testingWorkspace");
        QVERIFY(testing && testing->isVisible());
        QCOMPARE(testing->findChild<QLineEdit *>("verificationRevision")->text(), registry->selection().revision);
        QCOMPARE(testing->findChild<QLineEdit *>("verificationProductProfile")->text(), registry->selection().profile);
        QCOMPARE(preferences.value("workspace/selectedRepository").toString(), registry->selection().path);
        Dashboard reopened(actual, preferences);
        auto *restored = reopened.findChild<RepositoryWorkspace *>("repositoryWorkspace");
        QVERIFY(restored);
        QTRY_COMPARE_WITH_TIMEOUT(restored->selection().revision, registry->selection().revision, 25000);
        QCOMPARE(restored->selection().profile, registry->selection().profile);
    }
    nav->setCurrentRow(2);
    auto *plan = window.findChild<QWidget *>("planningWorkspace");
    QVERIFY(plan);
    auto *sync = plan->findChild<QPushButton *>("planGit");
    QTRY_VERIFY_WITH_TIMEOUT(sync->isEnabled(), 35000);
    sync->click();
    auto *syncState = plan->findChild<QLabel *>("planningSyncStatus");
    const auto expectedState = config.value("syncState").toString();
    QTRY_VERIFY_WITH_TIMEOUT(!syncState->text().isEmpty(), 35000);
    if (!expectedState.isEmpty())
        QTRY_VERIFY_WITH_TIMEOUT(syncState->text().startsWith(expectedState), 35000);
    QVERIFY(plan->findChild<QPushButton *>("planningPreviewPush")->text().contains("master"));
    QVERIFY2(!syncState->text().endsWith(QChar(0x00b7)), qPrintable(syncState->text()));
    auto *records = plan->findChild<QListWidget *>("planningPendingRecords");
    auto *previewCommit = plan->findChild<QPushButton *>("planningPreviewCommit");
    auto *previewPush = plan->findChild<QPushButton *>("planningPreviewPush");
    if (publishFixture) {
        QCOMPARE(records->count(), 2);
        const auto draft = records->findItems("native-draft", Qt::MatchExactly);
        QCOMPARE(draft.size(), 1);
        draft.first()->setCheckState(Qt::Unchecked);
        auto *apply = plan->findChild<QPushButton *>("planningApplyPublication");
        auto *details = plan->findChild<QPlainTextEdit *>("planningPublicationPreview");
        QVERIFY(previewCommit->isEnabled());
        QVERIFY(!previewPush->isEnabled());
        previewCommit->click();
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 30000);
        QVERIFY(details->toPlainText().contains("refs/heads/master"));
        chooseYes();
        apply->click();
        QTRY_VERIFY_WITH_TIMEOUT(previewPush->isEnabled(), 30000);
        QCOMPARE(records->count(), 1);
        QCOMPARE(records->item(0)->text(), QString("native-draft"));
        previewPush->click();
        QTRY_VERIFY_WITH_TIMEOUT(apply->isEnabled(), 30000);
        QVERIFY(details->toPlainText().contains(QString::fromUtf8("Commit chính xác")) || details->toPlainText().contains("Exact commits"));
        chooseYes();
        apply->click();
        QTRY_VERIFY_WITH_TIMEOUT(previewCommit->isEnabled() && !previewPush->isEnabled(), 30000);
        QCOMPARE(records->item(0)->text(), QString("native-draft"));
    } else if (!expectedState.isEmpty()) {
        QVERIFY(plan->findChild<QLabel *>("planningSyncEmpty")->isVisible());
        QVERIFY(!records->isVisible());
        QVERIFY(!previewCommit->isEnabled());
    }
    QVERIFY(plan->findChild<QDialog *>("planGitDialog")->grab().save(QDir(folder).filePath("01-planning-sync-dark-vi.png")));
    plan->findChild<QPushButton *>("planGitClose")->click();
    nav->setCurrentRow(0);
    QVERIFY(!plan->isVisible());

    if (config.value("syncOnly").toBool())
        return;
    const auto nativeSamples = config.value("productRuns").toArray();
    QVERIFY(!nativeSamples.isEmpty());
    for (const auto &entry : nativeSamples) {
        const auto runSpec = entry.toObject();
        const bool benchmark = runSpec.value("benchmark").toBool();
        auto *navigation = window.findChild<QListWidget *>("navigation");
        navigation->setCurrentRow(benchmark ? 7 : 6);
        auto *dialog = window.findChild<QWidget *>(benchmark ? "benchmarkWorkspace" : "testingWorkspace");
        QVERIFY(dialog && dialog->isVisible());
        auto *profile = dialog->findChild<QLineEdit *>("verificationProductProfile");
        QTRY_VERIFY_WITH_TIMEOUT(profile->isEnabled(), 30000);
        profile->setText(runSpec.value("profile").toString());
        dialog->findChild<QLineEdit *>("verificationRepository")->setText(runSpec.value("repository").toString());
        dialog->findChild<QLineEdit *>("verificationRevision")->setText(runSpec.value("revision").toString());
        auto *discover = dialog->findChild<QPushButton *>("verificationDiscover");
        discover->click();
        auto *check = dialog->findChild<QComboBox *>("verificationCapability");
        const auto checkId = runSpec.value("checkId").toString();
        QTRY_VERIFY_WITH_TIMEOUT(discover->isEnabled(), 185000);
        const auto *status = dialog->findChild<QLabel *>("verificationStatus");
        const auto details = status->text() + QChar(10) + dialog->findChild<QPlainTextEdit *>("verificationOutput")->toPlainText();
        QVERIFY2(check->findData(checkId) >= 0, qPrintable(details));
        check->setCurrentIndex(check->findData(checkId));
        auto *run = dialog->findChild<QPushButton *>("verificationRun");
        QVERIFY(!run->isEnabled());
        dialog->findChild<QPushButton *>("verificationPreview")->click();
        QTRY_VERIFY_WITH_TIMEOUT(discover->isEnabled(), 185000);
        QVERIFY2(run->isEnabled(), qPrintable(status->text()));
        const auto existingRun = runSpec.value("existingRunId").toString();
        if (existingRun.isEmpty()) {
            chooseYes();
            run->click();
            QVERIFY(!discover->isEnabled());
            navigation->setCurrentRow(0);
            QVERIFY(!dialog->isVisible());
            navigation->setCurrentRow(benchmark ? 7 : 6);
            QCOMPARE(window.findChild<QWidget *>(benchmark ? "benchmarkWorkspace" : "testingWorkspace"), dialog);
            QVERIFY(dialog->isVisible());
            QTRY_VERIFY_WITH_TIMEOUT(discover->isEnabled(), 360000);
            QVERIFY2(status->text().startsWith("PASS"), qPrintable(status->text()));
        } else {
            // Inspect an already measured run without repeating the workload.
            dialog->findChild<QTabWidget *>()->setCurrentIndex(1);
            auto *history = dialog->findChild<QComboBox *>("verificationHistoryRun");
            dialog->findChild<QPushButton *>("verificationHistory")->click();
            QTRY_VERIFY_WITH_TIMEOUT(history->findData(existingRun) >= 0, 45000);
            history->setCurrentIndex(history->findData(existingRun));
            dialog->findChild<QPushButton *>("verificationInspect")->click();
            auto *report = dialog->findChild<QPlainTextEdit *>("verificationHistoryOutput");
            QTRY_VERIFY_WITH_TIMEOUT(report->toPlainText().contains(existingRun), 45000);
            QVERIFY2(status->text().startsWith("PASS"), qPrintable(status->text()));
            if (benchmark)
                QVERIFY(report->toPlainText().contains("\"medianMs\""));
        }
        const auto screenshot = runSpec.value("image").toString();
        if (!screenshot.isEmpty())
            QVERIFY(dialog->grab().save(QDir(folder).filePath(screenshot)));
        navigation->setCurrentRow(0);
        QVERIFY(!dialog->isVisible());
    }
}

QTEST_MAIN(DashboardTest)
#include "dashboard_test.moc"
