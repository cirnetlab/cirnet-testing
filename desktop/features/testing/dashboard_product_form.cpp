#include "product_form.h"
#include "dashboard_product_form.h"
void Testing::ProductForm::build(QWidget *editor)
{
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
    auto *editorLayout = new QVBoxLayout(editor);
    editorLayout->setContentsMargins(0, 11, 0, 0);
    profileStatus = note("productProfileStatus");
    auto *recommendations = new DashboardControlRow;
    suggestionTitle = heading("suggestionTitle");
    suggestionTitle->setWordWrap(false);
    recommendations->addWidget(suggestionTitle);
    suggestions = new DashboardComboBox;
    suggestions->setObjectName("repositoryWorkloadSuggestions");
    recommendations->addWidget(suggestions, 1);
    applySuggestion = action(recommendations, "useRepositoryWorkload");
    editorLayout->addLayout(recommendations);
    auto *split = new DashboardTools::AdaptiveSplit("profileEditorSplit", 850);

    auto *formPage = new QWidget;
    auto *left = new QVBoxLayout(formPage);
    left->setContentsMargins(8, 8, 8, 8);
    configureTitle = heading("configureTitle");
    left->addWidget(configureTitle);
    auto *form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    checkList = new DashboardComboBox;
    checkList->setObjectName("profileCheckList");
    listLabel = new QLabel;
    listLabel->setBuddy(checkList);
    form->addRow(listLabel, checkList);
    adapter = new DashboardComboBox;
    adapter->setObjectName("productProfileAdapter");
    adapterLabel = new QLabel;
    adapterLabel->setBuddy(adapter);
    form->addRow(adapterLabel, adapter);
    id = input(form, &idLabel, "productProfileCheckId", nullptr, nullptr);
    selector = new DashboardComboBox;
    selector->setEditable(true);
    selector->setObjectName("productProfileSelector");
    selectorLabel = new QLabel;
    selectorLabel->setBuddy(selector);
    form->addRow(selectorLabel, selector);
    left->addLayout(form);
    advanced = new DashboardDisclosure("profileAdvanced");
    left->addWidget(advanced);
    auto *extra = new QWidget;
    auto *pathsForm = new QFormLayout(extra);
    pathsForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    pathsForm->setContentsMargins(0, 0, 0, 0);
    executable = input(pathsForm, &executableLabel, "productProfileExecutable", &exeBrowse, "productProfileExecutableBrowse");
    guide = input(pathsForm, &guideLabel, "productProfileOwnerGuide", &guideBrowse, "productProfileOwnerGuideBrowse");
    dependencies = input(pathsForm, &dependencyLabel, "productProfileDependencyRoot", &dependencyBrowse, "productProfileDependencyBrowse");
    browsers = input(pathsForm, &browserLabel, "productProfileBrowserRoot", &browserBrowse, "productProfileBrowserBrowse");
    left->addWidget(extra);
    advanced->setContent(extra);
    auto *edit = new DashboardControlRow;
    update = action(edit, "productProfileStoreCheck");
    remove = action(edit, "productProfileRemoveCheck");
    discard = action(edit, "discardCheckChanges");
    left->addLayout(edit);
    left->addStretch(1);
    auto *loadbar = new DashboardControlRow;
    load = action(loadbar, "productProfileLoad");
    validate = action(loadbar, "productProfileValidate");
    preview = action(loadbar, "productProfilePreview");
    save = action(loadbar, "productProfileSave");
    auto *outputPage = new QFrame;
    outputPage->setProperty("dashboardSurface", true);
    auto *right = new QVBoxLayout(outputPage);
    right->setContentsMargins(12, 8, 8, 8);
    reviewTitle = heading("reviewTitle");
    right->addWidget(reviewTitle);
    right->addWidget(profileStatus);
    review = note("profileReview");
    review->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    review->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    right->addWidget(scroll(review), 1);
    profileRaw = new DashboardDisclosure("profileRaw");
    right->addWidget(profileRaw);
    previewText = new DashboardCodeView;
    previewText->setObjectName("productProfileResult");
    previewText->setReadOnly(true);
    right->addWidget(previewText, 1);
    profileRaw->setContent(previewText);
    auto *profileForm = scroll(formPage);
    profileForm->setProperty("dashboardSurface", true);
    split->addWidget(profileForm);
    split->addWidget(outputPage);
    split->setSizes({565, 435});
    editorLayout->addWidget(split, 1);
    editorLayout->addLayout(loadbar);
}

namespace {
QString profileStorage(const DashboardConnection &connection)
{
    const QString storage = QDir::fromNativeSeparators(connection.verificationStorage);
    if (!localPath(storage))
        return {};
    for (QString current = QDir::cleanPath(storage); !current.isEmpty();) {
        const QFileInfo info(current);
        if (info.isSymLink() || info.isJunction() || gitMarker(current) || info.fileName() == ".git")
            return {};
        const QString parent = info.absolutePath();
        if (samePath(current, parent))
            break;
        current = parent;
    }
    const QString target = QDir(storage).filePath("profiles");
    return QDir().mkpath(target) && !QFileInfo(target).isSymLink() ? target : QString{};
}

}

struct Testing::ProductEditor::State : QObject, Testing::ProductForm {
    State(ProductEditor *parent, const DashboardConnection &workbench, bool vi)
        : page(parent), connection(workbench), vietnamese(vi)
    {
        build(page);
        connect(discard, &QPushButton::clicked, this, [this] {
            if (QMessageBox::question(page, discard->text(),
                txt("Discard changes to this check?", "Bỏ các thay đổi của phép kiểm này?"),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
                editCheck();
                profileStatus->setText(txt("Draft not verified", "Bản nháp chưa xác minh"));
            }
        });
        connect(adapter, &QComboBox::currentIndexChanged, this, [this] {
            if (!changingForm)
                fillSuggestions(true);
        });
        connect(checkList, &QComboBox::currentIndexChanged, this, [this] { editCheck(); });
        connect(suggestions, &QComboBox::currentIndexChanged, this, [this](int index) {
            applySuggestion->setEnabled(index >= 0 && !formDirty && !checking);
        });
        connect(applySuggestion, &QPushButton::clicked, this, [this] { useSuggestedWorkload(); });
        for (auto *field : {id, selector->lineEdit(), executable, guide, dependencies, browsers})
            connect(field, &QLineEdit::textEdited, this, [this] { markFormEdited(); });
        connect(adapter, &QComboBox::activated, this, [this] { markFormEdited(); });
        connect(selector, &QComboBox::activated, this, [this] { markFormEdited(); });
        connect(update, &QPushButton::clicked, this, [this] { storeCheck(); });
        connect(remove, &QPushButton::clicked, this, [this] { removeCheck(); });
        connect(exeBrowse, &QPushButton::clicked, this, [this] {
            browseFile(executable, txt("Select a local executable", "Chọn tệp thực thi cục bộ"));
        });
        connect(guideBrowse, &QPushButton::clicked, this, [this] {
            if (selected.path.isEmpty())
                return;
            const QString chosen = QFileDialog::getOpenFileName(page, txt("Select an owner guide", "Chọn hướng dẫn chủ sở hữu"),
                selected.path, txt("Markdown documents (*.md)", "Tài liệu Markdown (*.md)"));
            if (localPath(chosen) && within(selected.path, chosen)) {
                guide->setText(QDir(selected.path).relativeFilePath(chosen));
                markFormEdited();
            }
        });
        connect(dependencyBrowse, &QPushButton::clicked, this, [this] { browseDirectory(dependencies); });
        connect(browserBrowse, &QPushButton::clicked, this, [this] { browseDirectory(browsers); });
        connect(load, &QPushButton::clicked, this, [this] {
            const QString chosen = QFileDialog::getOpenFileName(page, txt("Open an existing product profile", "Mở hồ sơ sản phẩm hiện có"),
                selected.profile, txt("JSON profiles (*.json)", "Hồ sơ JSON (*.json)"));
            if (!chosen.isEmpty())
                loadProfile(chosen);
        });
        connect(validate, &QPushButton::clicked, this, [this] { inspectProfile(false); });
        connect(preview, &QPushButton::clicked, this, [this] { inspectProfile(true); });
        connect(save, &QPushButton::clicked, this, [this] { saveProfile(); });
        applyLanguage(vietnamese);
    }

    void selectAdapter(const QString &adapterId)
    {
        if (adapterId.isEmpty()) return;
        for (int index = 0; index < suggestions->count(); ++index) {
            const auto workload = suggestions->itemData(index).toStringList();
            if (!workload.isEmpty() && workload.first() == adapterId) {
                suggestions->setCurrentIndex(index);
                suggestions->setFocus();
                return;
            }
        }
        profileStatus->setText(txt("No suggested workload for this tool. Select a reviewed owner workload in the editor.",
                                   "Chưa có tác vụ gợi ý cho công cụ này. Chọn tác vụ đã được chủ kho rà soát trong trình chỉnh sửa."));
    }

    void setInventory(const DashboardTools::ToolObservation &observation)
    {
        toolObservation = observation;
        refreshWorkloads();
        const auto choice = selector->currentText();
        const QSignalBlocker selectorSignals(selector);
        const bool fresh = !formDirty && checkList->currentIndex() == 0;
        fillSuggestions(fresh);
        if (!fresh || !choice.isEmpty()) selector->setEditText(choice);
    }

    void publishReadiness() { emit page->readinessChanged(checks, readyChecks, !verifiedDraft.isEmpty()); }

    QString txt(const char *en, const char *vi) const { return trText(vietnamese, en, vi); }

    void setRepository(const WorkspaceRepository &repository)
    {
        if (samePath(selected.path, repository.path) && selected.revision == repository.revision && selected.profile == repository.profile)
            return;
        const QString worktreeKey = selected.path + '\n' + selected.revision;
        if (!selected.path.isEmpty()) {
            drafts[worktreeKey] = checks;
            if (formDirty)
                edits[worktreeKey] = {checkList->currentIndex(), adapter->currentIndex(), id->text(),
                    selector->currentText(), executable->text(), guide->text(), dependencies->text(), browsers->text()};
            else edits.remove(worktreeKey);
        }
        const bool different = !samePath(selected.path, repository.path) || selected.revision != repository.revision;
        selected = repository;
        invalidate();
        if (different) {
            toolObservation = {};
            const QString key = selected.path + '\n' + selected.revision;
            checks = drafts.value(key);
            if (checks.isEmpty() && !selected.profile.isEmpty())
                loadProfile(selected.profile);
        } else if (!selected.profile.isEmpty() && checks.isEmpty()) {
            loadProfile(selected.profile);
        }
        refreshWorkloads();
        const auto key = selected.path + '\n' + selected.revision;
        refreshChecks(edits.contains(key) ? edits.value(key).position : (checks.isEmpty() ? 0 : 1));
        if (edits.contains(key)) {
            const auto edit = edits.value(key);
            adapter->setCurrentIndex(edit.adapter);
            id->setText(edit.id);
            selector->setEditText(edit.selector);
            executable->setText(edit.program);
            guide->setText(edit.guide);
            dependencies->setText(edit.dependencies);
            browsers->setText(edit.browsers);
            markFormEdited();
        }
        publishReadiness();
    }

    void browseFile(QLineEdit *editor, const QString &title)
    {
        const QString chosen = QFileDialog::getOpenFileName(page, title, editor->text());
        if (localPath(chosen)) {
            editor->setText(QDir::toNativeSeparators(chosen));
            markFormEdited();
        }
    }

    void browseDirectory(QLineEdit *editor)
    {
        const QString chosen = QFileDialog::getExistingDirectory(page,
            txt("Select an existing local directory", "Chọn thư mục cục bộ hiện có"),
            editor->text().isEmpty() ? selected.path : editor->text());
        if (localPath(chosen)) {
            editor->setText(QDir::toNativeSeparators(chosen));
            markFormEdited();
        }
    }

    void fillSuggestions(bool populate)
    {
        const QString key = adapter->currentData().toString();
        const QSignalBlocker block(selector);
        selector->clear();
        selector->addItems(toolObservation.selectors.value(key));
        if (populate) {
            for (const auto &tool : DashboardTools::catalog()) {
                if (key == tool.adapter) {
                    executable->setText(QDir::toNativeSeparators(toolObservation.paths.value(tool.id)));
                    break;
                }
            }
            guide->setText(toolObservation.guide);
            const auto dependency = key == "cargo-test" || key == "clippy"
                ? toolObservation.cargoDependencies : toolObservation.nodeDependencies;
            dependencies->setText(QDir::toNativeSeparators(dependency));
        }
        browserLabel->setVisible(key == "playwright");
        browsers->parentWidget()->setVisible(key == "playwright");
    }

    void useSuggestedWorkload()
    {
        const auto entry = suggestions->currentData().toStringList();
        if (entry.size() != 2) return;
        checkList->setCurrentIndex(0);
        editCheck();
        adapter->setCurrentIndex(adapter->findData(entry.first()));
        fillSuggestions(true);
        selector->setCurrentText(entry.last());
        auto checkId = entry.join('-');
        checkId.replace(QRegularExpression("[^a-zA-Z0-9_.:-]"), "-");
        id->setText(checkId.left(80));
        markFormEdited();
        profileStatus->setText(executable->text().isEmpty()
            ? txt("The suggested workload needs an executable from Tool Registry. Configure its adapter tool, then reload the suggestion.",
                  "Tác vụ đề xuất cần tệp thực thi từ danh mục công cụ. Cấu hình công cụ cho adapter rồi nạp lại gợi ý.")
            : txt("Review the draft and store the check. Validate and preview it against the pinned commit before saving.",
                  "Rà soát bản nháp và lưu phép kiểm. Xác minh và xem trước theo commit đã ghim trước khi lưu hồ sơ."));
    }

    void refreshWorkloads()
    {
        const auto current = suggestions->currentData();
        suggestions->clear();
        if (exactRevision(selected.revision)) {
            for (const auto &tool : DashboardTools::catalog()) {
                const auto key = tool.adapter;
                for (const auto &workload : toolObservation.selectors.value(key))
                    suggestions->addItem(tool.name + " · " + workload, QStringList{key, workload});
            }
        }
        suggestions->setPlaceholderText(txt("Choose a repository workload", "Chọn tác vụ phát hiện từ kho mã"));
        suggestions->setCurrentIndex(suggestions->count() ? qMax(0, suggestions->findData(current)) : -1);
        suggestions->setEnabled(suggestions->count() > 0);
        applySuggestion->setEnabled(suggestions->currentIndex() >= 0 && !formDirty && !checking);
    }

    void invalidProfile(const QString &message)
    {
        profileStatus->setText(message);
    }

    void invalidate()
    {
        verifiedDraft.clear();
        clearReview();
        profileStatus->setText(txt("Draft not verified", "Bản nháp chưa xác minh"));
        readyChecks.clear();
        ++profileGeneration;
        checking = false;
        updateActions();
    }

    void clearReview()
    {
        previewText->clear();
        profileRaw->setChecked(false);
        review->setText(exactRevision(selected.revision)
            ? txt("Add a check to the draft, then validate the profile before saving.",
                  "Thêm phép kiểm vào bản nháp rồi xác minh hồ sơ trước khi lưu.")
            : txt("Select a repository and an exact revision in Repositories.",
                  "Chọn kho mã và commit chính xác trong Kho mã."));
    }

    void refreshChecks(int position = 0)
    {
        const QSignalBlocker blocker(checkList);
        checkList->clear();
        checkList->addItem(txt("New check", "Phép kiểm mới"));
        for (const auto &check : checks)
            checkList->addItem(check.toObject().value("id").toString());
        checkList->setCurrentIndex(qBound(0, position, int(checks.size())));
        editCheck();
        updateActions();
    }

    void editCheck()
    {
        if (changingForm)
            return;
        clearReview();
        const int position = checkList->currentIndex() - 1;
        changingForm = true;
        if (position < 0) {
            id->clear();
            fillSuggestions(true);
            browsers->clear();
        } else {
            const auto check = checks.at(position).toObject();
            adapter->setCurrentIndex(adapter->findData(check.value("adapter").toString()));
            fillSuggestions(false);
            id->setText(check.value("id").toString());
            selector->setEditText(check.value("selector").toString());
            executable->setText(QDir::toNativeSeparators(check.value("executable").toString()));
            guide->setText(check.value("ownerGuide").toString());
            dependencies->setText(QDir::toNativeSeparators(check.value("dependencyRoot").toString()));
            browsers->setText(QDir::toNativeSeparators(check.value("browserRoot").toString()));
        }
        changingForm = false;
        formDirty = false;
        updateActions();
    }

    void markFormEdited()
    {
        formDirty = true;
        invalidate();
        publishReadiness();
        invalidProfile(txt("Update the draft or discard edits before switching checks.",
                           "Cập nhật bản nháp hoặc bỏ chỉnh sửa trước khi chuyển phép kiểm."));
        updateActions();
    }

    void updateActions()
    {
        const bool bound = exactRevision(selected.revision);
        const bool selectedCheck = checkList->currentIndex() > 0;
        update->setEnabled(bound && !checking);
        const bool canSwitch = !checking && !formDirty;
        for (QWidget *field : QList<QWidget *>{adapter, id, selector, executable, guide, dependencies, browsers,
                                               exeBrowse, guideBrowse, dependencyBrowse, browserBrowse})
            field->setEnabled(bound && !checking);
        discard->setVisible(formDirty);
        remove->setVisible(selectedCheck);
        remove->setEnabled(selectedCheck && canSwitch);
        checkList->setEnabled(bound && canSwitch);
        checkList->setVisible(!checks.isEmpty());
        listLabel->setVisible(!checks.isEmpty());
        load->setEnabled(bound && canSwitch);
        applySuggestion->setEnabled(canSwitch && suggestions->currentIndex() >= 0);
        update->setText(selectedCheck ? txt("Update draft", "Cập nhật nháp") : txt("Add to draft", "Thêm vào nháp"));
        validate->setProperty("primary", true);
        validate->setEnabled(bound && !formDirty && !checks.isEmpty() && !checking);
        preview->setEnabled(bound && !formDirty && selectedCheck && !checks.isEmpty() && !checking);
        save->setEnabled(bound && !formDirty && !verifiedDraft.isEmpty() && !readyChecks.isEmpty() && !checking);
    }

    void storeCheck()
    {
        const int position = checkList->currentIndex() - 1;
        const QString key = adapter->currentData().toString();
        const QString target = selector->currentText().trimmed();
        QString checkId = id->text().trimmed();
        if (checkId.isEmpty()) {
            QString slug = target;
            slug.replace(QRegularExpression("[^A-Za-z0-9_.:-]"), "-");
            checkId = (key + ':' + slug).left(80);
        }
        const QRegularExpression identifiers("\\A[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}\\z");
        const QRegularExpression relative("\\A[A-Za-z0-9_@][A-Za-z0-9_@.-]*(?:/[A-Za-z0-9_@][A-Za-z0-9_@.-]*)*\\.md\\z");
        const QString program = localExecutable(executable->text().trimmed());
        const QString ownerGuide = QDir::fromNativeSeparators(guide->text().trimmed());
        if (key.isEmpty() || target.isEmpty() || !identifiers.match(checkId).hasMatch() ||
            !relative.match(ownerGuide).hasMatch() || program.isEmpty() || (position < 0 && checks.size() >= 24)) {
            advanced->setChecked(true);
            invalidProfile(txt("Select an adapter, selector, existing executable and repository-relative Markdown guide. The limit is 24 checks.",
                               "Chọn adapter, selector, tệp thực thi hiện có và hướng dẫn Markdown tương đối trong repo. Tối đa 24 phép kiểm."));
            return;
        }
        for (int i = 0; i < checks.size(); ++i) {
            if (i != position && checks.at(i).toObject().value("id").toString().compare(checkId, Qt::CaseInsensitive) == 0) {
                invalidProfile(txt("Use a distinct check ID.", "Dùng ID phép kiểm khác."));
                return;
            }
        }
        QJsonObject check{{"id", checkId}, {"adapter", key}, {"selector", target},
                          {"executable", QDir::toNativeSeparators(program)}, {"ownerGuide", ownerGuide}};
        const QString dependency = dependencies->text().trimmed();
        const QString browser = browsers->text().trimmed();
        if (!dependency.isEmpty())
            check.insert("dependencyRoot", QDir::toNativeSeparators(dependency));
        if (key == "playwright" && !browser.isEmpty())
            check.insert("browserRoot", QDir::toNativeSeparators(browser));
        if (position < 0)
            checks.append(check);
        else
            checks.replace(position, check);
        invalidate();
        refreshChecks(position < 0 ? int(checks.size()) : position + 1);
        invalidProfile(txt("Updated the draft. Validate against the committed repository before saving.",
                           "Đã cập nhật bản nháp. Xác minh với commit của kho mã trước khi lưu."));
        publishReadiness();
    }

    void removeCheck()
    {
        const int row = checkList->currentIndex() - 1;
        if (row >= 0 && QMessageBox::question(page, remove->text(),
                txt("Remove %1 from the draft?", "Bỏ %1 khỏi bản nháp?").arg(checkList->currentText()),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
            checks.removeAt(row);
            invalidate();
            refreshChecks();
            publishReadiness();
        }
    }

    QByteArray profileBytes() const
    {
        return QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"repository", QDir::toNativeSeparators(selected.path)},
                                         {"revision", selected.revision}, {"checks", checks}}).toJson(QJsonDocument::Indented);
    }

    void loadProfile(const QString &path)
    {
        const auto document = readObject(path);
        const QJsonArray candidate = document.value("checks").toArray();
        if (document.value("schemaVersion").toInt() != 1 || !samePath(document.value("repository").toString(), selected.path) ||
            document.value("revision").toString() != selected.revision || candidate.isEmpty() || candidate.size() > 24) {
            invalidProfile(txt("The local profile does not match this repository and exact revision.",
                               "Hồ sơ cục bộ không khớp kho mã và revision đã chọn."));
            return;
        }
        checks = candidate;
        invalidate();
        refreshChecks(1);
        publishReadiness();
        invalidProfile(txt("Profile loaded. Use Validate to review current prerequisites.",
                           "Đã đọc hồ sơ. Dùng Xác minh để kiểm tra điều kiện hiện tại."));
    }

    void engine(const QString &operation, const QString &profilePath, const QJsonObject &request,
                std::function<void(QJsonObject, QString)> callback)
    {
        inspectVerification(this, connection, selected, operation, profilePath, request, std::move(callback));
    }

    void inspectProfile(bool command)
    {
        const QByteArray bytes = profileBytes();
        const QString directory = profileStorage(connection);
        if (bytes.size() > 64 * 1024 || directory.isEmpty()) {
            invalidProfile(txt("The profile exceeds its size limit or approved local profile storage is unavailable.",
                               "Hồ sơ vượt giới hạn dung lượng hoặc vùng lưu cục bộ được duyệt không khả dụng."));
            return;
        }
        const auto draft = std::make_shared<QTemporaryDir>(QDir(directory).filePath("preview-XXXXXX"));
        if (!draft->isValid()) {
            invalidProfile(txt("Could not prepare the profile draft.", "Không thể chuẩn bị bản nháp hồ sơ."));
            return;
        }
        const auto draftPath = draft->filePath("profile.json");
        QSaveFile file(draftPath);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            invalidProfile(txt("Could not prepare the profile draft.", "Không thể chuẩn bị bản nháp hồ sơ."));
            return;
        }
        QJsonObject request;
        if (command)
            request.insert("checkId", checkList->currentText());
        const auto generation = ++profileGeneration;
        checking = true;
        updateActions();
        clearReview();
        review->clear();
        if (!command) {
            verifiedDraft.clear();
            readyChecks.clear();
            publishReadiness();
        }
        invalidProfile(txt("Checking the exact approved source and local prerequisites…",
                           "Đang kiểm tra nguồn chính xác đã duyệt và điều kiện cục bộ…"));
        engine(command ? "Preview" : "Discover", draftPath, request,
            [this, draft, generation, command, bytes](const QJsonObject &response, const QString &error) {
                if (profileGeneration != generation)
                    return;
                checking = false;
                if (!error.isEmpty() || response.value("status") != "PASS") {
                    invalidProfile(error.isEmpty() ? response.value("reason").toString() : error);
                    previewText->setPlainText(QString::fromUtf8(QJsonDocument(response).toJson(QJsonDocument::Indented)));
                    review->setText(txt("Review the check and its local prerequisites.", "Rà soát phép kiểm và các điều kiện cục bộ."));
                    updateActions();
                    return;
                }
                const auto result = response.value("result").toObject();
                previewText->setPlainText(QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Indented)));
                review->setText(DashboardTools::reviewSummary(result, command, vietnamese));
                if (command) {
                    invalidProfile(txt("Command preview is ready for review. Execution is authorized in Testing or Benchmark.",
                                       "Có thể rà soát bản xem trước lệnh. Cho phép thực thi trong Kiểm thử hoặc Benchmark."));
                } else {
                    readyChecks.clear();
                    for (const auto &value : result.value("capabilities").toArray()) {
                        const auto capability = value.toObject();
                        if (capability.value("availability").toString() == "AVAILABLE")
                            readyChecks.insert(capability.value("id").toString());
                    }
                    verifiedDraft = bytes;
                    invalidProfile(readyChecks.isEmpty()
                        ? txt("Profile structure is valid. See prerequisites for the blocked checks.",
                              "Cấu trúc hồ sơ hợp lệ. Xem điều kiện của các phép kiểm đang bị chặn.")
                        : txt("%1 check(s) are ready for command preview. No workload has run.",
                              "%1 phép kiểm có thể xem trước lệnh. Chưa có workload nào được chạy.").arg(readyChecks.size()));
                    publishReadiness();
                }
                updateActions();
            });
    }

    void saveProfile()
    {
        const QByteArray bytes = profileBytes();
        if (verifiedDraft != bytes || readyChecks.isEmpty())
            return;
        if (QMessageBox::question(page, txt("Associate reviewed profile", "Gắn hồ sơ đã rà soát"),
            txt("Associate these reviewed checks with the exact repository revision?",
                "Gắn các phép kiểm đã rà soát với revision chính xác của kho mã?")) != QMessageBox::Yes)
            return;
        const QString storage = profileStorage(connection);
        if (storage.isEmpty()) {
            invalidProfile(txt("Local profile storage is unavailable.", "Vùng lưu hồ sơ cục bộ không khả dụng."));
            return;
        }
        const QString digest = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        const QString path = QDir(storage).filePath("profile-" + digest + ".json");
        if (QFileInfo(path).isSymLink()) {
            invalidProfile(txt("The target profile path is a symbolic link.", "Đường dẫn hồ sơ đích là liên kết tượng trưng."));
            return;
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            invalidProfile(txt("Could not save the reviewed local profile.", "Không thể lưu hồ sơ cục bộ đã rà soát."));
            return;
        }
        invalidProfile(txt("Reviewed profile file saved.", "Đã lưu tệp hồ sơ đã rà soát."));
        emit page->profileSaved(selected.path, path);
    }

    void applyLanguage(bool vi)
    {
        vietnamese = vi;
        suggestionTitle->setText(txt("Suggested workload", "Tác vụ gợi ý"));
        configureTitle->setText(txt("Configure checks", "Cấu hình phép kiểm"));
        reviewTitle->setText(txt("Validate and review", "Xác minh và rà soát"));
        advanced->setText(txt("Advanced paths", "Đường dẫn nâng cao"));
        discard->setText(txt("Discard edits", "Bỏ chỉnh sửa"));
        profileRaw->setText(txt("Technical response", "Phản hồi kỹ thuật"));
        if (previewText->toPlainText().isEmpty()) clearReview();
        if (!checking && previewText->toPlainText().isEmpty())
            profileStatus->setText(formDirty ? txt("Unsaved check changes", "Phép kiểm có thay đổi chưa lưu")
                : txt("Draft not verified", "Bản nháp chưa xác minh"));
        listLabel->setText(txt("Profile checks", "Các phép kiểm"));
        adapterLabel->setText(txt("Supported adapter", "Adapter hỗ trợ"));
        idLabel->setText(txt("Check ID", "ID phép kiểm"));
        selectorLabel->setText(txt("Workload selector", "Selector workload"));
        executableLabel->setText(txt("Executable", "Tệp thực thi"));
        guideLabel->setText(txt("Owner guide", "Hướng dẫn chủ sở hữu"));
        dependencyLabel->setText(txt("Local dependencies", "Phụ thuộc cục bộ"));
        browserLabel->setText(txt("Browser cache", "Trình duyệt cục bộ"));
        for (auto *button : {exeBrowse, guideBrowse, dependencyBrowse, browserBrowse})
            button->setText(txt("Browse…", "Duyệt…"));
        updateActions();
        remove->setText(txt("Remove check", "Bỏ phép kiểm"));
        load->setText(txt("Open…", "Mở…"));
        validate->setText(txt("Validate", "Xác minh"));
        preview->setText(txt("Preview command", "Xem trước lệnh"));
        applySuggestion->setText(txt("Use suggestion", "Dùng gợi ý"));
        save->setText(txt("Save and associate…", "Lưu và gắn hồ sơ…"));
        const auto chosen = adapter->currentData().toString();
        const QSignalBlocker adapterBlock(adapter);
        adapter->clear();
        for (const auto &tool : DashboardTools::catalog()) {
            if (!tool.adapter.isEmpty())
                adapter->addItem(tool.name, tool.adapter);
        }
        if (!chosen.isEmpty())
            adapter->setCurrentIndex(adapter->findData(chosen));
        refreshWorkloads();
        if (checkList->count() == 0)
            refreshChecks();
        else
            checkList->setItemText(0, txt("New check", "Phép kiểm mới"));
    }

    ProductEditor *page;
    DashboardConnection connection;
    DashboardTools::ToolObservation toolObservation;
    bool vietnamese;
    WorkspaceRepository selected;
    QHash<QString, QJsonArray> drafts;
    QJsonArray checks;
    QSet<QString> readyChecks;
    QByteArray verifiedDraft;
    qsizetype profileGeneration = 0;
    bool checking = false;
    bool changingForm = false;
    bool formDirty = false;
    struct Edit {
        int position, adapter;
        QString id, selector, program, guide, dependencies, browsers;
    };
    QHash<QString, Edit> edits;
};

Testing::ProductEditor::ProductEditor(const DashboardConnection &connection, bool vi, QWidget *parent)
    : QWidget(parent), state_(std::make_unique<State>(this, connection, vi))
{
    setObjectName("testingProfileEditor");
}

Testing::ProductEditor::~ProductEditor() = default;

void Testing::ProductEditor::bind(ToolsWorkspace &tools)
{
    connect(&tools, &ToolsWorkspace::repositoryChanged, state_.get(), &State::setRepository);
    connect(&tools, &ToolsWorkspace::inventoryChanged, state_.get(), &State::setInventory);
    connect(&tools, &ToolsWorkspace::productEditorRequested, state_.get(), &State::selectAdapter);
    connect(&tools, &ToolsWorkspace::bindingsChanged, this, [this] {
        state_->invalidate();
        state_->publishReadiness();
    });
    connect(this, &ProductEditor::readinessChanged, &tools, &ToolsWorkspace::setReadiness);
}

void Testing::ProductEditor::retranslate(bool vi) { state_->applyLanguage(vi); }
