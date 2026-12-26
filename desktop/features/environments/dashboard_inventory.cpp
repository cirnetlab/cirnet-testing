#include "registry_controls.h"
namespace {

using DashboardTools::ToolDefinition;
using DashboardTools::ToolObservation;

QStringList directRustTools(const QString &program)
{
    QStringList paths;
    QString base = qEnvironmentVariable("RUSTUP_HOME");
    if (base.isEmpty())
        base = QDir::home().filePath(".rustup");
    QDir toolchains(QDir(base).filePath("toolchains"));
    for (const auto &name : toolchains.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
#if defined(Q_OS_WIN)
        if (!name.endsWith("-pc-windows-msvc"))
            continue;
#endif
        const auto executable = localExecutable(toolchains.filePath(name + "/bin/" + program + suffix));
        if (!executable.isEmpty())
            paths.append(executable);
    }
    return paths;
}

QString detectRegistryTool(const ToolDefinition &tool)
{
    const auto program = tool.program;
    if (program == "cargo" || program == "cargo-clippy" || program == "rustc") {
        const auto direct = directRustTools(program).value(0);
        if (!direct.isEmpty()) return direct;
    }
    return installed(program);
}

QString packageTool(const QString &id)
{
    if (id == "playwright")
        return "@playwright/test";
    return id == "vitest" || id == "eslint" ? id : QString{};
}

QStringList selectorSuggestions(const QString &root, const QString &adapter)
{
    if (root.isEmpty() || adapter.isEmpty())
        return {};
    const QDir directory(root);
    if (adapter == "interface-palette")
        return QFileInfo::exists(directory.filePath("scripts/benchmarks/benchmark-component-palette.mjs"))
            ? QStringList{"component-palette"} : QStringList{};
    if (adapter == "cargo-test" || adapter == "clippy") {
        QStringList names;
        if (QFileInfo::exists(directory.filePath("src/lib.rs")))
            names << "lib";
        const QFileInfoList tests = QDir(directory.filePath("tests")).entryInfoList({"*.rs"}, QDir::Files, QDir::Name);
        for (const auto &test : tests)
            names << test.completeBaseName();
        return names.mid(0, 64);
    }
    if (adapter == "npm-node") {
        const auto scripts = readObject(directory.filePath("package.json"), 256 * 1024).value("scripts").toObject();
        const QRegularExpression direct("\\Anode (?:--test )?[A-Za-z0-9_@./-]+(?: [A-Za-z0-9_@./-]+){0,15}\\z");
        QStringList names;
        for (auto item = scripts.constBegin(); item != scripts.constEnd() && names.size() < 64; ++item) {
            if (direct.match(item.value().toString()).hasMatch() && !scripts.contains("pre" + item.key())
                && !scripts.contains("post" + item.key()))
                names << item.key();
        }
        return names;
    }
    const auto package = packageTool(adapter);
    const auto manifest = readObject(directory.filePath("package.json"), 256 * 1024);
    if (package.isEmpty() || (!manifest.value("dependencies").toObject().contains(package) &&
                              !manifest.value("devDependencies").toObject().contains(package) &&
                              !QFileInfo::exists(directory.filePath("node_modules/" + package + "/package.json"))))
        return {};
    QStringList names;
    for (const auto *name : {"tests", "test", "e2e", "src", "app"}) {
        if (QFileInfo(directory.filePath(name)).isDir())
            names << QString::fromLatin1(name);
    }
    return names;
}

QString verificationStorage(const DashboardConnection &connection)
{
    QString storage = QDir::fromNativeSeparators(connection.verificationStorage);
    if (storage.isEmpty())
        storage = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("CIRNET/verification/v1");
    return localPath(storage) ? storage : QString{};
}

} // namespace

QStringList dashboardRustCompilerChoices(const QStringList &preferred)
{
    QStringList paths;
    for (const auto &path : preferred + directRustTools("rustc") + QStringList{installed("rustc")}) {
        const auto executable = localExecutable(path);
        if (!executable.isEmpty() && QFileInfo(executable).fileName() == QStringLiteral("rustc") + suffix)
            paths.append(QDir::toNativeSeparators(executable));
    }
    paths.removeDuplicates();
    return paths;
}

QString dashboardRegistryExecutable(const QString &toolId, const QString &configuredPath)
{
    for (const auto &tool : DashboardTools::catalog()) {
        if (toolId != tool.id) continue;
        return configuredPath.isEmpty() ? detectRegistryTool(tool) : localExecutable(configuredPath);
    }
    return {};
}

QString dashboardLocalGit() { return installed("git"); }

static QString environmentKey(const QString &checkout)
{
    auto path = QDir::cleanPath(QDir::fromNativeSeparators(checkout));
#ifdef Q_OS_WIN
    path = path.toCaseFolded();
#endif
    return "workspace/environments/" + QString::fromLatin1(
        QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex()) + "/";
}

QString dashboardToolSettingsKey(const QSettings &settings, const QString &checkout, const QString &toolId)
{
    const auto key = environmentKey(checkout);
    if (!checkout.isEmpty() && settings.value(key + "isolated", false).toBool())
        return key + "tools/" + toolId;
    return "workspace/tools/" + toolId;
}

struct ToolsWorkspace::State : QObject {
    State(ToolsWorkspace *parent, const DashboardConnection &workbench, QSettings &preferences, bool vi)
        : page(parent), connection(workbench), settings(preferences), vietnamese(vi)
    {
        page->setObjectName("toolsWorkspace");
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(10);
        auto heading = [](const char *name) {
            auto *label = note(name);
            auto font = label->font();
            font.setBold(true);
            label->setFont(font);
            label->setProperty("toolsHeading", true);
            return label;
        };
        auto scroll = [](QWidget *content) {
            auto *area = new QScrollArea;
            area->setFrameShape(QFrame::NoFrame);
            area->setWidgetResizable(true);
            area->setWidget(content);
            area->setMinimumHeight(115);
            return area;
        };
        tabs = new DashboardTabWidget;
        layout->addWidget(tabs);
        auto *tools = new QWidget;
        auto *toolsLayout = new QVBoxLayout(tools);
        toolsLayout->setContentsMargins(0, 11, 0, 0);
        auto *controls = new DashboardControlRow;
        scope = new DashboardComboBox;
        scope->setObjectName("environmentScope");
        controls->addWidget(scope);
        toolSearch = new QLineEdit;
        toolSearch->setObjectName("toolSearch");
        controls->addWidget(toolSearch, 1);
        toolSearch->setClearButtonEnabled(true);
        statusFilter = new DashboardComboBox;
        statusFilter->setObjectName("toolStatusFilter");
        controls->addWidget(statusFilter);
        refresh = action(controls, "toolRefresh");
        refresh->setProperty("primary", true);
        toolsLayout->addLayout(controls);
        auto *inventory = new DashboardTools::AdaptiveSplit("toolSplit", 940);
        toolsLayout->addWidget(inventory, 1);
        toolModel = new RegistryModel(this, 0);
        toolProxy = new DashboardTools::ToolFilter(this);
        toolProxy->setSourceModel(toolModel);
        toolTable = catalog(toolProxy, "toolTable");
        DashboardTools::installStatusIndicators(toolTable);
        toolTable->sortByColumn(0, Qt::AscendingOrder);
        toolTable->horizontalHeader()->setStretchLastSection(true);
        new DashboardColumns(toolTable, settings, "workspace/toolInventoryWidths", {175, 128, 150, 165});
        inventory->addWidget(toolTable);
        auto *details = new QWidget;
        auto *info = new QVBoxLayout(details);
        info->setContentsMargins(14, 10, 14, 10);
        info->setSpacing(12);
        toolName = heading("toolName");
        info->addWidget(toolName);
        toolState = note("toolState");
        info->addWidget(toolState);
        toolPath = new QLineEdit;
        toolPath->setObjectName("toolPath");
        toolPath->setReadOnly(true);
        info->addWidget(toolPath);
        auto *paths = new DashboardControlRow;
        toolBrowse = action(paths, "toolBrowse");
        repair = action(paths, "toolRepair");
        info->addLayout(paths);
        toolInfo = note("toolDetails");
        toolInfo->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        info->addWidget(toolInfo);
        auto *actions = new DashboardControlRow;
        version = action(actions, "toolValidate");
        useTool = action(actions, "toolOpenProductProfile");
        info->addLayout(actions);
        diagnostics = new DashboardDisclosure("toolDiagnostics");
        info->addWidget(diagnostics);
        auto *evidenceBody = new QWidget;
        auto *evidenceLayout = new QVBoxLayout(evidenceBody);
        evidenceLayout->setContentsMargins(10, 0, 0, 0);
        evidence = note("toolEvidence");
        evidence->setTextInteractionFlags(Qt::TextSelectableByMouse);
        evidenceLayout->addWidget(evidence);
        reportsLink = action(evidenceLayout, "toolsReports");
        info->addWidget(evidenceBody);
        diagnostics->setContent(evidenceBody);
        connect(reportsLink, &QPushButton::clicked, this, [this] { emit page->destinationRequested("Evidence"); });
        info->addStretch();
        auto *inspector = scroll(details);
        inspector->setObjectName("toolInspector");
        inspector->setProperty("dashboardSurface", true);
        inventory->addWidget(inspector);
        inventory->setSizes({690, 355});
        inventory->restoreState(settings.value("workspace/toolsSplit").toByteArray());
        connect(inventory, &QSplitter::splitterMoved, this, [this, inventory] {
            settings.setValue("workspace/toolsSplit", inventory->saveState());
        });
        scanStatus = note("toolScanStatus");
        scanStatus->hide();
        toolsLayout->insertWidget(1, scanStatus);
        connect(useTool, &QPushButton::clicked, this, [this] {
            const auto row = toolRow();
            if (row < 0 || definitions.at(row).adapter.isEmpty()) return;
            const auto adapterId = definitions.at(row).adapter;
            page->showProfiles(adapterId);
        });
        auto *environmentPage = new QWidget;
        auto *environmentLayout = new QVBoxLayout(environmentPage);
        environmentLayout->setContentsMargins(0, 11, 0, 0);
        environmentRead = new QPushButton;
        environmentRead->setObjectName("managedToolchainsRefresh");
        auto *envBar = new DashboardControlRow;
        environmentTitle = heading("environmentTitle");
        envBar->addWidget(environmentTitle, 1);
        environmentRead->setProperty("primary", true);
        envBar->addWidget(environmentRead);
        environmentLayout->addLayout(envBar);
        environmentSearch = new QLineEdit;
        environmentSearch->setObjectName("environmentSearch");
        environmentSearch->setClearButtonEnabled(true);
        environmentLayout->addWidget(environmentSearch);
        environmentSummary = note("environmentSummary");
        environmentSummary->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        environmentSummary->setMargin(16);
        environmentSummary->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        environmentSummary->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        environmentLayout->addWidget(environmentSummary);
        auto *statusRow = new DashboardControlRow;
        detectedCount = note("environmentDetected");
        missingCount = note("environmentMissing");
        for (auto *badge : {detectedCount, missingCount}) {
            badge->setWordWrap(false);
            badge->setProperty("statusChip", badge == detectedCount ? "positive" : "warning");
            badge->hide();
            statusRow->addWidget(badge);
        }
        statusRow->addStretch();
        environmentLayout->addLayout(statusRow);
        environmentModel = new RegistryModel(this, 0);
        auto *proxy = new QSortFilterProxyModel(this);
        proxy->setSourceModel(environmentModel);
        proxy->setFilterKeyColumn(-1);
        proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
        connect(environmentSearch, &QLineEdit::textChanged, proxy, &QSortFilterProxyModel::setFilterFixedString);
        environmentTable = catalog(proxy, "environmentTools");
        environmentTable->sortByColumn(0, Qt::AscendingOrder);
        new DashboardColumns(environmentTable, settings, "workspace/environmentWidths", {165, 150, 145, 175, 310});
        environmentLayout->addWidget(environmentTable, 2);
        environmentTable->hide();
        environmentEmpty = new QWidget;
        environmentLayout->addWidget(environmentEmpty, 1);
        environmentRaw = new DashboardDisclosure("environmentRaw");
        environmentLayout->addWidget(environmentRaw);
        environmentRaw->hide();
        environmentInfo = new DashboardCodeView;
        environmentInfo->setObjectName("managedToolchainsResult");
        environmentInfo->setReadOnly(true);
        environmentLayout->addWidget(environmentInfo, 1);
        environmentRaw->setContent(environmentInfo);
        connect(environmentInfo, &QPlainTextEdit::textChanged, this, [this] {
            const auto message = environmentInfo->toPlainText();
            if (!message.startsWith('{')) {
                environmentSummary->setText(message);
                environmentSummary->show();
            }
        });
        connect(environmentRead, &QPushButton::clicked, this, [this] { readManagedEnvironment(); });

        for (const auto glyph : {DashboardGlyph::Layers, DashboardGlyph::Tools}) {
            auto *host = new QWidget;
            auto *box = new QVBoxLayout(host);
            box->setContentsMargins(0, 0, 0, 0);
            tabs->addNavigationTab(host, {}, glyph);
        }
        tabs->widget(0)->layout()->addWidget(environmentPage);
        tabs->addNavigationTab(tools, {}, DashboardGlyph::Edit);
        connect(tabs, &QTabWidget::currentChanged, this, [this, environmentPage](int index) {
            if (index == 2) return;
            tabs->widget(index)->layout()->addWidget(environmentPage);
            environmentPage->show();
            inventoryMode = index == 1;
            environmentSearch->clear();
            clearEnvironment();
        });

        auto filter = [this] {
            toolProxy->setCriteria(statusFilter->currentData().toInt(), toolSearch->text());
            if (!toolTable->currentIndex().isValid()) toolTable->setCurrentIndex(toolProxy->index(0, 0));
            showTool();
        };
        refresh->setIcon(dashboardOutlineIcon(DashboardGlyph::Refresh, Qt::white));
        environmentRead->setIcon(dashboardOutlineIcon(DashboardGlyph::Layers, Qt::white));
        connect(scope, &QComboBox::activated, this, [this](int choice) {
            if (selected.path.isEmpty()) return;
            settings.setValue(environmentKey(selected.path) + "isolated", choice == 1);
            settings.sync();
            if (settings.status() != QSettings::NoError)
                scanStatus->setText(txt("Cannot save profile scope.", "Không lưu được phạm vi hồ sơ."));
            emit page->bindingsChanged();
            clearEnvironment();
            versions.clear();
            toolErrors.clear();
            refreshTools(true);
        });
        connect(toolSearch, &QLineEdit::textChanged, this, filter);
        connect(statusFilter, &QComboBox::currentIndexChanged, this, filter);
        connect(toolTable->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { showTool(); });
        connect(refresh, &QPushButton::clicked, this, [this] {
            emit page->bindingsChanged();
            refreshTools(true);
            inspectHistory();
        });
        connect(toolBrowse, &QPushButton::clicked, this, [this] { configureTool(false); });
        connect(repair, &QPushButton::clicked, this, [this] { configureTool(true); });
        connect(version, &QPushButton::clicked, this, [this] { validateTool(); });
        applyLanguage(vietnamese);
    }

    QString txt(const char *en, const char *vi) const { return trText(vietnamese, en, vi); }

    void setRepository(const WorkspaceRepository &repository)
    {
        if (samePath(selected.path, repository.path) && selected.revision == repository.revision && selected.profile == repository.profile)
            return;
        const bool different = !samePath(selected.path, repository.path) || selected.revision != repository.revision;
        selected = repository;
        syncScope();
        clearEnvironment();
        history = {};
        if (different) {
            toolErrors.clear();
        }
        emit page->repositoryChanged(selected);
        refreshTools();
        inspectHistory();
    }

    QString environmentHint() const
    {
        if (inventoryMode) return txt("Read installed tools and their executable identities from Toolchains.",
                                      "Đọc các công cụ đã cài và định danh tệp thực thi từ Toolchains.");
        return selected.path.isEmpty()
            ? txt("Open Inventory or select a repository to resolve its requirements.",
                  "Xem danh sách đã cài hoặc chọn kho mã để kiểm tra các yêu cầu.")
            : txt("Check this repository’s toolchain requirements against this machine.\n\nReview missing tools, versions and executable paths before configuring checks. No workload will run.",
                  "Đối chiếu yêu cầu toolchain của kho với máy này.\n\nXem công cụ còn thiếu, phiên bản và đường dẫn trước khi cấu hình phép kiểm. Thao tác này không chạy tác vụ.");
    }

    void clearEnvironment()
    {
        auto previous = environmentProcess;
        environmentProcess.clear();
        if (previous) previous->cancel();
        environmentRead->setEnabled(inventoryMode || !selected.path.isEmpty());
        environmentRead->setText(inventoryMode ? txt("Read inventory", "Đọc danh mục")
                                               : txt("Resolve environment", "Phân giải môi trường"));
        environmentObservation = {};
        environmentInfo->clear();
        environmentSummary->setText(environmentHint());
        environmentSummary->show();
        environmentTable->hide();
        detectedCount->hide();
        missingCount->hide();
        environmentEmpty->show();
        environmentRaw->setChecked(false);
        environmentRaw->hide();
        environmentModel->setRows({});
    }

    void readManagedEnvironment()
    {
        clearEnvironment();
        if (!inventoryMode && selected.path.isEmpty()) return;
        const auto path = selected.path;
        const auto revision = selected.revision;
        const auto executable = toolchainsClient();
        if (executable.isEmpty()) {
            environmentInfo->setPlainText(txt("Toolchains client unavailable or its checksum changed. Run Setup.ps1 or review CIRNET_TOOLCHAINS_EXE.",
                                               "Client Toolchains không khả dụng hoặc mã băm đã đổi. Chạy Setup.ps1 hoặc kiểm tra CIRNET_TOOLCHAINS_EXE."));
            return;
        }
        QJsonObject action{{"action", inventoryMode ? "inventory" : "resolve"}};
        if (!inventoryMode) {
            action.insert("repository", path);
            if (exactRevision(revision)) {
                action.insert("revision", revision);
                action.insert("verification", true);
            }
        }
        DashboardCommand command;
        command.program = executable;
        command.arguments = {"request", "--start"};
        command.input = QJsonDocument(QJsonObject{{"version", 1}, {"request", action}}).toJson(QJsonDocument::Compact);
        command.timeoutMs = 85000;
        command.parseJson = true;
        environmentRead->setEnabled(false);
        environmentInfo->setPlainText(txt("Resolving local toolchains…", "Đang phân giải toolchain cục bộ…"));
        environmentProcess = new DashboardProcess(std::move(command), this);
        connect(environmentProcess, &DashboardProcess::completed, this,
                [this, path, revision, executable, process = environmentProcess](const auto &result) {
            process->deleteLater();
            if (environmentProcess != process) return;
            environmentProcess.clear();
            environmentRead->setEnabled(true);
            if (path != selected.path || revision != selected.revision) return;
            const auto reply = result.json;
            if (result.failure != DashboardCommandResult::Failure::None
                || result.exitCode != 0 || reply.value("version").toInt() != 1 || !reply.value("ok").toBool()) {
                const auto error = reply.value("error").toObject().value("message").toString();
                environmentInfo->setPlainText(error.isEmpty()
                    ? txt("The Toolchains client did not return a valid response.", "Client Toolchains không trả về phản hồi hợp lệ.")
                    : error);
                return;
            }
            const auto data = reply.value("result").toObject();
            if (toolchainsClient() != executable || !reply.value("result").isObject()
                || (!inventoryMode && (data.value("schema").toInt() != 1
                    || !samePath(data.value("repository").toString(), path)
                    || (exactRevision(revision) && (data.value("revision").toString() != revision
                                                   || !data.value("verification").toBool()))
                    || !data.value("tools").isArray() || !data.value("missing").isObject()
                    || !QRegularExpression("^[a-f0-9]{64}$").match(data.value("fingerprint").toString()).hasMatch()))) {
                environmentInfo->setPlainText(txt("Blocked: invalid or stale environment identity. Resolve again.",
                                                  "Bị chặn: định danh môi trường sai hoặc cũ. Hãy phân giải lại."));
                return;
            }
            environmentObservation = QJsonDocument(data);
            environmentInfo->setPlainText(QString::fromUtf8(environmentObservation.toJson()));
            displayEnvironment(data);
        });
    }

    void displayEnvironment(const QJsonObject &result)
    {
        const auto rows = DashboardTools::environmentRows(result, inventoryMode, vietnamese);
        environmentModel->setRows(rows);
        environmentTable->setVisible(!rows.isEmpty());
        environmentEmpty->setVisible(rows.isEmpty());
        environmentRaw->show();
        const auto counts = DashboardTools::environmentCounts(rows);
        detectedCount->setText(txt("Detected %1", "Đã tìm thấy %1").arg(counts.detected));
        missingCount->setText(txt("Missing %1", "Còn thiếu %1").arg(counts.missing));
        detectedCount->setVisible(!rows.isEmpty());
        missingCount->setVisible(!rows.isEmpty());
        environmentSummary->setText(rows.isEmpty()
            ? txt("No tool details returned. See the technical response.",
                  "Không có thông tin công cụ. Xem phản hồi kỹ thuật.")
            : QString{});
        environmentSummary->setVisible(rows.isEmpty());
    }

    void syncScope()
    {
        scope->setEnabled(!selected.path.isEmpty());
        scope->setCurrentIndex(!selected.path.isEmpty() && settings.value(environmentKey(selected.path) + "isolated", false).toBool() ? 1 : 0);
        scope->setToolTip(QDir::toNativeSeparators(selected.path));
    }

    QString configuredPath(const ToolDefinition &tool) const
    {
        return settings.value(toolKey(tool)).toString();
    }

    QString toolKey(const ToolDefinition &tool) const
    {
        if (tool.discoveryOnly) return environmentKey(selected.path) + "discovery/" + tool.id;
        return dashboardToolSettingsKey(settings, selected.path, tool.id);
    }

    QString effective(const ToolDefinition &tool) const
    {
        return toolObservation.paths.value(tool.id);
    }

    int toolRow() const
    {
        const QModelIndex current = toolTable->currentIndex();
        const int row = current.isValid() ? toolProxy->mapToSource(current).row() : -1;
        return row < definitions.size() ? row : -1;
    }

    DashboardTools::Readiness readiness(const ToolDefinition &tool) const
    {
        return DashboardTools::readiness(checks, readyChecks, tool.adapter, effective(tool));
    }

    static QString executionEvidence(const ToolDefinition &tool, const QJsonArray &history, const QJsonArray &checks,
                                     const QString &revision, const QString &storage, QHash<QString, QJsonObject> &reports)
    {
        for (const auto &value : history) {
            const auto run = value.toObject();
            for (const auto &candidate : checks) {
                const auto check = candidate.toObject();
                if (check.value("adapter").toString() == tool.adapter &&
                    check.value("id") == run.value("checkId") &&
                    revision == run.value("revision").toString() &&
                    (run.value("status").toString() == "PASS" || run.value("status").toString() == "FAIL")) {
                    const QString reportPath = run.value("reportPath").toString();
                    if (!within(storage, reportPath))
                        continue;
                    if (!reports.contains(reportPath)) reports.insert(reportPath, readObject(reportPath, 256 * 1024));
                    const auto provenance = reports.value(reportPath).value("provenance").toObject();
                    const auto command = provenance.value("commands").toArray();
                    if (!command.isEmpty() && samePath(command.first().toObject().value("executable").toString(),
                                                        check.value("executable").toString()))
                        return run.value("status").toString() + "  •  " + run.value("runId").toString();
                }
            }
        }
        return {};
    }

    QString toolVersion(const ToolDefinition &tool) const
    {
        const QString package = packageTool(tool.id);
        if (!package.isEmpty() && !selected.path.isEmpty())
            return toolObservation.versions.value(package);
        const auto versionRecord = versions.value(tool.id);
        return samePath(versionRecord.first, effective(tool)) ? versionRecord.second : QString{};
    }

    void refreshTools(bool force = false)
    {
        if (force || (!toolObserved && !toolRead) || toolRepository.path != selected.path || toolRepository.revision != selected.revision) {
            definitions = DashboardTools::loadCatalog(selected.path, &catalogError);
        }
        QHash<QString, QString> bindings;
        for (const auto &tool : definitions) bindings.insert(tool.id, configuredPath(tool));
        if (!force && toolRepository.path == selected.path && toolRepository.revision == selected.revision
            && toolBindings == bindings && toolHistory == history && toolChecks == checks && (toolRead || toolObserved)) {
            paintTools();
            return;
        }
        if (toolRead) {
            toolRead->cancel();
            toolRead->deleteLater();
        }
        scanStatus->setText(txt("Scanning tools…", "Đang quét công cụ…"));
        scanStatus->show();
        refresh->setEnabled(false);
        if (toolRepository.path != selected.path || toolRepository.revision != selected.revision) {
            toolObservation = {};
            toolObserved = false;
        }
        toolRepository = selected;
        toolBindings = bindings;
        toolHistory = history;
        toolChecks = checks;
        auto observed = std::make_shared<ToolObservation>();
        DashboardCommand request;
        request.loading = DashboardLoad::Background;
        request.timeoutMs = 12000;
        request.preflight = [observed, bindings, definitions = definitions, history = history, checks = checks, repository = selected, connection = connection] {
            const QDir repo(repository.path);
            const auto storage = verificationStorage(connection);
            QHash<QString, QJsonObject> reports;
            QHash<QString, QString> detected;
            const auto referenceRoot = QDir(QFileInfo(QFileInfo(connection.repository).absolutePath()).absolutePath()).filePath("TOOLS");
            for (const auto &tool : definitions) {
                const QString name = tool.id;
                const QString program = tool.program;
                if (!detected.contains(program)) detected.insert(program, detectRegistryTool(tool));
                observed->automatic.insert(name, detected.value(program));
                const auto bound = bindings.value(name);
                QString resolved = bound.isEmpty() ? detected.value(program) : localExecutable(bound);
                if (bound.isEmpty() && !tool.relativePath.isEmpty()) {
                    const auto candidate = QFileInfo(repo.filePath(tool.relativePath)).canonicalFilePath();
                    resolved = within(repo.canonicalPath(), candidate) ? localExecutable(candidate) : QString{};
                }
                observed->paths.insert(name, resolved);
                const auto package = packageTool(name);
                if (!package.isEmpty() && !repository.path.isEmpty()) {
                    const auto manifest = repo.filePath("node_modules/" + package + "/package.json");
                    if (QFileInfo(manifest).isFile()) {
                        observed->packages.insert(package);
                        observed->versions.insert(package, readObject(manifest).value("version").toString());
                    }
                }
                observed->selectors.insert(tool.adapter, selectorSuggestions(repository.path, tool.adapter));
                observed->evidence.insert(name, executionEvidence(tool, history, checks, repository.revision, storage, reports));
                if (!tool.reference.isEmpty() && QFileInfo(QDir(referenceRoot).filePath(tool.reference)).isDir())
                    observed->references.insert(name);
            }
            if (!repository.path.isEmpty()) {
                for (const auto *name : {"docs/en/verification.md", "docs/en/contributing/verification.md",
                                         "docs/en/development/verification.md", "AGENTS.md"}) {
                    if (!QFileInfo(repo.filePath(name)).isFile()) continue;
                    observed->guide = QString::fromLatin1(name);
                    break;
                }
                observed->nodeDependencies = localDirectory(repo.filePath("node_modules"));
            }
            auto cargoHome = qEnvironmentVariable("CARGO_HOME");
            if (cargoHome.isEmpty()) cargoHome = QDir::home().filePath(".cargo");
            observed->cargoDependencies = localDirectory(cargoHome);
            return QString{};
        };
        toolRead = new DashboardProcess(std::move(request), this);
        connect(toolRead, &DashboardProcess::completed, this, [this, observed, request = toolRead](const auto &result) {
            request->deleteLater();
            if (request != toolRead) return;
            toolRead.clear();
            refresh->setEnabled(true);
            if (result.failure != DashboardCommandResult::Failure::None) {
                toolObserved = false;
                toolObservation = {};
                paintTools();
                scanStatus->setText(txt("Discovery failed. Rescan to retry.", "Không dò được công cụ. Hãy quét lại."));
                return;
            }
            toolObservation = std::move(*observed);
            toolObserved = true;
            scanStatus->setText(catalogError.isEmpty() ? QString{} :
                txt("Invalid project catalog. Showing built-in tools only. ", "Danh mục dự án không hợp lệ. Chỉ hiện công cụ tích hợp. ") + catalogError);
            scanStatus->setVisible(!catalogError.isEmpty());
            emit page->inventoryChanged(toolObservation);
            paintTools();
        });
        paintTools();
    }

    void paintTools()
    {
        const int previous = toolRow();
        QList<QStringList> rows;
        QStringList searchPaths;
        QList<int> flags;
        for (const auto &tool : definitions) {
            const QString id = tool.id;
            const QString path = effective(tool);
            const bool hasBinding = !configuredPath(tool).isEmpty();
            const QString package = packageTool(id);
            const bool missing = !package.isEmpty() && !toolObservation.packages.contains(package);
            const auto state = readiness(tool);
            const bool external = tool.adapter.isEmpty();
            const bool detected = toolObserved && !path.isEmpty() && !missing;
            const bool missingDependency = std::any_of(tool.dependencies.cbegin(), tool.dependencies.cend(),
                [this](const QString &name) {
                    const auto package = packageTool(name);
                    return toolObservation.paths.value(name).isEmpty() ||
                           (!package.isEmpty() && !toolObservation.packages.contains(package));
                });
            const bool blocked = profileVerified && state.ready < state.total;
            const bool attention = toolObserved && ((tool.discoveryOnly && (!detected || missingDependency || !tool.minimumVersion.isEmpty())) || (!external && (!detected || blocked)) || (hasBinding && path.isEmpty()));
            flags << ((external ? DashboardTools::ToolFilter::External : 0)
                      | (detected ? DashboardTools::ToolFilter::Detected : 0)
                      | (attention ? DashboardTools::ToolFilter::Attention : 0));
            searchPaths << QDir::toNativeSeparators(path + " " + configuredPath(tool));
            const auto local = !toolObserved ? (toolRead ? txt("Scanning…", "Đang quét…") : txt("Unknown", "Chưa rõ"))
                : path.isEmpty() ? (hasBinding ? txt("Invalid path", "Sai đường dẫn") : txt("Not found", "Chưa thấy"))
                : missing ? (selected.path.isEmpty() ? txt("Runtime only", "Chỉ runtime") : txt("Missing package", "Thiếu gói"))
                : txt("Detected", "Đã tìm thấy");
            const auto project = tool.discoveryOnly && missingDependency ? txt("Blocked", "Bị chặn")
                : tool.discoveryOnly && detected && !tool.minimumVersion.isEmpty() ? txt("Verify version", "Kiểm tra phiên bản")
                : external ? txt("External workflow", "Quy trình riêng")
                : !exactRevision(selected.revision) ? txt("No revision", "Chưa ghim")
                : !detected ? txt("Blocked", "Bị chặn")
                : !state.total ? txt("No checks", "Chưa cấu hình")
                : !state.matched ? txt("Path mismatch", "Khác đường dẫn")
                : !profileVerified ? txt("Not verified", "Chưa xác minh")
                : txt("%1/%2 ready", "%1/%2 sẵn sàng").arg(state.ready).arg(state.total);
            rows.append({tool.name, toolVersion(tool).isEmpty() ? QStringLiteral("—") : toolVersion(tool),
                         local, project});
        }
        toolProxy->setMetadata(searchPaths, flags);
        toolModel->setRows(std::move(rows));
        const auto index = toolProxy->mapFromSource(toolModel->index(previous, 0));
        toolTable->setCurrentIndex(index.isValid() ? index : toolProxy->index(0, 0));
        showTool();
    }

    void showTool()
    {
        const int row = toolRow();
        toolBrowse->setEnabled(row >= 0 && !toolRead);
        repair->setEnabled(row >= 0 && !toolRead);
        repair->setVisible(row >= 0 && !configuredPath(definitions.at(row)).isEmpty());
        version->setEnabled(row >= 0 && !definitions.at(row).discoveryOnly && !toolRead && !effective(definitions.at(row)).isEmpty());
        useTool->setVisible(row >= 0 && !definitions.at(row).adapter.isEmpty());
        useTool->setEnabled(exactRevision(selected.revision));
        toolName->clear();
        toolState->clear();
        toolPath->clear();
        toolPath->setToolTip({});
        toolPath->setPlaceholderText(txt("No executable found", "Chưa tìm thấy tệp thực thi"));
        evidence->clear();
        if (row < 0) {
            toolInfo->setText(txt("No matching tools. Try a different filter.", "Không có công cụ phù hợp. Hãy đổi bộ lọc."));
            return;
        }
        const auto &tool = definitions.at(row);
        const auto package = packageTool(tool.id);
        const bool manual = !configuredPath(tool).isEmpty();
        toolName->setText(tool.name + "   " + toolVersion(tool));
        toolState->setText(toolModel->index(row, 2).data().toString() + "   ·   " +
                           toolModel->index(row, 3).data().toString() + "\n" +
                           (package.isEmpty() ? txt("Executable", "Tệp thực thi") : txt("Node.js runtime", "Runtime Node.js"))
                           + "   ·   " + (manual ? txt("Manual", "Thủ công") : txt("Automatic", "Tự phát hiện")));
        toolPath->setText(QDir::toNativeSeparators(manual ? configuredPath(tool) : effective(tool)));
        toolPath->setToolTip(toolPath->text());
        toolPath->setCursorPosition(0);
        QStringList lines;
        if (manual && effective(tool).isEmpty())
            lines << txt("Choose an installed copy or reset automatic discovery.", "Chọn tệp đã cài hoặc khôi phục tự phát hiện.");
        if (!package.isEmpty() && !toolObservation.packages.contains(package))
            lines << txt("Check %1 in the repository’s node_modules. Node.js alone does not supply this package.",
                         "Kiểm tra %1 trong node_modules của kho. Node.js không bao gồm gói này.").arg(package);
        lines << (vietnamese ? tool.needsVi : tool.needs);
        if (!tool.minimumVersion.isEmpty())
            lines << txt("Required version ≥ %1 (verify externally)", "Phiên bản yêu cầu ≥ %1 (xác minh bên ngoài)").arg(tool.minimumVersion);
        if (!tool.dependencies.isEmpty())
            lines << txt("Requires %1", "Cần %1").arg(tool.dependencies.join(", "));
        if (tool.adapter.isEmpty()) {
            lines << txt("Use the repository owner's verified workflow and prerequisites. A Dashboard executable adapter is unavailable.",
                         "Dùng quy trình và các điều kiện đã được chủ kho xác nhận. Dashboard chưa có adapter thực thi cho công cụ này.");
        } else if (!readiness(tool).total || readiness(tool).ready < readiness(tool).total) {
            lines << txt("Open Product Profiles to select an owner workload, then validate and preview its exact command.",
                         "Mở Hồ sơ sản phẩm để chọn tác vụ của chủ kho, sau đó xác minh và xem trước lệnh chính xác.");
        }
        const QString repositoryParent = QFileInfo(connection.repository).absolutePath();
        const QString referenceRoot = QDir(QFileInfo(repositoryParent).absolutePath()).filePath("TOOLS");
        if (toolObservation.references.contains(tool.id))
            lines << txt("Local source reference", "Nguồn tham khảo cục bộ") + "  •  "
                + QDir::toNativeSeparators(QDir(referenceRoot).filePath(tool.reference));
        const QString error = toolErrors.value(tool.id);
        if (!error.isEmpty())
            lines << error;
        evidence->setText(toolObservation.evidence.value(tool.id,
            txt("No matching run", "Chưa có lượt chạy phù hợp")));
        toolInfo->setText(lines.join("\n\n"));
    }

    void configureTool(bool restore)
    {
        const int row = toolRow();
        if (row < 0)
            return;
        const auto tool = definitions.at(row);
        QString path;
        if (restore) {
            const auto detected = toolObservation.automatic.value(tool.id);
            const QString proposed = detected.isEmpty() ? txt("Not found", "Không tìm thấy") : QDir::toNativeSeparators(detected);
            if (QMessageBox::question(page, repair->text(),
                    txt("Remove the manual override?\n\nCurrent: %1\nAutomatic: %2",
                        "Xóa đường dẫn thủ công?\n\nHiện tại: %1\nTự phát hiện: %2")
                        .arg(QDir::toNativeSeparators(configuredPath(tool)), proposed),
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
                return;
        } else {
            path = localExecutable(QFileDialog::getOpenFileName(page, txt("Select the installed tool", "Chọn công cụ đã cài"), effective(tool)));
            if (path.isEmpty())
                return;
        }
        if (tool.discoveryOnly) return;
        const QString toolId = tool.id;
        if (!path.isEmpty() && QFileInfo(path).fileName() != tool.program + suffix) {
            toolErrors[toolId] = txt("The executable filename does not match this tool.",
                                    "Tên tệp thực thi không khớp với công cụ.");
            showTool();
            return;
        }
        if (path.isEmpty())
            settings.remove(toolKey(tool));
        else
            settings.setValue(toolKey(tool), path);
        settings.sync();
        versions.remove(toolId);
        toolErrors.remove(toolId);
        emit page->bindingsChanged();
        refreshTools();
    }

    void validateTool()
    {
        const int row = toolRow();
        if (row < 0)
            return;
        const auto &tool = definitions.at(row);
        if (tool.discoveryOnly) return;
        const QString toolId = tool.id;
        const QString path = effective(tool);
        if (path.isEmpty())
            return;
        const QString package = packageTool(toolId);
        if (!package.isEmpty()) {
            toolErrors[toolId] = toolVersion(tool).isEmpty()
                ? txt("This checkout has no existing package metadata for this tool.",
                      "Checkout này không có metadata gói hiện có cho công cụ.")
                : txt("Read the installed package version. Check the selected profile to establish readiness.",
                      "Đã đọc phiên bản gói cục bộ. Kiểm tra hồ sơ đã chọn để xác nhận khả năng chạy.");
            showTool();
            return;
        }
        toolErrors[toolId] = txt("Reading executable version…", "Đang đọc phiên bản công cụ…");
        showTool();
        observeCommand(this, path, {"--version"}, QDir::homePath(), readEnvironment(), {}, 7000, 8192,
            [this, toolId, path](CommandReply reply) {
                if (reply.exitCode == 0 && reply.error.isEmpty()) {
                    const auto text = QString::fromUtf8(reply.output.isEmpty() ? reply.diagnostics : reply.output).trimmed();
                    versions[toolId] = {path, text.section('\n', 0, 0).left(250)};
                    toolErrors.remove(toolId);
                } else {
                    toolErrors[toolId] = outputError(reply);
                }
                refreshTools();
            });
    }

    void inspectHistory()
    {
        if (!exactRevision(selected.revision))
            return;
        const QString repository = selected.path;
        const QString revision = selected.revision;
        inspectVerification(this, connection, selected, "History", {}, {}, [this, repository, revision](const QJsonObject &response, const QString &) {
            if (!samePath(selected.path, repository) || selected.revision != revision || response.value("status") != "PASS")
                return;
            history = response.value("result").toObject().value("runs").toArray();
            refreshTools();
        });
    }

    void applyLanguage(bool vi)
    {
        vietnamese = vi;
        scope->clear();
        scope->addItem(txt("Workspace defaults", "Mặc định workspace"));
        scope->addItem(txt("This checkout", "Riêng kho này"));
        scope->setAccessibleName(txt("Tool override scope", "Phạm vi đường dẫn tùy chỉnh"));
        syncScope();
        tabs->setTabText(0, txt("Requirements", "Yêu cầu"));
        tabs->setTabText(1, txt("Inventory", "Danh mục"));
        tabs->setTabText(2, txt("Profiles", "Hồ sơ"));
        environmentSearch->setPlaceholderText(txt("Search tools, version, source or path", "Tìm công cụ, phiên bản, nguồn hoặc đường dẫn"));
        environmentSearch->setAccessibleName(environmentSearch->placeholderText());
        environmentTitle->setText(txt("Local toolchains", "Toolchain cục bộ"));
        reportsLink->setText(txt("Reports & Evidence", "Báo cáo và bằng chứng"));
        environmentModel->setHeaders({txt("Tool", "Công cụ"), txt("Status", "Trạng thái"), txt("Version / constraint", "Phiên bản / yêu cầu"),
                                      txt("Source", "Nguồn"), txt("Executable", "Tệp thực thi")});
        if (environmentObservation.isObject()) displayEnvironment(environmentObservation.object());
        environmentRaw->setText(txt("Technical response", "Phản hồi kỹ thuật"));
        diagnostics->setText(txt("Execution evidence", "Bằng chứng thực thi"));
        if (environmentInfo->toPlainText().isEmpty()) environmentSummary->setText(environmentHint());
        const QSignalBlocker guard(statusFilter);
        const int filter = statusFilter->currentIndex();
        statusFilter->clear();
        statusFilter->addItem(txt("All tools", "Tất cả công cụ"), 0);
        statusFilter->addItem(txt("Needs attention", "Cần xử lý"), 1);
        statusFilter->addItem(txt("Detected", "Đã tìm thấy"), 2);
        statusFilter->addItem(txt("External workflow", "Quy trình riêng"), 4);
        statusFilter->setCurrentIndex(qMax(0, filter));
        statusFilter->setAccessibleName(txt("Tool status", "Trạng thái công cụ"));
        toolPath->setAccessibleName(txt("Executable path", "Đường dẫn tệp thực thi"));
        environmentRead->setText(inventoryMode ? txt("Read inventory", "Đọc danh mục")
                                               : txt("Resolve environment", "Phân giải môi trường"));
        environmentRead->setEnabled(!environmentProcess && (inventoryMode || !selected.path.isEmpty()));
        toolSearch->setPlaceholderText(txt("Filter tool, path or readiness", "Lọc công cụ, đường dẫn hoặc khả năng chạy"));
        toolSearch->setAccessibleName(toolSearch->placeholderText());
        refresh->setText(txt("Rescan", "Quét lại"));
        toolBrowse->setText(txt("Choose path…", "Chọn đường dẫn…"));
        repair->setText(txt("Reset to automatic…", "Khôi phục tự động…"));
        version->setText(txt("Check version", "Kiểm tra phiên bản"));
        useTool->setText(txt("Open Product Profiles", "Mở hồ sơ sản phẩm"));
        toolModel->setHeaders({txt("Tool", "Công cụ"), txt("Version", "Phiên bản"),
                               txt("On this device", "Trên máy"), txt("Project", "Dự án")});
        refreshTools();
    }

    ToolsWorkspace *page;
    DashboardConnection connection;
    QSettings &settings;
    bool vietnamese;
    WorkspaceRepository selected;
    QHash<QString, QPair<QString, QString>> versions;
    QHash<QString, QString> toolErrors;
    QJsonArray checks;
    QJsonArray history;
    QList<ToolDefinition> definitions = DashboardTools::catalog();
    QString catalogError;
    ToolObservation toolObservation;
    WorkspaceRepository toolRepository;
    QHash<QString, QString> toolBindings;
    QJsonArray toolHistory, toolChecks;
    QPointer<DashboardProcess> toolRead;
    QPointer<DashboardProcess> environmentProcess;
    QPushButton *environmentRead = nullptr;
    QPlainTextEdit *environmentInfo = nullptr;
    bool toolObserved = false;
    QSet<QString> readyChecks;
    bool profileVerified = false;
    RegistryModel *toolModel = nullptr;
    DashboardTools::ToolFilter *toolProxy = nullptr;
    QTableView *toolTable = nullptr;
    DashboardTabWidget *tabs = nullptr;
    QJsonDocument environmentObservation;
    bool inventoryMode = false;
    QComboBox *scope;
    QLineEdit *environmentSearch;
    RegistryModel *environmentModel;
    QTableView *environmentTable;
    QWidget *environmentEmpty;
    QPushButton *reportsLink;
    QLabel *detectedCount, *missingCount;
    QComboBox *statusFilter;
    QLineEdit *toolPath;
    QLabel *toolInfo, *toolName, *toolState, *scanStatus, *evidence;
    QLabel *environmentTitle, *environmentSummary;
    DashboardDisclosure *diagnostics, *environmentRaw;
    QPushButton *useTool = nullptr;
    QLineEdit *toolSearch = nullptr;

    QPushButton *refresh = nullptr;
    QPushButton *toolBrowse = nullptr;
    QPushButton *repair = nullptr;
    QPushButton *version = nullptr;
};

ToolsWorkspace::ToolsWorkspace(const DashboardConnection &connection, QSettings &settings, bool vietnamese, QWidget *parent)
    : QWidget(parent), state_(std::make_unique<State>(this, connection, settings, vietnamese))
{
}

ToolsWorkspace::~ToolsWorkspace() = default;

void ToolsWorkspace::setRepository(const WorkspaceRepository &repository) { state_->setRepository(repository); }
void ToolsWorkspace::showProfiles(const QString &adapter) { emit productEditorRequested(adapter); }

void ToolsWorkspace::setReadiness(const QJsonArray &checks, const QSet<QString> &ready, bool verified)
{
    if (state_->checks == checks && state_->readyChecks == ready && state_->profileVerified == verified) return;
    state_->profileVerified = verified;
    state_->checks = checks;
    state_->readyChecks = ready;
    state_->refreshTools();
}

void ToolsWorkspace::retranslate(bool vietnamese) { state_->applyLanguage(vietnamese); }
