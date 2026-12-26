#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto arguments = app.arguments();
    const auto get = [&](const QString &key) {
        const int index = arguments.indexOf(key);
        return index < 0 ? QString{} : arguments.value(index + 1);
    };

    if (arguments.mid(1) == QStringList{"request", "--start"}) {
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly)) return 2;
        const auto envelope = QJsonDocument::fromJson(input.readAll()).object();
        const auto request = envelope.value("request").toObject();
        if (envelope.value("version").toInt() != 1) return 2;
        if (request.value("action").toString() == "inventory") {
            if (request.size() != 1) return 2;
            const auto output = QJsonDocument(QJsonObject{{"version", 1}, {"ok", true},
                {"result", QJsonObject{{"fixture-tool", QJsonValue::Null}}}}).toJson(QJsonDocument::Compact);
            return std::fwrite(output.constData(), 1, output.size(), stdout) == size_t(output.size()) ? 0 : 2;
        }
        if (request.value("action").toString() != "resolve") return 2;
        auto result = request;
        result.insert("schema", 1);
        result.insert("fingerprint", QString(64, 'a'));
        if (request.value("revision").toString() == QString(40, 'e'))
            result.insert("revision", QString(40, 'f'));
        result.insert("tools", QJsonArray{QJsonObject{{"tool", "rustc"}, {"version", "1.99.1"},
            {"source", "fixture"}, {"executable", "bin/rustc"}, {"sha256", QString(64, 'b')}}});
        result.insert("missing", QJsonObject{{"cmake", QJsonObject{}}});
        const auto reply = QJsonDocument(QJsonObject{{"version", 1}, {"ok", true}, {"result", result}}).toJson(QJsonDocument::Compact);
        return std::fwrite(reply.constData(), 1, reply.size(), stdout) == size_t(reply.size()) ? 0 : 2;
    }
    const auto action = get("-Action");
    const auto fixtureRoot = QDir(get("-Repository"));
    if (QFileInfo(get("-File")).fileName() == "storage.ps1") {
        QFile calls(fixtureRoot.filePath("storage-calls.log"));
        if (calls.open(QIODevice::Append)) calls.write(action.toUtf8() + '\n');
        calls.close();
        const auto hold = fixtureRoot.filePath("hold-storage-" + action);
        for (int attempts = 0; attempts < 400 && QFileInfo::exists(hold); ++attempts)
            QThread::msleep(20);
        const bool blocked = QFileInfo::exists(hold) || QFileInfo::exists(fixtureRoot.filePath("fail-storage-" + action));
        const auto root = fixtureRoot.absolutePath();
        QJsonObject result;
        if (action == "Inspect")
            result = {{"root", root}, {"discovery", root}, {"source", "profile"}, {"artifactsRoot", root},
                      {"repositories", QJsonArray{QJsonObject{{"id", "fixture"}, {"checkout", root},
                       {"worktrees", QJsonArray{root}}, {"health", "PASS"}, {"bytes", 123}}}}};
        else if (action == "Configure")
            result = {{"fingerprint", QString(64, 'a')}, {"plan", QJsonObject{{"affected", QJsonArray{root}}}}};
        else if (action == "List")
            result = {{"root", root}, {"items", QJsonArray{}}};
        const QJsonObject reply = blocked ? QJsonObject{{"status", "BLOCKED"}, {"reason", "Fixture storage error."}}
                                          : QJsonObject{{"status", "PASS"}, {"result", result}};
        const auto output = QJsonDocument(reply).toJson(QJsonDocument::Compact);
        std::fwrite(output.constData(), 1, output.size(), stdout);
        return blocked ? 1 : 0;
    }
    const bool trace = QFileInfo::exists(fixtureRoot.filePath("trace-background"));
    if (trace) {
        QFile log(fixtureRoot.filePath("background-requests.log"));
        if (log.open(QIODevice::Append))
            log.write((action.isEmpty() ? "query:" + get("-Query") : "action:" + action).toUtf8() + '\n');
    }
    if (action == "Discover" && QFileInfo::exists(fixtureRoot.filePath("delay-overview-discovery"))) {
        QThread::msleep(1200);
        QFile completed(fixtureRoot.filePath("delayed-discovery-finished"));
        if (!completed.open(QIODevice::WriteOnly)) return 74;
    }
    if (action == "ConfigurationChoices" || action == "ProfileChoices") {
        const QDir root(get("-Repository"));
        const auto head = root.dirName() == "Other checkout" ? QString(40, 'c') : QString(40, 'a');
        const auto previous = QString(40, 'b');
        const QJsonObject result{
            {"head", head},
            {"commits", QJsonArray{QJsonObject{{"hash", head}, {"date", "2026-12-19"}, {"subject", "Current fixture"}},
                                  QJsonObject{{"hash", previous}, {"date", "2026-12-18"}, {"subject", "Previous fixture"}}}},
            {"profiles", QJsonArray{
                QJsonObject{{"path", root.filePath("current.json")}, {"revision", head}, {"checkCount", 2}},
                QJsonObject{{"path", root.filePath("previous.json")}, {"revision", previous}, {"checkCount", 4}}}}};
        const auto output = QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"status", "PASS"}, {"result", result}})
            .toJson(QJsonDocument::Compact);
        std::fwrite(output.constData(), 1, output.size(), stdout);
        return 0;
    }
    if (!action.isEmpty()) {
        const auto root = QDir(get("-Repository"));
        if (QFileInfo::exists(root.filePath("testing-layout-fixture"))) {
            QByteArray input;
            char bytes[1024];
            for (size_t read = 0; (read = std::fread(bytes, 1, sizeof(bytes), stdin)) > 0;)
                input.append(bytes, read);
            const auto request = QJsonDocument::fromJson(input).object();
            const auto runId = request.value("runId").toString();
            const auto fingerprint = QString(64, 'd');
            const auto cancelFile = root.filePath("testing-cancel-" + runId);
            const auto successful = QString(32, 'a');
            const auto failed = QString(32, 'b');
            QString status = "PASS";
            QString reason;
            QJsonObject result;
            const auto report = [&](const QString &id) {
                return QJsonObject{{"runId", id}, {"checkId", id == failed ? "other-check" : "cargo-test"},
                    {"revision", get("-Revision")}, {"status", id == failed ? "FAIL" : "PASS"}, {"state", "Finished"},
                    {"reportPath", root.filePath("source-report.json")}, {"startedAt", "2026-12-16T00:59:59Z"},
                    {"completedAt", "2026-12-16T01:00:00Z"},
                    {"durationMs", id == failed ? 2050 : 980},
                    {"counts", QJsonObject{{"total", 3}, {"passed", 2}, {"failed", id == failed ? 1 : 0},
                        {"skipped", id == failed ? 0 : 1}}},
                    {"steps", QJsonArray{QJsonObject{{"id", "check"}, {"state", "Finished"}, {"exitCode", id == failed ? 1 : 0},
                        {"durationMs", 760}, {"stdout", QJsonObject{{"path", "fixture/stdout.log"}, {"excerpt", "Fixture stdout"}}},
                        {"stderr", QJsonObject{{"path", "fixture/stderr.log"}, {"excerpt", "Fixture stderr"}}}}}}};
            };
            if (action == "Discover") {
                QThread::msleep(220);
                if (QFileInfo::exists(root.filePath("fail-testing-discovery"))) {
                    status = "BLOCKED";
                    reason = "Fixture discovery unavailable.";
                } else {
                    result = {{"capabilities", QJsonArray{
                        QJsonObject{{"id", "rust-test"}, {"label", "Rust documentation checker"}, {"kind", "test"},
                            {"availability", "BLOCKED"}, {"integration", "native"},
                            {"reason", "Documentation sources missing."}, {"prerequisites", QJsonArray{"Pinned revision"}}},
                        QJsonObject{{"id", "cargo-test"}, {"label", "Cargo tests"}, {"kind", "test"},
                            {"availability", "AVAILABLE"}, {"integration", "native"}, {"prerequisites", QJsonArray{"Reviewed tool"}}},
                        QJsonObject{{"id", "clippy"}, {"label", "Clippy"}, {"kind", "analysis"},
                            {"availability", "NOT_RUN"}, {"integration", "fixture-only"}},
                        QJsonObject{{"id", "separate-check"}, {"label", "Separate check"}, {"kind", "test"},
                            {"availability", "NOT_RUN"}, {"integration", "separate"}},
                        QJsonObject{{"id", "benchmark"}, {"kind", "software-benchmark"}, {"availability", "AVAILABLE"}}}}};
                }
            } else if (action == "Preview") {
                if (request.value("checkId") != "cargo-test") return 64;
                if (QFileInfo::exists(root.filePath("block-testing-preview"))) {
                    status = "BLOCKED";
                    reason = "Reviewed dependency is unavailable.";
                } else {
                    result = {{"fingerprint", fingerprint}, {"commands", QJsonArray{"reviewed fixture command"}}};
                }
            } else if (action == "Run") {
                if (request.value("checkId") != "cargo-test" || request.value("fingerprint") != fingerprint
                    || request.value("authorized") != true || runId.isEmpty()) return 64;
                for (int attempt = 0; attempt < 50 && !QFileInfo::exists(cancelFile); ++attempt)
                    QThread::msleep(60);
                if (QFile::remove(cancelFile)) {
                    status = "CANCELLED";
                    reason = "Fixture cancellation observed.";
                } else {
                    result = report(runId);
                }
            } else if (action == "Cancel") {
                QFile file(cancelFile);
                if (runId.isEmpty() || !file.open(QIODevice::WriteOnly)) return 64;
                result = {{"state", "Cancelling"}};
            } else if (action == "Status") {
                result = runId == successful || runId == failed ? report(runId) : QJsonObject{{"state", "Running"}};
            } else if (action == "History") {
                QThread::msleep(220);
                if (QFileInfo::exists(root.filePath("fail-testing-history"))) {
                    status = "BLOCKED";
                    reason = "Fixture report inventory unavailable.";
                } else {
                    QJsonArray reports;
                    if (!QFileInfo::exists(root.filePath("empty-testing-history"))) {
                        reports = {report(successful), report(failed)};
                        if (QFileInfo::exists(root.filePath("include-error-testing-history")))
                            reports.append(QJsonObject{{"runId", QString(32, 'e')}, {"checkId", "error-check"},
                                {"revision", get("-Revision")}, {"status", "FAIL"}, {"state", "Error"}});
                    }
                    result = {{"runs", reports}};
                }
            } else if (action == "Export") {
                if (runId != successful && runId != failed) return 64;
                result = {{"report", report(runId)}};
            }
            const auto output = QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"status", status},
                {"reason", reason}, {"result", result}}).toJson(QJsonDocument::Compact);
            std::fwrite(output.constData(), 1, output.size(), stdout);
            return 0;
        }
        if ((action == "SyncStatus" || action == "Run") && QFileInfo::exists(root.filePath("slow-workflow")))
            QThread::msleep(2500);
        if (action == "List" && QFileInfo::exists(root.filePath("slow-planning-list")))
            QThread::msleep(900);
        QJsonObject result;
        if (action == "List")
            result = {{"basis", QString(64, 'a')}, {"records", QJsonArray{}}};
        if ((action == "List" || action == "Read") && QFileInfo::exists(root.filePath("planning-tree-fixture"))) {
            const bool revised = QFileInfo::exists(root.filePath("revised-planning-tree"));
            const auto basis = QString(64, revised ? 'b' : 'a');
            QJsonArray records{QJsonObject{{"id", "roadmap"}, {"kind", "roadmap"}, {"title", "Roadmap"}},
                QJsonObject{{"id", "milestone"}, {"kind", "milestone"}, {"title", "Milestone"}, {"parentId", "roadmap"}},
                QJsonObject{{"id", "roadmap-b"}, {"kind", "roadmap"}, {"title", "Roadmap B"}},
                QJsonObject{{"id", "milestone-b"}, {"kind", "milestone"}, {"title", "Milestone B"}, {"parentId", "roadmap-b"}},
                QJsonObject{{"id", "milestone-empty"}, {"kind", "milestone"}, {"title", "Empty milestone"}, {"parentId", "roadmap-b"}},
                QJsonObject{{"id", "orphan-plan"}, {"kind", "plan"}, {"title", "Orphan plan"}, {"parentId", "missing-milestone"}},
                QJsonObject{{"id", "b-archived"}, {"kind", "plan"}, {"title", "Archived plan"}, {"parentId", "milestone-b"}, {"lifecycle", "archived"}},
                QJsonObject{{"id", "b-wrong-kind"}, {"kind", "milestone"}, {"title", "Invalid child kind"}, {"parentId", "milestone-b"}},
                QJsonObject{{"id", "b-alpha"}, {"kind", "plan"}, {"title", "Alpha plan"}, {"parentId", "milestone-b"}, {"order", 2}},
                QJsonObject{{"id", "b-zulu"}, {"kind", "plan"}, {"title", "Zulu plan"}, {"parentId", "milestone-b"},
                    {"repository", "cirnet-testing"}, {"status", "approved"}, {"order", 1}}};
            if (revised)
                records.append(QJsonObject{{"id", "b-new"}, {"kind", "plan"}, {"title", "New plan"}, {"parentId", "milestone-b"}, {"order", 3}});
            QJsonArray metrics;
            for (int i = 0; i < 400; ++i) {
                const auto id = QString("plan-%1").arg(i);
                const auto repo = i == 399 ? "another/cirnet-testing" : i % 2 == 0 ? "cirnet-testing" : "cirnetlab/cirnet-testing";
                QJsonObject plan{{"id", id}, {"kind", "plan"}, {"title", id}, {"repository", repo},
                                 {"order", i}, {"status", "approved"}, {"parentId", i < 399 ? "milestone" : ""}};
                records.append(plan);
                metrics.append(QJsonObject{{"id", id}, {"state", i == 1 && !revised ? "verified" : i == 1 || i == 2 ? "reverification-needed" : "unverified"}});
            }
            records.append(QJsonObject{{"id", "retired-roadmap"}, {"title", "Retired roadmap"},
                {"kind", "roadmap"}, {"lifecycle", "archived"}});
            metrics.append(QJsonObject{{"id", "b-zulu"}, {"state", "verified"}});
            if (action == "List") {
                result.insert("basis", basis);
                result.insert("records", records);
                result.insert("planningState", QJsonObject{{"planMetrics", metrics}});
            } else {
                QByteArray input;
                char chunk[1024];
                for (size_t read = 0; (read = std::fread(chunk, 1, sizeof(chunk), stdin)) > 0;)
                    input.append(chunk, read);
                const auto id = QJsonDocument::fromJson(input).object().value("id");
                QJsonObject record, metric;
                for (const auto &item : records)
                    if (item.toObject().value("id") == id) record = item.toObject();
                for (const auto &item : metrics)
                    if (item.toObject().value("id") == id) metric = item.toObject();
                if (record.isEmpty()) return 64;
                QJsonObject metadata{{"revisionNumber", 1}};
                if (id == "b-zulu") {
                    const auto path = QStringLiteral("docs/development/workspace/planning/reference/behavior.md");
                    record.insert("references", QJsonArray{path});
                    metadata.insert("referenceProvenance", QJsonObject{{path, QJsonObject{
                        {"source", "management-worktree"}, {"sha256", QString(64, '9')}}}});
                }
                result = {{"basis", basis}, {"record", record}, {"recordMeta", metadata},
                    {"lifecycle", record.value("lifecycle").toString("active")}, {"planMetric", metric}};
            }
        }
        if (action == "List" && QFileInfo::exists(root.filePath("localized-progress"))) {
            const QJsonObject entry{{"status", "verified"}, {"summary", "Verified the translated filter captions."}};
            result.insert("progress", QJsonArray{QJsonObject{{"planId", "localized-text"},
                {"repository", "cirnet-testing"}, {"recordedAt", "2026-12-16T01:00:00.0000000Z"}, {"entry", entry}}});
        }
        if (action == "List" && QFileInfo::exists(root.filePath("activity-progress"))) {
            const QJsonObject active{{"id", "activity-active"}, {"status", "verified"}, {"summary", "Applied an update"}};
            const QJsonObject archived{{"id", "activity-archived"}, {"status", "implemented"}, {"summary", "Historical update"}};
            result.insert("progress", QJsonArray{
                QJsonObject{{"planId", "activity-plan"}, {"planTitle", "Original plan title"}, {"planLifecycle", "active"},
                            {"repository", "cirnet-testing"}, {"recordedAt", "2026-12-16T01:00:00.0000000Z"}, {"entry", active}},
                QJsonObject{{"planId", "archived-plan"}, {"planTitle", "Archived plan title"}, {"planLifecycle", "archived"},
                            {"repository", "cirnetlab/cirnet-testing"}, {"recordedAt", "2026-12-16T02:00:00.0000000Z"}, {"entry", archived}}
            });
        }
        if (action == "SyncStatus")
            result = {{"state", "modified"}, {"canCommit", true}, {"canPush", false},
                      {"pendingRecordIds", QJsonArray{"plan-01"}}};
        if (action == "SyncStatus" && QFileInfo::exists(root.filePath("planning-conflict")))
            result = {{"state", "conflicting"}, {"canCommit", false}, {"canPush", false},
                      {"pendingRecordIds", QJsonArray{}}, {"reason", "Local planning history diverged."}};
        if (action == "PreviewPublication")
            result = {{"fingerprint", QString(64, 'b')}, {"operation", "commit"}, {"recordIds", QJsonArray{"plan-01"}}};
        if (action == "Publish") {
            QByteArray input;
            char chunk[1024];
            for (size_t read = 0; (read = std::fread(chunk, 1, sizeof(chunk), stdin)) > 0;)
                input.append(chunk, read);
            const auto request = QJsonDocument::fromJson(input).object();
            if (request.value("operation") != "commit" || request.value("fingerprint").toString() != QString(64, 'b')
                || request.value("recordIds").toArray() != QJsonArray{"plan-01"} || !request.value("confirmOwner").toBool())
                return 64;
            QThread::msleep(650);
            result = {{"state", "published"}};
        }
        if (action == "Discover" && get("-ProductProfile").endsWith("reviewed-product.json"))
            result = {{"capabilities", QJsonArray{QJsonObject{{"id", "product-checked-test"}, {"kind", "test"},
                       {"availability", "AVAILABLE"}, {"label", "Product test"}}}}};
        if (action == "Discover" && trace)
            result = {{"capabilities", QJsonArray{
                QJsonObject{{"id", "background-test"}, {"kind", "test"}, {"availability", "AVAILABLE"}},
                QJsonObject{{"id", "background-benchmark"}, {"kind", "software-benchmark"}, {"availability", "AVAILABLE"}}}}};
        if (action == "Discover" && QFileInfo::exists(root.filePath("overview-blocked-workloads"))) {
            auto checks = result.value("capabilities").toArray();
            checks.append(QJsonObject{{"id", "blocked-test"}, {"label", "Blocked product test"}, {"kind", "test"},
                {"availability", "BLOCKED"}, {"integration", "native"}, {"reason", "Product test prerequisite missing"}});
            checks.append(QJsonObject{{"id", "blocked-benchmark"}, {"label", "Blocked product benchmark"}, {"kind", "software-benchmark"},
                {"availability", "BLOCKED"}, {"integration", "native"}, {"reason", "Product benchmark prerequisite missing"}});
            result.insert("capabilities", checks);
        }
        const bool benchmarkLayout = QFileInfo::exists(root.filePath("benchmark-layout-fixture"));
        const bool singleObservation = QFileInfo::exists(root.filePath("benchmark-single-observation-fixture"));
        if (benchmarkLayout && action == "Discover")
            result = {{"capabilities", QJsonArray{QJsonObject{{"id", "benchmark-layout"},
                {"label", "Benchmark layout fixture"}, {"kind", "software-benchmark"}, {"availability", "AVAILABLE"}}}}};
        if (action == "Preview")
            result = {{"fingerprint", QString(64, 'd')}};
        if (action == "Preview" && (trace || benchmarkLayout)) {
            const QJsonObject command{{"id", "measure"}, {"executable", "fixture-benchmark"},
                                      {"arguments", QJsonArray{"--sample"}}, {"repetitions", 6},
                                      {"timeoutSeconds", 30}};
            result.insert("commands", QJsonArray{command});
            result.insert("benchmark", QJsonObject{{"warmupCount", 1}, {"sampleCount", 5}});
        }
        if (action == "Run")
            result = {{"counts", QJsonObject{{"total", 1}, {"passed", 1}, {"failed", 0}}},
                      {"steps", QJsonArray{QJsonObject{{"id", "test"}, {"state", "Finished"},
                          {"stdout", QJsonObject{{"path", "fixture/stdout.log"}, {"excerpt", "1 case passed"}}}}}},
                      {"diagnostics", QJsonArray{QJsonObject{{"message", "Fixture diagnostic"}}}},
                      {"reportPath", "fixture/report.json"}};
        if (benchmarkLayout && !singleObservation && action == "Run")
            result.insert("benchmark", QJsonObject{{"measurementStatus", "MEASURED"}, {"sampleCount", 5},
                {"warmupCount", 1}, {"minMs", 8}, {"medianMs", 12}, {"meanMs", 12.4}, {"maxMs", 16},
                {"p95Ms", 16}, {"standardDeviationMs", 2.7}, {"samplesMs", QJsonArray{8, 12, 12, 14, 16}}});
        if (singleObservation && action == "Run") {
            result.insert("counts", QJsonObject{{"total",42},{"passed",25},{"failed",17}});
            result.insert("steps",QJsonArray{QJsonObject{{"id","failed-warmup"},{"state","Finished"},
                {"durationMs",2818.7},{"resources",QJsonObject{{"cpuMs",8658.9},{"majorPageFaults",0}}}}});
            const auto folder = root.filePath(QString(32,'f'));
            QDir().mkpath(folder);
            QFile log(QDir(folder).filePath("run-events.jsonl"));
            if (log.open(QIODevice::WriteOnly|QIODevice::Truncate))
                log.write("{\"event\":\"run-start\"}\n");
            log.close();
            result.insert("logPath",log.fileName());
        }
        if (action == "Activity" || action == "Status" || action == "History") {
            QByteArray input;
            char bytes[1024];
            for (size_t read = 0; (read = std::fread(bytes, 1, sizeof(bytes), stdin)) > 0;)
                input.append(bytes, read);
            const auto request = QJsonDocument::fromJson(input).object();
            const auto repo = get("-Repository");
            const auto revision = get("-Revision");
            const bool overview = QFileInfo::exists(QDir(repo).filePath("overview-fixture"));
            const auto measurement = [](const QString &key, double median) {
                return QJsonObject{{"compatibilityKey", key}, {"medianMs", median},
                                   {"measurementStatus", "MEASURED"}, {"unit", "ms"}};
            };
            QJsonArray runs;
            const auto add = [&](char id, const QString &check, const QString &kind, const QString &status,
                                 const QString &time, const QJsonObject &metrics = {}) {
                const bool active = status == "NOT_RUN";
                runs.append(QJsonObject{{"runId", QString(32, id)}, {"checkId", check}, {"kind", kind},
                    {"status", status}, {"state", active ? "Running" : "Finished"}, {"completed", !active},
                    {"revision", revision}, {"repository", repo}, {"startedAt", time},
                    {"completedAt", active ? QString{} : time}, {"durationMs", 3700}, {"completedSteps", 1},
                    {"totalSteps", 2}, {"reportPath", active ? QString{} : "fixture/report.json"}, {"benchmark", metrics}});
            };
            auto sampled = measurement("compatible", 20);
            QJsonArray samples;
            for (int sample = 1; sample <= 103; ++sample) samples.append(sample * 0.25);
            sampled.insert("samplesMs", samples);
            sampled.insert("sampleCount", samples.size());
            sampled.insert("warmupCount", 3);
            add('a', "software-workload", "software-benchmark", "PASS", "2026-12-08T01:00:00Z", sampled);
            add('b', "software-workload", "software-benchmark", "PASS", "2026-12-08T02:00:00Z", measurement("compatible", 15));
            add('c', "software-workload", "software-benchmark", "PASS", "2026-12-08T03:00:00Z", measurement("incompatible", 2));
            add('d', "live-test", "test", QFileInfo::exists(QDir(repo).filePath("finish-live-test")) ? "PASS" : "NOT_RUN",
                "2026-12-08T04:00:00Z");
            if (overview) add('e', "integration-test", "test", "FAIL", "2026-12-08T05:00:00Z");
            QJsonArray filtered;
            const auto search = request.value("search").toString();
            const auto kind = request.value("kind").toString();
            const auto status = request.value("status").toString();
            for (const auto &value : runs) {
                const auto row = value.toObject();
                const auto id = row.value("runId").toString();
                if (action == "Status" && request.value("runId") == id) result = row;
                if ((kind.isEmpty() || row.value("kind") == kind) && (status.isEmpty() || row.value("status") == status) &&
                    (id + ' ' + row.value("checkId").toString()).contains(search, Qt::CaseInsensitive))
                    filtered.append(row);
            }
            if (action == "History") result = {{"runs", runs}};
            if (action == "Activity") {
                int active = 0, passed = 0;
                QJsonArray pair;
                for (int index = filtered.size() - 1; index >= 0; --index) {
                    const auto row = filtered.at(index).toObject();
                    active += row.value("state") == "Running";
                    passed += row.value("kind") == "test" && row.value("status") == "PASS";
                    const auto metric = row.value("benchmark").toObject();
                    if (metric.value("compatibilityKey") == "compatible")
                        pair.append(QJsonObject{{"runId", row.value("runId")}, {"workload", row.value("checkId")},
                                                {"medianMs", metric.value("medianMs")}});
                }
                if (pair.size() != 2 || overview) pair = {};
                const QJsonArray issues = overview ? QJsonArray{QJsonObject{
                    {"runId", QString(32, 'e')}, {"checkId", "integration-test"}, {"repository", repo}, {"kind", "test"}, {"status", "FAIL"}}} : QJsonArray{};
                auto overviewIssues = issues;
                if (overview) overviewIssues.append(QJsonObject{{"runId", QString(32, 'b')}, {"checkId", "software-workload"},
                    {"repository", repo}, {"kind", "software-benchmark"}, {"status", "BASELINE"}});
                QJsonArray visible, recentCompletions;
                int running = 0;
                const auto state = request.value("state").toString();
                const auto lifecycle = request.value("lifecycle").toString();
                for (const auto &value : filtered) {
                    const auto row = value.toObject();
                    const bool completed = row.value("completed").toBool();
                    if (state == "monitoring" && completed) {
                        if (row.value("runId") == QString(32, 'd')) recentCompletions.append(row);
                        continue;
                    }
                    if (state == "monitoring") {
                        ++running;
                        if (!lifecycle.isEmpty() && row.value("state") != lifecycle) continue;
                    }
                    if (state != "completed" || completed) visible.append(row);
                }
                result = {{"runs", visible}, {"total", visible.size()}, {"nextOffset", QJsonValue{}},
                          {"recentCompletions", recentCompletions},
                          {"lifecycleCounts", QJsonObject{{"Running", running}, {"Cancelling", 0}, {"Interrupted", 0}}},
                          {"summary", QJsonObject{{"active", active}, {"testsPassed", passed}, {"testsDecided", passed},
                              {"benchmarkPair", pair}, {"currentBenchmarkNeedsBaseline", overview},
                              {"currentBenchmarksMeasured", overview ? 1 : 0}, {"currentTestFailures", issues.size()},
                              {"currentBenchmarkFailures", 0}, {"currentBenchmarkRegressions", 0},
                              {"currentBenchmarkMissingBaselines", overview ? 1 : 0},
                              {"currentTestRun", overview ? issues.first().toObject() : QJsonObject{}},
                              {"overviewIssues", overviewIssues}, {"overviewIssueCount", overviewIssues.size()},
                              {"workingIssues", issues}, {"workingIssueCount", issues.size()},
                              {"currentMissingBaselines", overview ? QJsonArray{QJsonObject{
                                  {"repository", repo}, {"runId", QString(32, 'b')}, {"workload", "software-workload"}}} : QJsonArray{}},
                              {"currentRevision", revision}, {"currentTestsPassed", passed},
                              {"currentFailures", issues.size()}, {"currentIssues", issues}}},
                          {"observedAt", "2026-12-08T04:01:00Z"}};
            }
        }
        QString verdict = "PASS";
        if (action == "Run") {
            if (singleObservation) verdict = "FAIL";
            QFile outcome(root.filePath("fixture-run-outcome"));
            if (outcome.open(QIODevice::ReadOnly)) verdict = QString::fromUtf8(outcome.readAll());
        }
        const auto json = QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"status", verdict}, {"result", result}})
            .toJson(QJsonDocument::Compact);
        std::fwrite(json.constData(), 1, json.size(), stdout);
        return 0;
    }
    const auto query = get("-Query");
    if (query == "Continuity" && QFileInfo::exists(fixtureRoot.filePath("slow-background-continuity")))
        QThread::msleep(1800);
    if (query == "Slow") {
        QThread::msleep(5000);
        return 0;
    }
    if (query == "Crash")
        return 12;
    if (query == "Large") {
        const QByteArray data(3 * 1024 * 1024, 'x');
        std::fwrite(data.constData(), 1, data.size(), stdout);
        return 0;
    }
    if (query == "Malformed") {
        std::fputs("{", stdout);
        return 0;
    }
    QJsonArray entries;
    const auto profile = get("-Profile");
    if (QFileInfo::exists(fixtureRoot.filePath("reference-library-fixture"))) {
        const auto row = [](const QString &id, const QString &key, const QString &category, const QString &language,
                            const QString &title, const QString &path, bool available = true) {
            return QJsonObject{{"id", id}, {"key", key}, {"category", category}, {"language", language},
                               {"title", title}, {"path", path}, {"available", available}};
        };
        const QJsonArray references{
            row("AGENTS.md", "AGENTS.md", "instructions", "en", "Agent instructions", "AGENTS.md"),
            row("architecture", "architecture", "policies", "en", "Architecture policy", "en/policies/architecture.md"),
            row("vi-architecture", "architecture", "policies", "vi", "Chính sách kiến trúc", "vi/policies/architecture.md"),
            row("coding", "coding", "rules", "en", "Coding rules", "en/rules/coding.md"),
            row("verification-skill", "verification-skill", "skills", "en", "Verification", "en/skills/verification/SKILL.md"),
            row("vi-verification-skill", "verification-skill", "skills", "vi", "Kiểm chứng", "vi/skills/verification/SKILL.md", false),
            row("continuity", "continuity", "docs", "en", "Continuity", "en/docs/task-continuity.md"),
            QJsonObject{{"id", "reference:en/skills/README.md"}, {"key", "skills/README.md"},
                {"category", "skills"}, {"language", "en"}, {"title", "Skill directory index"},
                {"path", "en/skills/README.md"}, {"navigationIndex", true}, {"available", true}},
            QJsonObject{{"id", "reference:en/skills/verification/examples/README.md"}, {"key", "skills/verification/examples/README.md"},
                {"category", "skills"}, {"language", "en"}, {"title", "README"}, {"available", true},
                {"path", "en/skills/verification/examples/README.md"}, {"groups", QJsonArray{"Verification", "Examples"}}}
        };
        if (query == "Rules") {
            QFile trace(fixtureRoot.filePath("reference-requests.log"));
            if (trace.open(QIODevice::Append)) trace.write("Rules\n");
            entries.append(QJsonObject{{"id", "Technical references"}, {"status", "PASS"}, {"data", references}});
        }
        if (query == "Document") {
            const auto id = get("-Record");
            QFile trace(fixtureRoot.filePath("reference-requests.log"));
            if (trace.open(QIODevice::Append)) trace.write(id.toUtf8() + '\n');
            trace.close();
            if (id == "architecture") QThread::msleep(500);
            for (const auto &value : references) {
                const auto reference = value.toObject();
                if (reference.value("id") != id || !reference.value("available").toBool()) continue;
                QString markdown = "# " + reference.value("title").toString() + "\n\nPinned " + get("-Revision").left(8)
                    + "\n\nGlobal navigation marker\n\n| Column | Value |\n| --- | --- |\n| A | B |"
                      "\n\n```text\nReference example\n```\n\n<img src=\"file:///local.png\">\n";
                for (int i = 0; i < 40; ++i) markdown += "\nReference paragraph " + QString::number(i) + "\n";
                entries.append(QJsonObject{{"id", "Committed document"}, {"status", "PASS"},
                    {"data", QJsonObject{{"text", markdown}, {"path", reference.value("path")}, {"sha256", QString(64, 'c')},
                                         {"revision", get("-Revision")}}}});
                break;
            }
        }
        if (query == "SearchDocuments")
            entries.append(QJsonObject{{"id", "Searchable documents"}, {"status", "PASS"},
                {"data", QJsonObject{{"incomplete", get("-Revision") != QString(40, 'a')}, {"referenceCatalogAvailable", true},
                    {"indexedReferences", 1}, {"referenceTotal", get("-Revision") == QString(40, 'a') ? 1 : 2},
                    {"documents", QJsonArray{QJsonObject{{"route", "Rules"}, {"id", "vi-architecture"},
                    {"title", "Chính sách kiến trúc"}, {"path", "vi/policies/architecture.md"}, {"text", "Global navigation marker"}}}}}}});
    }
    if (query == "Overview" && !profile.isEmpty()) {
        if (QFileInfo::exists(profile)) {
            entries.append(QJsonObject{{"id", "Validation"}, {"status", "BLOCKED"}, {"reason", "Engine unavailable"}});
        } else {
            entries.append(QJsonObject{{"id", "Validation"}, {"status", "PASS"},
                {"data", QJsonObject{{"recordCount", 5}, {"taskCount", 2}, {"readyCount", 1}}}});
        }
    }
    const bool unified = QFileInfo::exists(fixtureRoot.filePath("overview-fixture"));
    if (query == "WorkingPlans" && unified && QFileInfo::exists(profile)) {
        entries.append(QJsonObject{{"id", "Working plans"}, {"status", "BLOCKED"}, {"reason", "Ledger unavailable"}});
    } else if (query == "WorkingPlans" && (profile.isEmpty() || unified)
               && QFileInfo::exists(fixtureRoot.filePath("large-catalog"))) {
        const auto repository = fixtureRoot.dirName();
        const QJsonArray plans{
            QJsonObject{{"id", "active-plan"}, {"title", "Integration work"}, {"state", "blocked"},
                {"repository", repository}, {"parentId", "roadmap"}, {"criteriaPassed", 1}, {"criteriaTotal", 3}},
            QJsonObject{{"id", "review-plan"}, {"title", "Review test evidence"}, {"state", "verified"},
                {"repository", repository}, {"parentId", "roadmap"}, {"criteriaPassed", 1}, {"criteriaTotal", 1},
                {"recent", QJsonObject{{"recordedAt", "2026-12-08T02:00:00Z"},
                                      {"summary", "Technical verification recorded"}, {"status", "verified"}}}}
        };
        const QJsonArray roadmaps{QJsonObject{{"id", "roadmap"}, {"kind", "roadmap"}, {"title", "Development"}}};
        entries.append(QJsonObject{{"id", "Working plans"}, {"status", "PASS"}, {"data", QJsonObject{
            {"activePlans", 1}, {"blockedPlans", 1}, {"technicallyVerifiedPlans", 1},
            {"criteriaPassed", 2}, {"criteriaTotal", 4}, {"ownerAcceptance", QJsonValue{}},
            {"planMetrics", plans}, {"roadmapProgress", roadmaps}}}});
    }
    if (query == "Continuity" && QFileInfo::exists(fixtureRoot.filePath("checkpoint-workspace"))) {
        const auto record = get("-Record");
        QFile trace(fixtureRoot.filePath("checkpoint-requests.log"));
        if (trace.open(QIODevice::WriteOnly | QIODevice::Append))
            trace.write(record.isEmpty() ? QByteArray("discover\n") : record.toUtf8() + '\n');
        const auto first = QString(32, 'a');
        QJsonArray candidates{
            QJsonObject{{"TaskId", "first-task"}, {"CheckpointId", first}, {"AgentFamily", "codex"},
                        {"SavedAtUnixMs", 1780000000000LL}},
            QJsonObject{{"TaskId", "claude-task"}, {"CheckpointId", QString(32, 'b')}, {"AgentFamily", "claude-code"},
                        {"SavedAtUnixMs", 1770000000000LL}},
            QJsonObject{{"TaskId", "ambiguous-task"}, {"CheckpointId", QString(32, 'c')}, {"AgentFamily", "codex"},
                        {"SavedAtUnixMs", 1760000000000LL}, {"Ambiguous", true}}
        };
        QJsonObject data{{"repository", get("-Repository")}, {"discovery", QJsonObject{{"Status", "AMBIGUOUS"},
                         {"Candidates", candidates}}}};
        const bool blocked = !record.isEmpty() && record != "codex@first-task@" + first;
        if (!record.isEmpty() && !blocked) {
            QThread::msleep(180);
            const QJsonObject snapshot{{"head", QString(40, 'd')}, {"branch", "main"}};
            const QJsonObject git{{"Matches", true}, {"Recorded", snapshot}, {"Current", snapshot},
                {"Changes", QJsonObject{{"Files", QJsonObject{{"fixture/changed.txt", "modified"}}}}}};
            const QJsonObject reference{{"path", "fixture/rules.md"}, {"kind", "rules"}, {"repository", "primary"},
                {"revision", QString(40, 'a')}, {"sha256", QString(64, 'e')}};
            const QJsonObject review{{"status", "FAIL"}, {"origin", "declared-human-review"},
                {"evidence", QJsonObject{{"fixture/review.txt", QString(64, 'f')}}}};
            data.insert("verification", QJsonObject{{"TaskId", "first-task"}, {"CheckpointId", first},
                {"AgentFamily", "codex"}, {"IntegrityStatus", "PASS"}, {"EvidenceStatus", "FAIL"},
                {"Ready", true}, {"AcceptanceReady", false}, {"RecoveryOnly", true}, {"CanContinue", false},
                {"Progress", "Fixture saved progress"}, {"Git", git}, {"ReferenceProblems", QJsonArray{}},
                {"References", QJsonObject{{"documents", QJsonArray{reference}}}},
                {"Acceptance", QJsonArray{QJsonObject{{"Id", "criterion-a"}, {"Status", "FAIL"},
                    {"ReviewStatus", "FAIL"}, {"RecordedReview", review}}}},
                {"CompletedWork", QJsonObject{{"Status", "NOT_RUN"}, {"Reason", "review-required"}}},
                {"ProgressReconciliation", QJsonObject{{"priorCheckpointId", QString(32, '1')},
                    {"sections", QJsonArray{"Decisions"}}, {"reason", "Fixture reconciliation"}}},
                {"Checks", QJsonArray{QJsonObject{{"Id", "build"}, {"Status", "PASS"}}}}});
        }
        entries.append(QJsonObject{{"id", "Task Continuity"}, {"status", blocked ? "BLOCKED" : "PASS"}, {"data", data}});
    } else if (query == "Continuity" && unified) {
        const QJsonArray candidates{QJsonObject{{"TaskId", "unfinished-task"}, {"CheckpointId", QString(32, 'f')},
                                               {"AgentFamily", "codex"}}};
        entries.append(QJsonObject{{"id", "Task Continuity"}, {"status", "PASS"}, {"data", QJsonObject{
            {"discovery", QJsonObject{{"Status", "SELECTED"}, {"Candidates", candidates}}}}}});
    }
    if (query == "Evidence" && QFileInfo::exists(profile))
        return 12;
    if (query == "Evidence") {
        const QJsonObject agent{{"mode", "Bound test report"}};
        const QJsonObject domains{{"agentBenchmark", agent}};
        QJsonObject report{{"domains", domains}};
        if (profile.endsWith("scope-evidence.json")) {
            report.insert("repository", get("-Repository"));
            report.insert("candidate", get("-Revision"));
            const bool pending = QFileInfo::exists(fixtureRoot.filePath("pending-owner-review"));
            report.insert("acceptance", QJsonObject{{"ownerAccepted", !pending}, {"readyForOwnerAcceptance", pending}});
            report = {{"schemaVersion", 1}, {"authority", "quality-read-model"}, {"status", "PASS"}, {"result", report}};
        }
        entries.append(QJsonObject{{"id", "Evidence report"}, {"status", "PASS"}, {"data", report}});
    }
    if (query == "Tasks") {
        QJsonArray records{
            QJsonObject{{"id", "NV-001"}, {"title", "Preparation"}, {"state", "blocked"}},
            QJsonObject{{"id", "NV-002"}, {"title", "Integration"}, {"state", "in-review"},
                        {"executionSha256", QString(64, 'b')}}
        };
        if (QFileInfo::exists(QDir(get("-Repository")).filePath("large-catalog")))
            for (int i = 0; i < 4000; ++i)
                records.append(QJsonObject{{"id", "extra-" + QString::number(i)},
                                           {"title", "Additional task " + QString::number(i)}, {"state", "active"}});
        entries.append(QJsonObject{{"id", "Tasks"}, {"status", "PASS"}, {"data", records}});
    }
    if (query == "Task") {
        entries.append(QJsonObject{{"id", "Task source"}, {"status", "PASS"},
                                   {"data", QJsonObject{{"text", "## Requirements from test snapshot\n\nBody with **emphasis** and `code`.\n\n![Pinned image](local.png)"},
                                                        {"path", "tasks/nv-002.md"}, {"sha256", QString(64, 'c')}}}});
    }
    if (query == "TaskHandoff" || query == "TaskVerification") {
        const auto expected = QStringLiteral("NV-002@") + QString(64, 'b');
        const auto result = get("-Record") == expected ? query + " selected task" : "Mismatched task digest";
        entries.append(QJsonObject{{"id", query}, {"status", "PASS"},
                                   {"data", QJsonObject{{"text", result}}}});
    }
    const QJsonObject response{
        {"schemaVersion", query == "Unsupported" ? 2 : 1},
        {"repository", get("-Repository")},
        {"revision", query == "Mismatch" ? "old" : get("-Revision")},
        {"query", query},
        {"mode", arguments.contains("-FixtureMode") ? "fixture" : "actual"},
        {"record", get("-Record")},
        {"observedUtc", "2026-12-08T01:02:03.456Z"},
        {"sections", entries},
    };
    const auto json = QJsonDocument(response).toJson(QJsonDocument::Compact);
    std::fwrite(json.constData(), 1, json.size(), stdout);
}
