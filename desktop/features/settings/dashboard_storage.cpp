#include "settings_controls.h"
namespace {
class StorageUsageItem final : public QTableWidgetItem {
public:
    bool operator<(const QTableWidgetItem &other) const override
    {
        return data(Qt::UserRole).toLongLong() < other.data(Qt::UserRole).toLongLong();
    }
};

class StorageDialog final : public QDialog {
public:
    StorageDialog(DashboardConnection connection, bool vietnamese, std::function<bool()> canConfigure,
                  std::function<void()> configurationChanged,
                  std::function<bool(const QStringList &)> applyConfiguration, QString storageScript,
                  QSettings *preferences, QWidget *parent)
        : QDialog(parent), connection_(std::move(connection)), vietnamese_(vietnamese),
          canConfigure_(std::move(canConfigure)), configurationChanged_(std::move(configurationChanged)),
          applyConfiguration_(std::move(applyConfiguration)), storageScript_(std::move(storageScript)), preferences_(preferences)
    {
        setObjectName("storageManager");
        setWindowTitle(trText("Storage management", "Quản lý lưu trữ"));
        setAttribute(Qt::WA_DeleteOnClose);
        resize(900, 650);
        auto *layout = new QVBoxLayout(this);
        auto *heading = label("panelTitle");
        heading->setText(windowTitle());
        layout->addWidget(heading);
        tabs_ = new QTabWidget;
        tabs_->setObjectName("storageTabs");
        tabs_->setUsesScrollButtons(false);
        layout->addWidget(tabs_, 1);

        buildGeneral();
        buildRepositories();
        buildLifecycle();

        auto *footer = new QDialogButtonBox(QDialogButtonBox::Close);
        close_ = footer->button(QDialogButtonBox::Close);
        close_->setText(trText("Close", "Đóng"));
        connect(footer, &QDialogButtonBox::rejected, this, &StorageDialog::reject);
        layout->addWidget(footer);
        connect(tabs_, &QTabWidget::currentChanged, this, &StorageDialog::loadVisibleCatalog);
        updateControls();
        QTimer::singleShot(0, this, [this] { inspect(true); });
    }

    void reject() override
    {
        if (mutating_) return;
        closing_ = true;
        for (auto *&process : jobs_) cancel(process);
        cancel(pathProbe_);
        QDialog::reject();
    }

private:
    using Status = DashboardStatus::State;
    enum class Work { Inventory, Configuration, Catalog, Transfer, Count };

    DashboardProcess *&job(Work work) { return jobs_[static_cast<size_t>(work)]; }
    bool pending(Work work) const { return jobs_[static_cast<size_t>(work)] != nullptr; }

    bool anyWork() const
    {
        for (auto *process : jobs_)
            if (process) return true;
        return false;
    }

    static void cancel(DashboardProcess *&process)
    {
        if (auto *active = std::exchange(process, nullptr)) {
            active->cancel();
            active->deleteLater();
        }
    }

    struct Review {
        QStringList arguments;
        QString fingerprint;
    };

    QString trText(const char *english, const char *vietnamese) const
    {
        return QString::fromUtf8(vietnamese_ ? vietnamese : english);
    }

    QLabel *message(const char *name)
    {
        auto *widget = label(name);
        widget->setTextFormat(Qt::PlainText);
        widget->setTextInteractionFlags(Qt::TextSelectableByMouse);
        widget->setWordWrap(true);
        return widget;
    }

    QPushButton *button(const QString &text, const char *name, bool primary = false)
    {
        auto *widget = new QPushButton(text);
        widget->setObjectName(name);
        if (primary) widget->setProperty("primary", true);
        return widget;
    }

    QVBoxLayout *page(const QString &title, QVBoxLayout **footer = nullptr, bool reserveScrollGutter = false)
    {
        auto *scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        if (reserveScrollGutter) scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        scroll->viewport()->setObjectName("dashboardViewport");
        auto *body = new QWidget;
        body->setObjectName("dashboardContent");
        auto *layout = new QVBoxLayout(body);
        layout->setContentsMargins(12, 12, 12, 8);
        scroll->setWidget(body);
        if (footer) {
            auto *surface = new QWidget;
            *footer = new QVBoxLayout(surface);
            (*footer)->setContentsMargins(0, 0, 0, 0);
            (*footer)->addWidget(scroll, 1);
            tabs_->addTab(surface, title);
        } else {
            tabs_->addTab(scroll, title);
        }
        return layout;
    }

    QFormLayout *form(QVBoxLayout *parent)
    {
        auto *layout = new QFormLayout;
        layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
        parent->addLayout(layout);
        return layout;
    }

    QLineEdit *folder(QFormLayout *parent, const QString &title, const char *name)
    {
        auto *field = new QWidget;
        auto *line = new QHBoxLayout(field);
        line->setContentsMargins(0, 0, 0, 0);
        auto *entry = new QLineEdit;
        entry->setObjectName(name);
        entry->setAccessibleName(title);
        auto *browse = button(trText("Browse…", "Duyệt…"), "storageBrowse");
        browse->setIcon(dashboardFeatureIcon(QStyle::SP_DirOpenIcon, this));
        connect(entry, &QLineEdit::textChanged, entry, &QWidget::setToolTip);
        line->addWidget(entry, 1);
        line->addWidget(browse);
        parent->addRow(title, field);
        connect(browse, &QPushButton::clicked, this, [this, title, entry] {
            const auto chosen = QFileDialog::getExistingDirectory(this, title, entry->text());
            if (!chosen.isEmpty()) entry->setText(QDir::toNativeSeparators(chosen));
        });
        return entry;
    }

    QPlainTextEdit *readout(QVBoxLayout *parent, const QString &title, const char *name)
    {
        auto *heading = label("sectionTitle");
        heading->setText(title);
        parent->addWidget(heading);
        auto *view = new QPlainTextEdit;
        view->setObjectName(name);
        view->setAccessibleName(title);
        view->setReadOnly(true);
        view->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        view->setMinimumHeight(120);
        parent->addWidget(view, 1);
        return view;
    }

    void actions(QVBoxLayout *parent, QPushButton *first, QPushButton *second)
    {
        auto *row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(first);
        row->addWidget(second);
        parent->addLayout(row);
    }

    void buildGeneral()
    {
        auto *layout = page(trText("General", "Chung"));
        auto *configuration = panel(layout);
        auto *fields = form(configuration);
        root_ = folder(fields, trText("Shared storage root", "Thư mục lưu trữ chung"), "storageRoot");
        discovery_ = folder(fields, trText("Repository discovery root", "Thư mục dò tìm kho mã"), "storageDiscovery");
        keepDashboard_ = new QCheckBox(trText("Keep Dashboard settings at the destination",
                                              "Giữ cấu hình Dashboard tại đích"));
        keepDashboard_->setObjectName("storageKeepDashboard");
        fields->addRow(keepDashboard_);
        source_ = message("storageSource");
        source_->setMinimumHeight(source_->fontMetrics().lineSpacing());
        configuration->addWidget(source_);
        generalStatus_ = new DashboardStatus("storageGeneralStatus");
        configuration->addWidget(generalStatus_);
        validate_ = button(trText("Validate", "Xác thực"), "storageValidate");
        save_ = button(trText("Save configuration", "Lưu cấu hình"), "storageSave", true);
        actions(configuration, validate_, save_);
        structure_ = readout(panel(layout), trText("Resolved directory structure", "Cấu trúc thư mục đã phân giải"), "storageStructure");
        generalStatus_->attachPlaceholder(structure_->viewport());
        layout->setStretch(1, 1);
        for (auto *field : {root_, discovery_})
            connect(field, &QLineEdit::textChanged, this, [this] {
                configuration_ = {};
                showStructure();
                generalStatus_->setStatus(Status::Idle,
                    trText("Validate changes before saving.", "Xác thực thay đổi trước khi lưu."));
                updateControls();
            });
        connect(keepDashboard_, &QCheckBox::toggled, this, [this] {
            configuration_ = {};
            updateControls();
        });
        connect(validate_, &QPushButton::clicked, this, &StorageDialog::validateConfiguration);
        connect(save_, &QPushButton::clicked, this, [this] { applyReview(configuration_, generalStatus_, true); });
    }

    void buildRepositories()
    {
        auto *layout = page(trText("Repositories", "Kho mã"), nullptr, true);
        auto *toolbar = new DashboardControlRow;
        search_ = new QLineEdit;
        search_->setObjectName("storageSearch");
        search_->setPlaceholderText(trText("Search by repository or path", "Tìm theo kho mã hoặc đường dẫn"));
        search_->setAccessibleName(search_->placeholderText());
        search_->setClearButtonEnabled(true);
        refresh_ = button(trText("Refresh", "Làm mới"), "storageInspect");
        toolbar->addWidget(search_, 1);
        toolbar->addWidget(refresh_);
        layout->addLayout(toolbar);
        table_ = new QTableWidget(0, 3);
        table_->setObjectName("storageRepositories");
        table_->setAccessibleName(trText("Repository storage usage", "Dung lượng lưu trữ theo kho mã"));
        table_->setHorizontalHeaderLabels({trText("Repository", "Kho mã"), trText("Usage", "Dung lượng"), trText("Health", "Tình trạng")});
        table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        for (int column : {1, 2}) {
            table_->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Fixed);
            table_->setColumnWidth(column, qMax(128, table_->horizontalHeader()->fontMetrics()
                .horizontalAdvance(table_->horizontalHeaderItem(column)->text()) + 44));
        }
        table_->setMinimumHeight(140);
        table_->setAlternatingRowColors(true);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        enableDashboardTableRowHover(table_);
        table_->setSelectionMode(QAbstractItemView::SingleSelection);
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->verticalHeader()->hide();
        if (preferences_) {
            auto *header = table_->horizontalHeader();
            const QString key = QStringLiteral("workspace/storageRepositoryColumns");
            header->setSectionsMovable(true);
            table_->setSortingEnabled(true);
            if (!header->restoreState(preferences_->value(key).toByteArray())) table_->sortItems(0, Qt::AscendingOrder);
            new DashboardColumns(table_, *preferences_, key + "Widths", {310, 130, 135});
            const auto save = [this, header, key] { preferences_->setValue(key, header->saveState()); };
            connect(header, &QHeaderView::sectionMoved, this, save);
            connect(header, &QHeaderView::sortIndicatorChanged, this, save);
        }
        layout->addWidget(table_, 1);
        repositoryStatus_ = new DashboardStatus("storageRepositoryStatus");
        layout->addWidget(repositoryStatus_);
        repositoryStatus_->attachPlaceholder(table_->viewport());

        auto *locations = panel(layout);
        pathType_ = new DashboardComboBox;
        pathType_->setObjectName("storagePathType");
        pathType_->setAccessibleName(trText("Repository location", "Vị trí trong kho mã"));
        locations->addWidget(pathType_);
        auto *row = new QHBoxLayout;
        repositoryPath_ = new QLineEdit;
        repositoryPath_->setObjectName("storageRepositoryPath");
        repositoryPath_->setAccessibleName(trText("Resolved path", "Đường dẫn đã phân giải"));
        repositoryPath_->setReadOnly(true);
        openPath_ = button(trText("Open folder", "Mở thư mục"), "storageOpenPath");
        openPath_->setEnabled(false);
        openPath_->setIcon(dashboardFeatureIcon(QStyle::SP_DirOpenIcon, this));
        connect(repositoryPath_, &QLineEdit::textChanged, repositoryPath_, &QWidget::setToolTip);
        row->addWidget(repositoryPath_, 1);
        row->addWidget(openPath_);
        locations->addLayout(row);
        repositoryHealth_ = new DashboardStatus("storageRepositoryHealth");
        locations->addWidget(repositoryHealth_);
        connect(refresh_, &QPushButton::clicked, this, [this] { inspect(false); });
        filter_.setSingleShot(true);
        filter_.setInterval(100);
        connect(search_, &QLineEdit::textChanged, this, [this] { filter_.start(); });
        connect(&filter_, &QTimer::timeout, this, &StorageDialog::showRepositories);
        connect(table_, &QTableWidget::currentCellChanged, this, [this] { showRepositoryPaths(); });
        connect(pathType_, &QComboBox::currentIndexChanged, this, &StorageDialog::showPath);
        connect(openPath_, &QPushButton::clicked, this, [this] { probePath(true); });
    }

    void buildLifecycle()
    {
        QVBoxLayout *footer = nullptr;
        auto *layout = page(trText("Lifecycle", "Vòng đời"), &footer);
        auto *controls = panel(layout);
        lifecycleForm_ = form(controls);
        const auto select = [this](const char *name, const QString &title) {
            auto *combo = new DashboardComboBox;
            combo->setObjectName(name);
            combo->setAccessibleName(title);
            return combo;
        };
        operation_ = select("storageOperation", trText("Operation", "Thao tác"));
        operation_->addItem(trText("Migrate", "Di chuyển"), "Migrate");
        operation_->addItem(trText("Archive", "Lưu trữ"), "Archive");
        operation_->addItem(trText("Restore", "Khôi phục"), "Restore");
        operation_->addItem(trText("Cleanup interrupted copy", "Dọn bản sao gián đoạn"), "Cleanup");
        owner_ = select("storageLifecycleRepository", trText("Repository worktree", "Worktree của kho mã"));
        area_ = select("storageArea", trText("Data type", "Loại dữ liệu"));
        area_->addItem(trText("Repository checkpoints", "Điểm lưu của kho mã"), "checkpoints");
        area_->addItem(trText("Shared checkpoints", "Điểm lưu dùng chung"), "shared");
        area_->addItem(trText("Build output and evidence", "Bản dựng và bằng chứng"), "artifacts");
        for (auto *combo : {operation_, owner_, area_})
            lifecycleForm_->addRow(combo->accessibleName(), combo);

        item_ = select("storageItem", trText("Storage item", "Mục lưu trữ"));
        item_->setPlaceholderText(trText("Select an item", "Chọn một mục"));
        auto *listing = new QWidget;
        auto *row = new DashboardControlRow(listing);
        row->setContentsMargins(0, 0, 0, 0);
        reload_ = button(trText("Reload list", "Tải lại"), "storageReloadItems");
        more_ = button(trText("Load more", "Tải thêm"), "storageMoreItems");
        auto moreSize = more_->sizePolicy();
        moreSize.setRetainSizeWhenHidden(true);
        more_->setSizePolicy(moreSize);
        row->addWidget(item_, 1);
        row->addWidget(reload_);
        row->addWidget(more_);
        lifecycleForm_->addRow(item_->accessibleName(), listing);
        target_ = folder(lifecycleForm_, trText("Destination root", "Thư mục đích"), "storageDestination");
        catalogStatus_ = new DashboardStatus("storageCatalogStatus");
        controls->addWidget(catalogStatus_);

        auto *review = panel(layout);
        transferDetails_ = readout(review, trText("Operation preview", "Xem trước thao tác"), "storageDetails");
        lifecycleStatus_ = new DashboardStatus("storageLifecycleStatus");
        catalogStatus_->attachPlaceholder(transferDetails_->viewport());
        lifecycleStatus_->attachPlaceholder(transferDetails_->viewport());
        footer->addWidget(lifecycleStatus_);
        preview_ = button(trText("Preview", "Xem trước"), "storagePreview");
        apply_ = button(trText("Confirm operation", "Xác nhận thao tác"), "storageApply", true);
        actions(footer, preview_, apply_);
        layout->setStretch(1, 1);

        for (auto *combo : {operation_, owner_, area_})
            connect(combo, &QComboBox::currentIndexChanged, this, [this] {
                if (mutating_) return;
                cancel(job(Work::Catalog));
                cancel(job(Work::Transfer));
                clearCatalog();
                loadVisibleCatalog();
            });
        connect(item_, &QComboBox::currentIndexChanged, this, &StorageDialog::clearTransfer);
        connect(target_, &QLineEdit::textChanged, this, &StorageDialog::clearTransfer);
        connect(reload_, &QPushButton::clicked, this, [this] { clearCatalog(); loadVisibleCatalog(); });
        connect(more_, &QPushButton::clicked, this, [this] { loadItems(nextOffset_); });
        connect(preview_, &QPushButton::clicked, this, &StorageDialog::previewOperation);
        connect(apply_, &QPushButton::clicked, this, [this] { applyReview(transfer_, lifecycleStatus_, false); });
        clearCatalog();
    }

    QStringList command(const QString &action, const QString &checkout = {}) const
    {
        return {"-Repository", checkout.isEmpty() ? connection_.repository : checkout, "-Action", action};
    }

    QString operation() const { return operation_->currentData().toString(); }

    bool overridden() const
    {
        return inventory_.value("source").toString().startsWith("CIRNET_");
    }

    QString size(qint64 bytes) const
    {
        return QLocale(vietnamese_ ? QLocale::Vietnamese : QLocale::English).formattedDataSize(bytes);
    }

    void inspect(bool syncDraft)
    {
        if (pending(Work::Inventory) || pending(Work::Catalog) || pending(Work::Transfer) || mutating_) return;
        syncDraft |= inventory_.isEmpty();
        syncInspect_ = syncDraft;
        if (tabs_->currentIndex() == 2 && item_->count() == 0)
            catalogStatus_->setStatus(Status::Loading,
                trText("Discovering repositories…", "Đang dò tìm kho mã…"), transferDetails_->document()->isEmpty());
        submit(Work::Inventory, command("Inspect"), repositoryStatus_,
               trText("Discovering repositories…", "Đang dò tìm kho mã…"), table_->rowCount() == 0,
               [this, syncDraft](const QJsonObject &result) {
            if (syncDraft || inventory_.value("root") != result.value("root") || inventory_.value("source") != result.value("source"))
                configuration_ = {};
            inventory_ = result;
            const auto source = result.value("source").toString();
            const auto name = source == "profile" ? trText("Saved profile", "Hồ sơ đã lưu") :
                source == "defaults" ? trText("Local defaults", "Đường dẫn cục bộ mặc định") : source;
            source_->setText(trText("Effective source", "Nguồn cấu hình hiệu lực") + "  ·  " + name);
            if (syncDraft) {
                const QSignalBlocker rootBlock(root_), discoveryBlock(discovery_);
                root_->setText(QDir::toNativeSeparators(result.value("root").toString()));
                discovery_->setText(QDir::toNativeSeparators(result.value("discovery").toString()));
                for (auto *entry : {root_, discovery_}) {
                    entry->setToolTip(entry->text());
                    entry->setCursorPosition(0);
                }
                generalStatus_->setStatus(Status::Success, overridden()
                    ? trText("An environment override controls the root. The profile is read-only here.",
                             "Biến môi trường xác định thư mục hiệu lực. Hồ sơ tại đây chỉ đọc.")
                    : trText("Validate a shared root before saving.", "Xác thực thư mục chung trước khi lưu."));
                const auto issue = result.value("dashboardIssue").toString();
                if (!issue.isEmpty()) generalStatus_->setStatus(Status::Error, issue);
            }
            showStructure();
            checkedPath_.clear();
            showRepositories();
            const QSignalBlocker ownerBlock(owner_);
            const auto previous = owner_->currentData().toString();
            owner_->clear();
            int selected = 0;
            for (const auto &value : result.value("repositories").toArray()) {
                const auto repo = value.toObject();
                const auto worktrees = repo.value("worktrees").toArray();
                for (const auto &worktree : worktrees) {
                    const auto path = worktree.toString();
                    auto name = repo.value("id").toString();
                    if (worktrees.size() > 1) name += "  ·  " + QFileInfo(path).fileName();
                    owner_->addItem(name, path);
                    owner_->setItemData(owner_->count() - 1, path, Qt::ToolTipRole);
                    if (QDir::fromNativeSeparators(path).compare(QDir::fromNativeSeparators(connection_.repository), pathCase) == 0)
                        selected = owner_->count() - 1;
                }
            }
            owner_->setCurrentIndex(owner_->findData(previous) >= 0 ? owner_->findData(previous) : selected);
            clearCatalog();
        }, false, syncDraft ? generalStatus_ : nullptr);
    }

    void showStructure()
    {
        QStringList paths;
        for (const auto &[key, title] : QList<std::pair<QString, QString>>{
                {"checkpointsRoot", trText("Repository checkpoints", "Điểm lưu của kho mã")},
                {"shared", trText("Shared checkpoints", "Điểm lưu dùng chung")},
                {"artifactsRoot", trText("Build output and verification", "Bản dựng và kiểm chứng")},
                {"sharedBuildsRoot", trText("Shared builds and verification", "Bản dựng và kiểm chứng dùng chung")},
                {"dashboardSettings", trText("Dashboard settings", "Cấu hình Dashboard")},
                {"archiveRoot", trText("Archives", "Bản lưu")},
                {"stagingRoot", trText("Interrupted staging", "Bản sao tạm")}}) {
            const auto path = inventory_.value(key).toString();
            if (!path.isEmpty()) paths << title + "\n" + QDir::toNativeSeparators(path);
        }
        structure_->setPlainText(paths.isEmpty()
            ? trText("Configure a shared root to resolve these paths.", "Cấu hình thư mục chung để phân giải các đường dẫn.")
            : paths.join("\n\n"));
    }

    void validateConfiguration()
    {
        if (pending(Work::Configuration) || mutating_ || (pending(Work::Inventory) && syncInspect_)) return;
        if (preferences_) preferences_->sync();
        auto args = command("Configure");
        args << "-Root" << root_->text().trimmed();
        const auto discovery = discovery_->text().trimmed();
        args << "-DiscoveryRoot" << (discovery.isEmpty() ? QFileInfo(connection_.repository).absolutePath() : discovery);
        if (keepDashboard_->isChecked()) args << "-KeepDashboardSettings";
        configuration_ = {};
        submit(Work::Configuration, args, generalStatus_,
               trText("Validating configuration…", "Đang xác thực cấu hình…"), structure_->document()->isEmpty(),
               [this, args](const QJsonObject &result) {
            configuration_ = {args, result.value("fingerprint").toString()};
            if (configuration_.fingerprint.isEmpty()) {
                generalStatus_->setStatus(Status::Error,
                    trText("Storage returned no validation receipt.", "Lưu trữ không trả về biên nhận xác thực."));
                return;
            }
            QStringList paths;
            const auto plan = result.value("plan").toObject();
            const auto transfer = plan.value("dashboard").toObject();
            for (const auto &path : plan.value("affected").toArray()) paths << QDir::toNativeSeparators(path.toString());
            if (transfer.value("decision") == "copy") {
                paths << trText("Copy Dashboard preferences from", "Sao chép tùy chọn Dashboard từ")
                    + "\n" + QDir::toNativeSeparators(transfer.value("source").toString());
            }
            if (plan.value("repairProfile").toBool() || plan.value("repairStorage").toBool())
                paths << trText("Repair damaged configuration and retain a backup.",
                                "Sửa cấu hình bị hỏng và giữ lại bản sao lưu.");
            structure_->setPlainText(paths.join("\n\n"));
            if (plan.value("integrity") == "CONFLICT") {
                configuration_ = {};
                generalStatus_->setStatus(Status::Error,
                    trText("Dashboard settings differ. Choose an empty root or select Keep Dashboard settings at the destination, then validate again.",
                           "Cấu hình Dashboard khác nhau. Chọn thư mục trống hoặc chọn Giữ cấu hình Dashboard tại đích, rồi xác thực lại."));
                return;
            }
            generalStatus_->setStatus(Status::Success, trText("Validated. Review the paths before saving.",
                                           "Đã xác thực. Kiểm tra các đường dẫn trước khi lưu."));
        });
    }

    void showRepositories()
    {
        filter_.stop();
        const auto term = QDir::fromNativeSeparators(search_->text().trimmed());
        const auto *current = table_->item(table_->currentRow(), 0);
        const auto selectedPath = current ? current->data(Qt::UserRole).toJsonObject().value("checkout").toString() : QString{};
        const int scroll = table_->verticalScrollBar()->value();
        const QSignalBlocker blocker(table_);
        table_->setUpdatesEnabled(false);
        const bool sorted = table_->isSortingEnabled();
        table_->setSortingEnabled(false);
        int count = 0;
        const auto repositories = inventory_.value("repositories").toArray();
        for (const auto &value : repositories) {
            const auto repo = value.toObject();
            const auto id = repo.value("id").toString();
            const auto path = QDir::fromNativeSeparators(repo.value("checkout").toString());
            if (!id.contains(term, Qt::CaseInsensitive) && !path.contains(term, Qt::CaseInsensitive)) continue;
            const int index = count++;
            if (index == table_->rowCount()) {
                table_->insertRow(index);
                table_->setItem(index, 0, new QTableWidgetItem);
                table_->setItem(index, 1, new StorageUsageItem);
                table_->setItem(index, 2, new QTableWidgetItem);
            }
            const auto health = repo.value("health").toString();
            const auto measured = repo.value("bytes").isDouble();
            auto *name = table_->item(index, 0);
            name->setText(id);
            name->setData(Qt::UserRole, repo);
            name->setToolTip(QDir::toNativeSeparators(path));
            auto *usage = table_->item(index, 1);
            usage->setText(measured ? size(repo.value("bytes").toInteger()) : QStringLiteral("—"));
            usage->setData(Qt::UserRole, repo.value("bytes").toInteger(-1));
            auto *state = table_->item(index, 2);
            state->setText(health == "PASS" ? trText("Ready", "Sẵn sàng")
                : health == "BLOCKED" ? (measured ? trText("Partial", "Một phần") : trText("Blocked", "Bị chặn"))
                : trText("Local defaults", "Mặc định"));
            state->setToolTip(repo.value("reason").toString());
        }
        table_->setRowCount(count);
        table_->setSortingEnabled(sorted);
        int selected = 0;
        const auto preferred = selectedPath.isEmpty() ? connection_.repository : selectedPath;
        for (int index = 0; index < count; ++index) {
            const auto path = table_->item(index, 0)->data(Qt::UserRole).toJsonObject().value("checkout").toString();
            if (QDir::fromNativeSeparators(path).compare(QDir::fromNativeSeparators(preferred), pathCase) == 0) {
                selected = index;
                break;
            }
        }
        if (count) table_->selectRow(selected);
        table_->verticalScrollBar()->setValue(scroll);
        table_->setUpdatesEnabled(true);
        showRepositoryPaths();
        if (!inventory_.isEmpty() && !pending(Work::Inventory)) {
            repositoryStatus_->setStatus(table_->rowCount() ? Status::Success : Status::Empty, table_->rowCount()
                ? trText("%1 of %2 repositories", "%1 trên %2 kho mã").arg(table_->rowCount()).arg(repositories.size())
                : term.isEmpty() ? trText("No eligible repositories found.", "Không tìm thấy kho mã hợp lệ.")
                : trText("No repositories match the search.", "Không có kho mã khớp từ khóa."));
        }
    }

    void showRepositoryPaths()
    {
        const auto index = table_->currentRow();
        const auto *row = table_->item(index, 0);
        const auto selected = row ? row->data(Qt::UserRole).toJsonObject() : QJsonObject{};
        const QSignalBlocker blocker(pathType_);
        pathType_->clear();
        for (const auto &[key, title] : QList<std::pair<QString, QString>>{
                {"checkout", trText("Worktree", "Thư mục làm việc")},
                {"checkpoints", trText("Checkpoints", "Điểm lưu")},
                {"artifacts", trText("Build output", "Bản dựng")},
                {"verification", trText("Testing and Benchmark evidence", "Bằng chứng Kiểm thử và Đo kiểm")},
                {"legacyArtifacts", trText("Historical build output", "Bản dựng lịch sử")}}) {
            const auto path = selected.value(key).toString();
            if (!path.isEmpty()) pathType_->addItem(title, path);
        }
        pathReason_ = selected.value("reason").toString();
        showPath();
    }

    void showPath()
    {
        repositoryPath_->setText(QDir::toNativeSeparators(pathType_->currentData().toString()));
        probePath(false);
    }

    void probePath(bool open)
    {
        if (open && pathProbe_) return;
        const auto path = QDir::fromNativeSeparators(repositoryPath_->text());
        if (!open && !path.isEmpty() && checkedPath_ == path) return;
        cancel(pathProbe_);
        openPath_->setEnabled(false);
        checkedPath_ = path;
        if (path.isEmpty()) {
            repositoryHealth_->setStatus(Status::Idle, pathReason_);
            return;
        }
        DashboardCommand request;
        request.timeoutMs = 5000;
        request.loading = DashboardLoad::Background;
        request.preflight = [path, missing = trText("This location has no accessible folder yet.",
                                                    "Vị trí này chưa có thư mục có thể mở.")] {
            const auto canonical = canonicalDirectory(path);
            return !canonical.isEmpty() && QDir::cleanPath(path).compare(canonical, pathCase) == 0
                ? QString{} : missing;
        };
        repositoryHealth_->setStatus(Status::Loading, trText("Checking folder…", "Đang kiểm tra thư mục…"));
        pathProbe_ = new DashboardProcess(std::move(request), this);
        connect(pathProbe_, &DashboardProcess::completed, this, [this, path, open](const DashboardCommandResult &reply) {
            std::exchange(pathProbe_, nullptr)->deleteLater();
            const bool available = reply.failure == DashboardCommandResult::Failure::None;
            openPath_->setEnabled(available);
            if (!available) {
                repositoryHealth_->setStatus(reply.failure == DashboardCommandResult::Failure::Preflight ? Status::Empty : Status::Error,
                    reply.detail.isEmpty() ? trText("Folder check timed out.", "Kiểm tra thư mục quá thời gian.") : reply.detail);
            } else if (open && !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
                repositoryHealth_->setStatus(Status::Error, trText("The folder could not be opened.", "Không thể mở thư mục."));
            } else {
                repositoryHealth_->setStatus(Status::Success, pathReason_);
            }
            openPath_->setToolTip(available ? QString{} : repositoryHealth_->text());
        });
    }

    void clearTransfer()
    {
        transfer_ = {};
        transferDetails_->clear();
        lifecycleStatus_->setStatus(Status::Idle,
            trText("Select an item and preview the operation.", "Chọn một mục và xem trước thao tác."));
        updateControls();
    }

    void clearCatalog()
    {
        catalogLoaded_ = false;
        nextOffset_ = -1;
        const QSignalBlocker blocker(item_);
        item_->clear();
        const auto action = operation();
        lifecycleForm_->setRowVisible(owner_, action != "Cleanup");
        lifecycleForm_->setRowVisible(area_, action != "Cleanup");
        lifecycleForm_->setRowVisible(target_->parentWidget(), action == "Migrate" || action == "Restore");
        target_->setPlaceholderText(action == "Restore" ? trText("Current root when blank", "Để trống để dùng thư mục hiện tại") : QString{});
        catalogStatus_->setStatus(Status::Idle, {});
        clearTransfer();
    }

    void loadVisibleCatalog()
    {
        if (closing_ || tabs_->currentIndex() != 2 || catalogLoaded_ || pending(Work::Catalog) || pending(Work::Transfer)) return;
        if (pending(Work::Inventory)) {
            if (!item_->count())
                catalogStatus_->setStatus(Status::Loading,
                    trText("Discovering repositories…", "Đang dò tìm kho mã…"), transferDetails_->document()->isEmpty());
            return;
        }
        if (inventoryFailed_ && inventory_.isEmpty()) {
            catalogStatus_->setStatus(Status::Error,
                trText("Storage could not be read. Refresh Repositories to retry.",
                       "Không thể đọc lưu trữ. Hãy làm mới tab Kho mã để thử lại."));
            return;
        }
        if (inventory_.value("root").toString().isEmpty()) {
            catalogStatus_->setStatus(Status::Empty, trText("Configure the shared root on General to list items.",
                                          "Cấu hình thư mục chung ở tab Chung để xem danh sách."));
            return;
        }
        loadItems(0);
    }

    void loadItems(int offset)
    {
        if (offset < 0 || mutating_ || pending(Work::Inventory) || pending(Work::Catalog) || pending(Work::Transfer)) return;
        const auto action = operation();
        if (action != "Cleanup" && owner_->currentIndex() < 0) {
            catalogStatus_->setStatus(Status::Empty, trText("No eligible repositories found.", "Không tìm thấy kho mã hợp lệ."));
            return;
        }
        auto args = command("List", action == "Cleanup" ? QString{} : owner_->currentData().toString());
        args << "-Operation" << action << "-Area" << area_->currentData().toString() << "-Offset" << QString::number(offset);
        catalogLoaded_ = true; // Failed reads are retried through Reload, never in a loop.
        submit(Work::Catalog, args, catalogStatus_,
               trText("Loading storage items…", "Đang tải mục lưu trữ…"), item_->count() == 0,
               [this, offset](const QJsonObject &result) {
            if (result.value("root") != inventory_.value("root")) {
                catalogStatus_->setStatus(Status::Error, trText("The storage root changed. Refresh Repositories.",
                                               "Thư mục lưu trữ đã đổi. Hãy làm mới tab Kho mã."));
                clearTransfer();
                return;
            }
            const QSignalBlocker blocker(item_);
            for (const auto &value : result.value("items").toArray()) {
                const auto item = value.toObject();
                const auto id = item.value("id").toString();
                const auto selection = item.value("selection").toString(id);
                const auto nameSpace = item.value("namespace").toString();
                item_->addItem(nameSpace.isEmpty() ? id : nameSpace + " / " + id, selection);
                item_->setItemData(item_->count() - 1, QDir::toNativeSeparators(item.value("path").toString()), Qt::ToolTipRole);
            }
            if (offset == 0) item_->setCurrentIndex(-1);
            nextOffset_ = result.value("nextOffset").toInt(-1);
            auto status = item_->count() ? trText("%1 available items", "%1 mục có thể chọn").arg(item_->count())
                : trText("No eligible items for this operation.", "Không có mục hợp lệ cho thao tác này.");
            if (result.value("partial").toBool() || result.value("excluded").toInt())
                status += trText(" · Some entries could not be listed.", " · Một số mục không thể liệt kê.");
            catalogStatus_->setStatus(item_->count() ? Status::Success : Status::Empty, status);
        });
    }

    void previewOperation()
    {
        if (mutating_ || pending(Work::Inventory) || pending(Work::Catalog) || pending(Work::Transfer)) return;
        const auto action = operation();
        auto args = command(action, action == "Cleanup" ? QString{} : owner_->currentData().toString());
        args << "-Item" << item_->currentData().toString();
        if (action != "Cleanup") args << "-Area" << area_->currentData().toString();
        if ((action == "Migrate" || action == "Restore") && !target_->text().trimmed().isEmpty())
            args << "-TargetRoot" << target_->text().trimmed();
        clearTransfer();
        auto listedPath = QDir::fromNativeSeparators(item_->currentData(Qt::ToolTipRole).toString());
        if (action == "Restore") listedPath = QDir(listedPath).filePath("payload");
        submit(Work::Transfer, args, lifecycleStatus_,
               trText("Preparing operation preview…", "Đang chuẩn bị bản xem trước…"), true,
               [this, args, listedPath](const QJsonObject &result) {
            const auto plan = result.value("plan").toObject();
            if (QDir::fromNativeSeparators(plan.value("source").toString()).compare(listedPath, pathCase) != 0) {
                lifecycleStatus_->setStatus(Status::Error, trText("The source location changed. Reload the item list.",
                                                 "Vị trí nguồn đã đổi. Hãy tải lại danh sách."));
                return;
            }
            transfer_ = {args, result.value("fingerprint").toString()};
            if (transfer_.fingerprint.isEmpty()) {
                lifecycleStatus_->setStatus(Status::Error,
                    trText("Storage returned no preview receipt.", "Lưu trữ không trả về biên nhận xem trước."));
                return;
            }
            QStringList preview{trText("Integrity passed", "Kiểm tra toàn vẹn đạt"),
                                trText("Source", "Nguồn") + "\n" + QDir::toNativeSeparators(plan.value("source").toString())};
            const auto destination = plan.value("destination").toString();
            if (!destination.isEmpty())
                preview << trText("Destination", "Đích") + "\n" + QDir::toNativeSeparators(destination);
            preview << trText("Affected data", "Dữ liệu bị tác động") + "  ·  " + size(plan.value("bytes").toInteger())
                + trText("  ·  %1 entries", "  ·  %1 mục").arg(plan.value("entries").toInteger());
            const auto dependencies = plan.value("dependencies").toArray();
            if (!dependencies.isEmpty()) {
                preview << trText("Dependencies and retained references", "Phụ thuộc và tham chiếu được giữ");
                for (const auto &value : dependencies) preview << value.toString();
            }
            preview << "SHA-256  " + plan.value("sha256").toString();
            transferDetails_->setPlainText(preview.join("\n\n"));
            lifecycleStatus_->setStatus(Status::Success,
                trText("Review the preview before confirming.", "Kiểm tra bản xem trước trước khi xác nhận."));
        });
    }

    void applyReview(const Review &review, DashboardStatus *status, bool configuring)
    {
        if (review.fingerprint.isEmpty() || anyWork()) return;
        if (configuring && canConfigure_ && !canConfigure_()) {
            status->setStatus(Status::Error,
                trText("Finish the active verification before switching roots.",
                       "Hoàn tất lượt kiểm chứng đang chạy trước khi đổi thư mục."));
            return;
        }
        const auto approved = review;
        QMessageBox confirm(QMessageBox::Question, windowTitle(),
            configuring ? (applyConfiguration_ ? trText("Save this validated configuration and reopen the Dashboard?",
                                                         "Lưu cấu hình đã xác thực và mở lại Dashboard?")
                : trText("Save this validated configuration for all eligible repositories?",
                         "Lưu cấu hình đã xác thực cho tất cả kho mã hợp lệ?"))
                        : trText("Apply the operation to the paths in the reviewed preview?",
                                 "Áp dụng thao tác cho các đường dẫn trong bản xem trước?"),
            QMessageBox::Yes | QMessageBox::No, this);
        confirm.setObjectName("storageConfirmation");
        confirm.button(QMessageBox::Yes)->setText(trText("Confirm", "Xác nhận"));
        confirm.button(QMessageBox::No)->setText(trText("Cancel", "Hủy"));
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec() != QMessageBox::Yes || anyWork() || review.fingerprint != approved.fingerprint) return;
        if (configuring && canConfigure_ && !canConfigure_()) {
            status->setStatus(Status::Error,
                trText("Finish the active verification before switching roots.",
                       "Hoàn tất lượt kiểm chứng đang chạy trước khi đổi thư mục."));
            return;
        }
        auto args = approved.arguments;
        args << "-ConfirmChange" << "-ExpectedPreview" << approved.fingerprint;
        if (configuring && applyConfiguration_) {
            if (!applyConfiguration_(args))
                status->setStatus(Status::Error, trText("Dashboard settings could not be flushed.",
                                                       "Không thể ghi cấu hình Dashboard."));
            return;
        }
        if (configuring) configuration_ = {};
        else transfer_ = {};
        submit(configuring ? Work::Configuration : Work::Transfer, args, status,
               configuring ? trText("Saving storage configuration…", "Đang lưu cấu hình lưu trữ…")
                           : trText("Applying confirmed operation…", "Đang áp dụng thao tác đã xác nhận…"),
               false, [this, status, configuring](const QJsonObject &) {
            if (configuring) {
                status->setStatus(Status::Success, trText("Configuration saved.", "Đã lưu cấu hình."));
                if (configurationChanged_) configurationChanged_();
                inspect(true);
            } else {
                clearCatalog();
                status->setStatus(Status::Success, trText("Operation completed.", "Đã hoàn tất thao tác."));
            }
        }, true);
    }

    void updateControls()
    {
        if (!preview_) return;
        const bool scanning = pending(Work::Inventory);
        const bool listing = pending(Work::Catalog);
        const bool transferring = pending(Work::Transfer);
        const bool hasInventory = !inventory_.value("root").toString().isEmpty();
        const bool editable = !pending(Work::Configuration) && !(scanning && syncInspect_) && !overridden();
        const bool lifecycleInputs = !mutating_ && !listing && !transferring;
        const bool lifecycleAction = lifecycleInputs && !scanning && hasInventory;
        root_->parentWidget()->setEnabled(editable);
        discovery_->parentWidget()->setEnabled(editable);
        keepDashboard_->setEnabled(editable);
        validate_->setEnabled(editable && !mutating_ && !root_->text().trimmed().isEmpty());
        save_->setEnabled(editable && !anyWork() && !configuration_.fingerprint.isEmpty());
        refresh_->setEnabled(!scanning && !listing && !transferring && !mutating_);
        operation_->setEnabled(lifecycleInputs);
        owner_->setEnabled(lifecycleInputs && !scanning && owner_->count() > 0);
        area_->setEnabled(lifecycleInputs);
        item_->setEnabled(lifecycleAction && item_->count());
        target_->parentWidget()->setEnabled(!mutating_ && !transferring);
        reload_->setEnabled(lifecycleAction && (operation() == "Cleanup" || owner_->count() > 0));
        more_->setVisible(nextOffset_ >= 0);
        more_->setEnabled(lifecycleAction && nextOffset_ >= 0);
        preview_->setEnabled(lifecycleAction && !item_->currentData().toString().isEmpty()
            && (operation() != "Migrate" || !target_->text().trimmed().isEmpty()));
        apply_->setEnabled(lifecycleAction && !anyWork() && !transfer_.fingerprint.isEmpty());
        if (close_) close_->setEnabled(!mutating_);
    }

    void submit(Work work, const QStringList &args, DashboardStatus *status, const QString &loading, bool placeholder,
                std::function<void(const QJsonObject &)> complete, bool mutation = false, DashboardStatus *also = nullptr)
    {
        if (closing_ || pending(work) || mutating_) return;
        const auto workspace = connection_.installed ? QDir::cleanPath(QCoreApplication::applicationDirPath() + "/..")
                                                      : connection_.repository;
        const auto script = storageScript_.isEmpty() ? QDir(workspace).filePath("scripts/continuity/storage.ps1") : storageScript_;
        DashboardCommand request;
        request.program = connection_.shell;
        request.directory = workspace;
        request.arguments = QStringList{"-NoProfile", "-NonInteractive", "-File", script} + args;
        request.preflight = [connection = connection_, script, workspace,
                             missing = trText("A trusted workspace and the Storage CLI are required.",
                                              "Cần không gian làm việc tin cậy và CLI lưu trữ.")] {
            return localFile(connection.shell, true) && worktreeRoot(connection.repository) && localFile(script)
                && (!connection.installed || QFileInfo(QDir(workspace).filePath("operational.json")).isFile())
                ? QString{} : missing;
        };
        request.timeoutMs = mutation ? 180000 : work == Work::Configuration ? 60000 : 120000;
        request.outputLimit = 512 * 1024;
        request.parseJson = true;
        request.loading = DashboardLoad::Background;
        request.interactive = true;
        if (mutation) request.mutationKey = "storage";
        mutating_ = mutation;
        status->setStatus(Status::Loading, loading, placeholder);
        if (also) also->setStatus(Status::Loading, trText("Checking storage…", "Đang kiểm tra lưu trữ…"),
                                  structure_->document()->isEmpty());
        job(work) = new DashboardProcess(std::move(request), this);
        updateControls();
        connect(job(work), &DashboardProcess::completed, this,
                [this, work, status, also, mutation, complete = std::move(complete)](const DashboardCommandResult &reply) {
            std::exchange(job(work), nullptr)->deleteLater();
            if (mutation) mutating_ = false;
            const bool success = reply.failure == DashboardCommandResult::Failure::None
                && reply.exitCode == 0 && reply.json.value("status") == "PASS" && reply.json.value("result").isObject();
            if (work == Work::Inventory) inventoryFailed_ = !success;
            if (success) {
                complete(reply.json.value("result").toObject());
            } else {
                const auto reason = reply.json.value("reason").toString();
                QString failure = trText("Storage request failed.", "Yêu cầu lưu trữ thất bại.");
                if (reply.failure == DashboardCommandResult::Failure::TimedOut)
                    failure = trText("Storage request timed out. ", "Yêu cầu lưu trữ quá thời gian. ")
                        + (mutation ? trText("Refresh and review the result before retrying.", "Làm mới và kiểm tra kết quả trước khi thử lại.")
                                    : trText("Try again when storage is available.", "Thử lại khi có thể truy cập lưu trữ."));
                else if (reply.failure == DashboardCommandResult::Failure::Preflight)
                    failure = reply.detail;
                else if (!reason.isEmpty())
                    failure = trText("Blocked · ", "Bị chặn · ") + reason;
                status->setStatus(Status::Error, failure);
                if (also) also->setStatus(Status::Error, failure);
                if (work == Work::Inventory && catalogStatus_->property("statusState").toString() == "loading")
                    catalogStatus_->setStatus(Status::Error, failure);
            }
            updateControls();
            loadVisibleCatalog();
        });
    }

    DashboardConnection connection_;
    bool vietnamese_;
    std::function<bool()> canConfigure_;
    std::function<void()> configurationChanged_;
    std::function<bool(const QStringList &)> applyConfiguration_;
    QString storageScript_;
    QSettings *preferences_;
    QTabWidget *tabs_ = nullptr;
    QLineEdit *root_ = nullptr, *discovery_ = nullptr, *search_ = nullptr, *repositoryPath_ = nullptr, *target_ = nullptr;
    QLabel *source_ = nullptr;
    QCheckBox *keepDashboard_ = nullptr;
    DashboardStatus *generalStatus_ = nullptr, *repositoryStatus_ = nullptr, *repositoryHealth_ = nullptr;
    DashboardStatus *catalogStatus_ = nullptr, *lifecycleStatus_ = nullptr;
    QPlainTextEdit *structure_ = nullptr, *transferDetails_ = nullptr;
    QTableWidget *table_ = nullptr;
    QComboBox *pathType_ = nullptr, *operation_ = nullptr, *owner_ = nullptr, *area_ = nullptr, *item_ = nullptr;
    QFormLayout *lifecycleForm_ = nullptr;
    QPushButton *validate_ = nullptr, *save_ = nullptr, *refresh_ = nullptr, *openPath_ = nullptr;
    QPushButton *reload_ = nullptr, *more_ = nullptr, *preview_ = nullptr, *apply_ = nullptr, *close_ = nullptr;
    std::array<DashboardProcess *, static_cast<size_t>(Work::Count)> jobs_{};
    DashboardProcess *pathProbe_ = nullptr;
    QJsonObject inventory_;
    QTimer filter_;
    Review configuration_, transfer_;
    QString pathReason_, checkedPath_;
    bool closing_ = false;
    bool syncInspect_ = false;
    bool inventoryFailed_ = false;
    bool mutating_ = false;
    bool catalogLoaded_ = false;
    int nextOffset_ = -1;
};
}

void DashboardSettings::openStorage()
{
    auto *dialog = new StorageDialog(appliedConnection_, vietnamese_, connectionChangeAllowed,
        [this] { emit connectionSaved(appliedConnection_); }, storageConfigurationHandler, storageScript, tablePreferences_, this);
    dialog->open();
}
