#!/usr/bin/env bash
set -euo pipefail
mode="${1:-}"
case "$mode" in
  ""|--patch-only|--build-only|--cli) ;;
  *) echo "Usage: bash cirnet-benchmark-local.sh [--patch-only|--build-only|--cli]" >&2; exit 2 ;;
esac

repo="$(git rev-parse --show-toplevel)"
cd "$repo"
test -f desktop/dashboard_workflow.cpp && test -f management/task-engine-poc/Cargo.toml || {
  echo "Run this script from the cirnet-testing checkout." >&2
  exit 2
}

scratch="$(mktemp -d)"
trap 'rm -f -- "$scratch/benchmark.patch" "$scratch/run-dashboard.ps1"; rmdir -- "$scratch"' EXIT

if [[ "$mode" != --build-only && "$mode" != --cli ]]; then
cat > "$scratch/benchmark.patch" <<'CIRNET_PATCH'
diff --git a/desktop/dashboard_workflow.cpp b/desktop/dashboard_workflow.cpp
index e9a7b16..02076ef 100644
--- a/desktop/dashboard_workflow.cpp
+++ b/desktop/dashboard_workflow.cpp
@@ -2135,16 +2135,18 @@ public:
         context_ = caption({});
         context_->setObjectName("verificationContext");
+        auto *identity = new QWidget;
+        auto *metadata = new QVBoxLayout(identity);
+        metadata->setContentsMargins(0, 0, 0, 0);
+        metadata->setSpacing(3);
         if (benchmark_) {
-            configuration->addWidget(caption(copy_("Measurement setup", "Thiết lập đo"), "panelTitle"));
-            configuration->addWidget(context_);
+            configurationPanel->setContentsMargins(4, 2, 4, 2);
+            metadata->addWidget(caption(copy_("Measurement setup", "Thiết lập đo"), "panelTitle"));
         } else {
-            auto *identity = new QWidget;
-            auto *metadata = new QVBoxLayout(identity);
-            metadata->setContentsMargins(0, 0, 0, 0);
-            metadata->setSpacing(3);
             testingRepositoryName_ = caption({}, "panelTitle");
             metadata->addWidget(testingRepositoryName_);
-            metadata->addWidget(context_);
-            contextActions->addWidget(identity, 1);
+        }
+        metadata->addWidget(context_);
+        contextActions->addWidget(identity, 1);
+        if (!benchmark_) {
             readinessBadge_ = new TestingBadge("testingReadiness");
             contextActions->addWidget(readinessBadge_);
@@ -2156,9 +2158,9 @@ public:
         configure->setText(benchmark_ ? copy_("Configuration details", "Chi tiết cấu hình")
                                      : copy_("Configuration", "Cấu hình"));
+        contextActions->addWidget(configure);
+        configuration->addLayout(contextActions);
         auto *detailsPanel = new QWidget;
         if (benchmark_) {
-            delete contextActions;
             setDashboardDisclosureIcon(configure, false);
-            configuration->addWidget(configure, 0, Qt::AlignLeft);
             configuration->addWidget(detailsPanel);
             detailsPanel->hide();
@@ -2168,6 +2170,4 @@ public:
             });
         } else {
-            contextActions->addWidget(configure);
-            configuration->addLayout(contextActions);
             configurationDialog_ = new QDialog(this);
             configurationDialog_->setObjectName("testingConfigurationDialog");
@@ -2249,6 +2249,28 @@ public:
             configuration->addWidget(recovery_, 0, Qt::AlignLeft);
             configuration->addWidget(summary_);
-            resultsLayout->addLayout(samples_);
-            resultsLayout->addWidget(output_, 1);
+            auto *scroll = new QScrollArea(results);
+            scroll->setFrameShape(QFrame::NoFrame);
+            scroll->setWidgetResizable(true);
+            auto *content = new QWidget(scroll);
+            auto *body = new QVBoxLayout(content);
+            body->setContentsMargins(0, 0, 0, 0);
+            body->addLayout(samples_);
+            benchmarkDetails_ = new QToolButton(content);
+            benchmarkDetails_->setObjectName("benchmarkTechnicalDetails");
+            benchmarkDetails_->setText(copy_("Technical details (JSON)", "Chi tiết kỹ thuật (JSON)"));
+            benchmarkDetails_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
+            benchmarkDetails_->setCheckable(true);
+            setDashboardDisclosureIcon(benchmarkDetails_, false);
+            benchmarkDetails_->hide();
+            body->addWidget(benchmarkDetails_, 0, Qt::AlignLeft);
+            output_->setMinimumHeight(120);
+            body->addWidget(output_);
+            body->addStretch(1);
+            connect(benchmarkDetails_, &QToolButton::toggled, this, [this](bool open) {
+                output_->setVisible(open);
+                setDashboardDisclosureIcon(benchmarkDetails_, open);
+            });
+            scroll->setWidget(content);
+            resultsLayout->addWidget(scroll, 1);
             tabs->addTab(results, copy_("Measurements", "Kết quả đo"));
         } else {
@@ -2307,16 +2329,10 @@ public:
                                        : copy_("Test reports", "Báo cáo kiểm thử"));
         if (benchmark_) {
-            benchmarkSplit_ = new QSplitter(Qt::Horizontal);
-            benchmarkSplit_->setObjectName("benchmarkWorkspaceSplit");
-            benchmarkSplit_->setChildrenCollapsible(false);
-            benchmarkSplit_->addWidget(configurationPanel);
-            benchmarkSplit_->addWidget(tabs);
-            benchmarkSplit_->setSizes({400, 700});
-            benchmarkSplit_->setStretchFactor(1, 1);
-            root->addWidget(benchmarkSplit_, 1);
-        } else {
-            root->addWidget(configurationPanel);
-            root->addWidget(tabs, 1);
+            tabs->setObjectName("benchmarkWorkspaceTabs");
+            resultsLayout->setContentsMargins(8, 8, 8, 8);
+            historyLayout->setContentsMargins(8, 8, 8, 8);
         }
+        root->addWidget(configurationPanel);
+        root->addWidget(tabs, 1);
         connect(discover_, &QPushButton::clicked, this, [this] { discover(); });
         connect(preview_, &QPushButton::clicked, this, [this] { preview(); });
@@ -2431,5 +2447,6 @@ public:
         if (busy_ || running_ || !fingerprint_.isEmpty() || key != discoveryKey()) return;
         if (capabilities_->count() && (!error.isEmpty() || response.value("status") != "PASS")) return;
-        const bool showDetails = output_->document()->isEmpty() || output_->toPlainText() == lastCapabilityOutput_;
+        const bool showDetails = output_->document()->isEmpty() || output_->toPlainText() == lastCapabilityOutput_
+            || (benchmarkDetails_ && benchmarkDetails_->isHidden() && samples_->count() == 0);
         showCapabilities(response, error, showDetails);
     }
@@ -2466,8 +2483,5 @@ protected:
     {
         VerificationWorkspace::resizeEvent(event);
-        if (benchmarkSplit_) {
-            const auto orientation = width() >= 880 ? Qt::Horizontal : Qt::Vertical;
-            if (benchmarkSplit_->orientation() != orientation) benchmarkSplit_->setOrientation(orientation);
-        } else if (testingSplit_) {
+        if (testingSplit_) {
             const auto orientation = width() >= qMax(740, fontMetrics().averageCharWidth() * 98)
                 ? Qt::Horizontal : Qt::Vertical;
@@ -3510,6 +3524,58 @@ private:
     }
 
+    void setBenchmarkOutput(const QJsonObject &result, const QString &message = {}) {
+        benchmarkDetails_->setChecked(false);
+        benchmarkDetails_->setVisible(!result.isEmpty());
+        output_->setPlainText(result.isEmpty() ? message : pretty(result));
+        output_->setVisible(result.isEmpty());
+    }
+
+    void showBenchmarkPreview(const QJsonObject &result) {
+        summary_->hide();
+        showMeasurement(samples_, {});
+        const auto commands = result.value("commands").toArray();
+        if (!commands.isEmpty()) {
+            samples_->addWidget(caption(copy_("Planned measurement", "Kế hoạch đo"), "panelTitle"));
+            const auto measurement = result.value("benchmark").toObject();
+            const auto warmup = measurement.value("warmupCount");
+            const auto count = measurement.value("sampleCount");
+            if (warmup.isDouble() && count.isDouble()) {
+                samples_->addWidget(caption(copy_("%1 warm-up runs · %2 samples planned",
+                                                 "%1 lượt khởi động · dự kiến đo %2 mẫu")
+                                                .arg(warmup.toInt()).arg(count.toInt())));
+            }
+            const auto method = measurement.value("methodology").toString();
+            if (!method.isEmpty()) samples_->addWidget(caption(method));
+            auto *table = new QTreeWidget;
+            table->setObjectName("benchmarkCommandPreview");
+            table->setRootIsDecorated(false);
+            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
+            table->setHeaderLabels({copy_("Step", "Bước"), copy_("Program and arguments", "Chương trình và tham số"),
+                                    copy_("Runs", "Số lượt"), copy_("Timeout (s)", "Giới hạn (s)")});
+            table->header()->setStretchLastSection(false);
+            table->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
+            table->header()->setSectionResizeMode(1, QHeaderView::Stretch);
+            table->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
+            table->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
+            for (const auto &entry : commands) {
+                const auto cmd = entry.toObject();
+                QStringList arguments;
+                for (const auto &argument : cmd.value("arguments").toArray()) arguments << argument.toString();
+                const auto executable = cmd.value("executable").toString();
+                auto *row = new QTreeWidgetItem(table, QStringList{
+                    cmd.value("id").toString(),
+                    QStringList{QFileInfo(executable).fileName(), arguments.join(' ')}.join(' '),
+                    cmd.value("repetitions").toVariant().toString(), cmd.value("timeoutSeconds").toVariant().toString()});
+                row->setToolTip(1, QStringList{executable, arguments.join('\n')}.join('\n'));
+            }
+            table->setFixedHeight(table->header()->sizeHint().height()
+                                  + table->sizeHintForRow(0) * qMin(table->topLevelItemCount(), 6) + 6);
+            samples_->addWidget(table);
+        }
+        setBenchmarkOutput(result, status_->text());
+    }
+
     void showResult(QVBoxLayout *layout, const QJsonObject &result) {
-        showMeasurement(layout, result.value("benchmark").toObject());
+        showMeasurement(layout, result.value("benchmark").toObject(), benchmark_ && layout == samples_);
         if (benchmark_ || result.isEmpty()) return;
         auto *details = new QTreeWidget;
@@ -3629,5 +3695,5 @@ private:
     }
 
-    void showMeasurement(QVBoxLayout *layout, const QJsonObject &measurement) {
+    void showMeasurement(QVBoxLayout *layout, const QJsonObject &measurement, bool inlinePlot = false) {
         while (auto *item = layout->takeAt(0)) {
             delete item->widget();
@@ -3665,4 +3731,42 @@ private:
         });
         if (validSamples) {
+            if (inlinePlot) {
+                class SamplePlot final : public QWidget {
+                public:
+                    explicit SamplePlot(const QJsonArray &values, QWidget *parent = nullptr) : QWidget(parent) {
+                        for (const auto &value : values) durations_.append(value.toDouble());
+                        setMinimumHeight(144);
+                    }
+                protected:
+                    void paintEvent(QPaintEvent *) override {
+                        QPainter painter(this);
+                        painter.setRenderHint(QPainter::Antialiasing);
+                        const QRectF plot = QRectF(rect()).adjusted(4, fontMetrics().height() + 4, -4, -8);
+                        if (plot.width() <= 0 || plot.height() <= 0) return;
+                        const double peak = *std::max_element(durations_.cbegin(), durations_.cend());
+                        painter.setPen(palette().color(QPalette::Text));
+                        painter.drawText(4, fontMetrics().ascent(),
+                                         QString::number(peak, 'g', 6) + " ms");
+                        painter.setPen(palette().color(QPalette::Mid));
+                        painter.drawLine(plot.bottomLeft(), plot.bottomRight());
+                        const double step = plot.width() / durations_.size();
+                        const double barWidth = qMin(28.0, step * 0.7);
+                        for (qsizetype i = 0; i < durations_.size(); ++i) {
+                            const double height = peak > 0 ? durations_.at(i) / peak * plot.height() : 0;
+                            painter.fillRect(QRectF(plot.left() + (i + 0.5) * step - barWidth / 2,
+                                                    plot.bottom() - height, barWidth, height),
+                                             palette().color(QPalette::Highlight));
+                        }
+                    }
+                private:
+                    QList<double> durations_;
+                };
+                const auto title = copy_("Sample duration in run order (ms)", "Thời gian từng mẫu theo thứ tự chạy (ms)");
+                layout->addWidget(caption(title, "panelTitle"));
+                auto *plot = new SamplePlot(samples);
+                plot->setObjectName("benchmarkSamplePlot");
+                plot->setAccessibleName(title);
+                layout->addWidget(plot);
+            }
             auto *details = new QPushButton(copy_("Inspect %1 recorded samples", "Xem %1 mẫu đã ghi").arg(samples.size()));
             details->setObjectName("benchmarkInspectSamples");
@@ -3699,4 +3803,5 @@ private:
         showRecovery({});
         showMeasurement(samples_, {});
+        setBenchmarkOutput({}, copy_("Find benchmarks, then preview a workload.", "Tìm benchmark rồi xem trước tác vụ đo."));
         fingerprint_.clear();
         summary_->hide();
@@ -3795,5 +3900,7 @@ private:
             if (!capabilities_->count() && !firstBlocker.isEmpty()) status_->setText(firstBlocker);
             lastCapabilityOutput_ = choices.join('\n');
-            if (output_->toPlainText() != lastCapabilityOutput_) output_->setPlainText(lastCapabilityOutput_);
+            showMeasurement(samples_, {});
+            summary_->hide();
+            setBenchmarkOutput({}, lastCapabilityOutput_);
             showRecovery(capabilities_->count() ? QString{} : recoveryRoute());
         }
@@ -3826,5 +3933,8 @@ private:
                 testDetailTabs_->setCurrentIndex(previewBlocker_.isEmpty() ? 2 : 0);
                 updateExplorer();
-            } else output_->setPlainText(result.isEmpty() ? status_->text() : pretty(result));
+            } else {
+                showBenchmarkPreview(result);
+                tabs_->setCurrentIndex(0);
+            }
             controls();
         });
@@ -3845,5 +3955,8 @@ private:
         cancellable_ = false;
         controls();
-        if (benchmark_) status_->setText(copy_("Running…", "Đang chạy…"));
+        if (benchmark_) {
+            status_->setText(copy_("Running…", "Đang chạy…"));
+            setBenchmarkOutput({}, status_->text());
+        }
         else setOperationStatus(State::Loading, copy_("Starting verification…", "Đang khởi động kiểm chứng…"));
         tabs_->setCurrentIndex(0);
@@ -3899,5 +4012,5 @@ private:
             summary_->setText(measures.join(QChar(10)));
             summary_->setVisible(!measures.isEmpty());
-            output_->setPlainText(result.isEmpty() ? status_->text() : pretty(result));
+            setBenchmarkOutput(result, status_->text());
             if (runFinished) runFinished(response.value("status").toString("FAIL"), capabilities_->currentText(), runId_);
             controls();
@@ -4147,4 +4260,5 @@ private:
     QLabel *status_ = nullptr;
     QPlainTextEdit *output_ = nullptr;
+    QToolButton *benchmarkDetails_ = nullptr;
     QPlainTextEdit *historyOutput_ = nullptr;
     DashboardStatus *historyStatus_ = nullptr;
@@ -4152,5 +4266,4 @@ private:
     QLabel *testingRepositoryName_ = nullptr;
     TestingBadge *readinessBadge_ = nullptr;
-    QSplitter *benchmarkSplit_ = nullptr;
     QSplitter *testingSplit_ = nullptr;
     QSplitter *reportSplit_ = nullptr;
diff --git a/desktop/tests/dashboard_test.cpp b/desktop/tests/dashboard_test.cpp
index e1d4d8e..f1330b9 100644
--- a/desktop/tests/dashboard_test.cpp
+++ b/desktop/tests/dashboard_test.cpp
@@ -2255,7 +2255,19 @@ void DashboardTest::operationalControls()
              QDir::fromNativeSeparators(connection_.shell));
     nav->setCurrentRow(7);
-    auto *split = window.findChild<QSplitter *>("benchmarkWorkspaceSplit");
-    QVERIFY(split && split->isVisible());
-    auto *benchmarkHistory = split->findChild<QTabWidget *>();
+    auto *benchmark = window.findChild<QWidget *>("benchmarkWorkspace");
+    QVERIFY(benchmark && benchmark->isVisible());
+    auto *benchmarkHistory = benchmark->findChild<QTabWidget *>("benchmarkWorkspaceTabs");
+    QVERIFY(benchmarkHistory);
+    auto *benchmarkConfiguration = benchmark->findChild<QToolButton *>("verificationConfiguration");
+    auto *benchmarkRepository = benchmark->findChild<QLineEdit *>("verificationRepository");
+    auto *benchmarkCancel = benchmark->findChild<QPushButton *>("verificationCancel");
+    QVERIFY(benchmarkConfiguration && benchmarkRepository && benchmarkCancel);
+    QTRY_VERIFY(benchmarkCancel->mapTo(benchmark, benchmarkCancel->rect().bottomLeft()).y()
+                < benchmarkHistory->geometry().top());
+    QVERIFY(!benchmarkRepository->isVisible());
+    benchmarkConfiguration->click();
+    QVERIFY(benchmarkRepository->isVisible());
+    benchmarkConfiguration->click();
+    QVERIFY(!benchmarkRepository->isVisible());
     benchmarkHistory->setCurrentIndex(1);
     benchmarkHistory->findChild<QPushButton *>("verificationHistory")->click();
@@ -2280,6 +2292,6 @@ void DashboardTest::operationalControls()
     QTRY_VERIFY(benchmarkHistory->findChild<QPushButton *>("benchmarkInspectSamples"));
     benchmarkHistory->findChild<QPushButton *>("benchmarkInspectSamples")->click();
-    auto *samples = split->findChild<QTableWidget *>("benchmarkSamples");
-    auto *samplePage = split->findChild<QSpinBox *>("benchmarkSamplePage");
+    auto *samples = benchmark->findChild<QTableWidget *>("benchmarkSamples");
+    auto *samplePage = benchmark->findChild<QSpinBox *>("benchmarkSamplePage");
     QVERIFY(samples && samplePage);
     QCOMPARE(samples->rowCount(), 50);
@@ -2289,5 +2301,5 @@ void DashboardTest::operationalControls()
     QCOMPARE(samples->item(2, 0)->text(), "103");
     QCOMPARE(samples->item(2, 1)->text(), "25.75");
-    split->findChild<QPushButton *>("benchmarkSamplesClose")->click();
+    benchmark->findChild<QPushButton *>("benchmarkSamplesClose")->click();
     nav->setCurrentRow(0);
     QVERIFY(!testing->isVisible());
@@ -3029,4 +3041,17 @@ void DashboardTest::concurrentVerificationWorkspaces()
         preview->click();
         QTRY_VERIFY(page->findChild<QPushButton *>("verificationRun")->isEnabled());
+        if (row == 7) {
+            auto *commands = page->findChild<QTreeWidget *>("benchmarkCommandPreview");
+            QVERIFY(commands);
+            QCOMPARE(commands->topLevelItemCount(), 1);
+            QCOMPARE(commands->topLevelItem(0)->text(0), "measure");
+            auto *details = page->findChild<QToolButton *>("benchmarkTechnicalDetails");
+            auto *json = page->findChild<QPlainTextEdit *>("verificationOutput");
+            QVERIFY(details && json && json->isHidden());
+            details->click();
+            QVERIFY(json->isVisible());
+            details->click();
+            QVERIFY(json->isHidden());
+        }
     }
     for (int index = 0; index < pages.size(); ++index) {
diff --git a/desktop/tests/ipc_fixture.cpp b/desktop/tests/ipc_fixture.cpp
index aa554a1..973b550 100644
--- a/desktop/tests/ipc_fixture.cpp
+++ b/desktop/tests/ipc_fixture.cpp
@@ -184,4 +184,11 @@ int main(int argc, char **argv)
         if (action == "Preview")
             result = {{"fingerprint", QString(64, 'd')}};
+        if (action == "Preview" && trace) {
+            const QJsonObject command{{"id", "measure"}, {"executable", "fixture-benchmark"},
+                                      {"arguments", QJsonArray{"--sample"}}, {"repetitions", 6},
+                                      {"timeoutSeconds", 30}};
+            result.insert("commands", QJsonArray{command});
+            result.insert("benchmark", QJsonObject{{"warmupCount", 1}, {"sampleCount", 5}});
+        }
         if (action == "Run")
             result = {{"counts", QJsonObject{{"total", 1}, {"passed", 1}, {"failed", 0}}},

CIRNET_PATCH
python3 - "$scratch/benchmark.patch" <<'PYTHON'
import re
import subprocess
import sys
from pathlib import Path

full = Path(sys.argv[1]).read_text(encoding="utf-8")
layout_hunks = {
    "desktop/dashboard_workflow.cpp": {2135, 2156, 2168, 2307, 2466, 4152},
    "desktop/tests/dashboard_test.cpp": {2255, 2280, 2289},
}
parts = []
for section in re.split(r"(?=^diff --git )", full, flags=re.M):
    if not section:
        continue
    path = section.splitlines()[0].split(" b/", 1)[1]
    header, *hunks = re.split(r"(?=^@@ )", section, flags=re.M)
    parts.append(header + "".join(
        hunk for hunk in hunks
        if int(re.match(r"@@ -(\d+)", hunk)[1]) not in layout_hunks.get(path, set())
    ))
incremental = "".join(parts)

def apply(patch, *args, quiet=False):
    return subprocess.run(
        ["git", "apply", *args, "-"], input=patch.encode("utf-8"), capture_output=quiet
    ).returncode

if apply(incremental, "--reverse", "--check", quiet=True) == 0:
    print("Benchmark patch is already present.")
else:
    for patch in (full, incremental):
        if apply(patch, "--check", "--whitespace=error", quiet=True) == 0:
            apply(patch, "--stat")
            sys.exit(apply(patch, "--whitespace=error"))
    sys.exit("Benchmark source differs from the expected versions. No files changed.")
PYTHON
git diff --check
fi

if [[ "$mode" == --patch-only ]]; then exit 0; fi
for tool in pwsh cargo; do command -v "$tool" >/dev/null || { echo "Missing: $tool" >&2; exit 2; }; done
if [[ "$mode" != --cli ]]; then
  command -v cmake >/dev/null || { echo "Missing: cmake" >&2; exit 2; }
fi

cat > "$scratch/run-dashboard.ps1" <<'POWERSHELL'
param([switch]$CliOnly)
$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path

if (!$env:CIRNET_STORAGE -and !$env:CIRNET_LOCAL_STORAGE_ROOT) {
    $saved = & ./scripts/continuity/storage.ps1 -Action Inspect -Repository $repo |
        ConvertFrom-Json -AsHashtable
    if ($saved.status -ne 'PASS') { throw $saved.reason }
    if (!$saved.result.root) {
        $env:CIRNET_STORAGE = Join-Path $HOME 'CIRNET-Storage'
        New-Item -ItemType Directory -Force $env:CIRNET_STORAGE | Out-Null
    }
}

$reply = & ./scripts/continuity/storage.ps1 -Action AllocateArtifacts -Repository $repo -Purpose build |
    ConvertFrom-Json -AsHashtable
if ($reply.status -ne 'PASS') { throw $reply.reason }
$workspace = $reply.result
foreach ($entry in $workspace.environment.GetEnumerator()) {
    [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value)
}

$head = git rev-parse --verify HEAD
if ($LASTEXITCODE -ne 0) { throw 'Unable to read Git HEAD.' }

cargo build --offline --locked --release --manifest-path management/task-engine-poc/Cargo.toml
if ($LASTEXITCODE -ne 0) { throw 'cirnet-task build failed.' }
$engine = Join-Path $workspace.paths.cargoTarget 'release/cirnet-task'
& $engine --json --repo $repo --rev $head validate
if ($LASTEXITCODE -ne 0) { throw 'Context validation failed.' }

if ($CliOnly) {
    & $engine --json --repo $repo --rev $head tasks
    exit $LASTEXITCODE
}

$build = $workspace.paths.cmakeBuild
cmake -S desktop -B $build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
cmake --build $build --parallel 2
if ($LASTEXITCODE -ne 0) { throw 'Dashboard build failed.' }
& (Join-Path $build 'cirnet-dashboard') --repository $repo --revision $head --engine $engine --pwsh (Get-Command pwsh).Source
exit $LASTEXITCODE
POWERSHELL

args=()
if [[ "$mode" == --cli ]]; then args+=(-CliOnly); fi
pwsh -NoProfile -NonInteractive -File "$scratch/run-dashboard.ps1" "${args[@]}"
