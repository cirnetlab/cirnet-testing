#include "dashboard_overview.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>
#include <algorithm>
#include <utility>

void OverviewProgress::add(const OverviewProgress &progress)
{
    passed += progress.passed;
    total += progress.total;
    failed += progress.failed;
    stale += progress.stale;
    unverified += progress.unverified;
}

QString planningRepositoryKey(const QString &repository)
{
    auto key = repository.trimmed().toCaseFolded();
    if (key.startsWith("https://github.com/")) key.remove(0, 19);
    if (key.endsWith(".git")) key.chop(4);
    if (!key.isEmpty() && !key.contains('/')) key.prepend("cirnetlab/");
    return key;
}

namespace {

QJsonObject data(const QJsonObject &section)
{
    if (section.value("status") != "PASS") return {};
    return section.value("data").toObject();
}

QString repositoryKey(const QString &path)
{
    auto key = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    key = key.toCaseFolded();
#endif
    return key;
}

bool sameRepository(const QString &left, const QString &right)
{
    return repositoryKey(left) == repositoryKey(right);
}

bool matchesPlan(const QJsonObject &plan, const OverviewSources &sources)
{
    if (sources.repository.isEmpty()) return true;
    auto repository = plan.value("repository").toString();
    if (QDir::isAbsolutePath(repository)) return sameRepository(repository, sources.repository);
    const auto identity = sources.repositoryIdentity.isEmpty() ? QFileInfo(sources.repository).fileName() : sources.repositoryIdentity;
    return !repository.isEmpty() && planningRepositoryKey(repository) == planningRepositoryKey(identity);
}

std::optional<int> count(const QJsonObject &object, const char *field)
{
    const int value = object.value(field).toInt(-1);
    return value >= 0 ? std::optional(value) : std::nullopt;
}

QString checkpointId(const QJsonObject &row)
{
    const auto family = row.value("AgentFamily").toString();
    const auto task = row.value("TaskId").toString();
    const auto id = row.value("CheckpointId").toString();
    if (family.isEmpty() || task.isEmpty() || id.isEmpty()) return {};
    return family + "@" + task + "@" + id;
}

QString workloadKey(const QString &repository, const QJsonObject &row, const char *field)
{
    return repositoryKey(repository) + QChar::Null + row.value("kind").toString() + QChar::Null + row.value(field).toString();
}

void projectPlans(DevelopmentOverview &overview, const OverviewSources &sources)
{
    const auto plans = data(sources.plans);
    const auto metrics = plans.value("planMetrics");
    if (!metrics.isArray()) {
        overview.incomplete = true;
        return;
    }

    overview.activePlans = 0;
    overview.verifiedPlans = 0;
    overview.progress = OverviewProgress{};
    QHash<QString, QJsonObject> groups;
    QHash<QString, OverviewProgress> groupTotals;
    const auto roadmapProgress = plans.value("roadmapProgress").toArray();
    for (const auto &value : roadmapProgress) {
        const auto group = value.toObject();
        groups.insert(group.value("id").toString(), group);
    }
    QList<QPair<QString, OverviewUpdate>> updates;
    OverviewIssue reverify{OverviewIssueKind::CriteriaStale, {}, {}, {}, 0};
    for (const auto &value : metrics.toArray()) {
        const auto plan = value.toObject();
        if (!matchesPlan(plan, sources)) continue;
        const auto id = plan.value("id").toString();
        const auto title = plan.value("title").toString(id);
        const auto state = plan.value("state").toString();
        const int passed = plan.value("criteriaPassed").toInt();
        const int total = plan.value("criteriaTotal").toInt();
        const auto recent = plan.value("recent").toObject();
        const bool verified = plan.value("technicallyVerified").toBool(state == "verified" && total > 0 && passed == total);
        const int failed = plan.value("criteriaFailed").toInt();
        const int stale = plan.value("criteriaStale").toInt();
        const OverviewProgress metrics{{}, passed, total, failed, stale, qMax(0, total - passed - failed - stale)};
        const OverviewLink link{"Roadmap", id, {}};
        if (state == "in-progress") ++*overview.activePlans;
        if (verified) ++*overview.verifiedPlans;
        overview.progress->add(metrics);
        auto parent = plan.value("parentId").toString();
        // A plan contributes once to each of its containing roadmap groups.
        QSet<QString> parents;
        while (groups.contains(parent) && !parents.contains(parent)) {
            parents.insert(parent);
            const auto group = groups.value(parent);
            if (group.value("kind") == "roadmap") {
                auto &totalProgress = groupTotals[parent];
                totalProgress.title = group.value("title").toString();
                totalProgress.add(metrics);
            }
            parent = group.value("parentId").toString();
        }
        if (state == "blocked") {
            const auto blockers = recent.value("blockers").toArray();
            const auto detail = blockers.isEmpty() ? recent.value("summary").toString() : blockers.first().toString();
            overview.issues.append({OverviewIssueKind::PlanBlocked, title, detail, link});
        } else if (failed > 0) {
            overview.issues.append({OverviewIssueKind::CriteriaFailed, title, {}, link, failed});
        }
        if (stale > 0 && !id.isEmpty()) {
            reverify.count += stale;
            reverify.related.append({title, link});
        }
        if (!recent.isEmpty()) {
            updates.append({recent.value("recordedAt").toString(),
                            {title, recent.value("status").toString(state), recent.value("summary").toString(),
                             {"Progress", id, {}}, recent.value("currentPlanRevision").toBool(true),
                             recent.value("recordedAt").toString(), recent.value("currentlyVerified").toBool()}});
        }
    }
    if (reverify.count > 0) {
        if (reverify.related.size() == 1) {
            const auto &plan = reverify.related.first();
            reverify.subject = plan.first;
            reverify.link = plan.second;
            reverify.related.clear();
        }
        overview.issues.append(reverify);
    }
    for (const auto &value : roadmapProgress) {
        const auto group = groupTotals.value(value.toObject().value("id").toString());
        if (group.total > 0) overview.roadmaps.append(group);
    }
    std::stable_sort(updates.begin(), updates.end(), [](const auto &left, const auto &right) {
        return left.first > right.first;
    });
    for (qsizetype i = 0; i < qMin<qsizetype>(3, updates.size()); ++i) overview.activity.append(updates.at(i).second);
}

void projectCheckpoints(DevelopmentOverview &overview, const OverviewSources &sources)
{
    overview.checkpointsInScope = sources.repository.isEmpty() || sameRepository(sources.repository, sources.workspace);
    overview.checkpointsLimitedScope = sources.multipleRepositories;
    if (!overview.checkpointsInScope) return;
    const auto checks = data(sources.checkpoints);
    const auto discovery = checks.value("discovery").toObject();
    const auto candidates = discovery.value("Candidates");
    const auto blocked = discovery.value("Status") == "BLOCKED" || sources.checkpoints.value("status") == "BLOCKED";
    overview.incomplete |= !candidates.isArray() || blocked;
    if (blocked) {
        overview.checkpointRead.state = candidates.isArray() ? OverviewReadState::Incomplete : OverviewReadState::Unavailable;
        QStringList reasons;
        for (const auto &value : discovery.value("Blockers").toArray()) {
            if (!value.toString().isEmpty() && !reasons.contains(value.toString())) reasons.append(value.toString());
        }
        if (!reasons.isEmpty()) overview.checkpointRead.reason = reasons.join(" · ");
    }
    QSet<QString> open;
    QSet<QString> ambiguous;
    for (const auto &value : candidates.toArray()) {
        const auto candidate = value.toObject();
        const auto id = checkpointId(candidate);
        if (id.isEmpty()) continue;
        if (candidate.value("Ambiguous").toBool() || open.contains(id)) ambiguous.insert(id);
        open.insert(id);
    }
    if (candidates.isArray() && (!blocked || !open.isEmpty())) overview.checkpoints = int(open.size());
    const auto verified = checks.value("verification").toObject();
    const auto reviewed = checkpointId(verified);
    if (open.contains(reviewed) && verified.value("AcceptanceReady").toBool()) {
        overview.issues.append({OverviewIssueKind::CheckpointReview, verified.value("TaskId").toString(), {},
                               {"Continuity", reviewed, {}}});
        open.remove(reviewed);
    }
    if (!open.isEmpty()) {
        const auto id = open.size() == 1 ? *open.cbegin() : QString{};
        overview.issues.append({OverviewIssueKind::UnfinishedCheckpoint, {}, {},
                               {"Continuity", ambiguous.contains(id) ? QString{} : id, {}}, int(open.size())});
    }
}

void projectVerification(DevelopmentOverview &overview, const OverviewSources &sources)
{
    const auto summary = sources.activity.value("summary").toObject();
    const bool partial = !sources.verificationScopeComplete
        || (sources.registryRead && sources.registryRead->state != OverviewReadState::Ready)
        || sources.activity.value("truncated").toBool()
        || sources.activity.value("unreadable").toInt() > 0;
    if (partial && (overview.verificationRead.state == OverviewReadState::Ready
                    || overview.verificationRead.state == OverviewReadState::Empty))
        overview.verificationRead.state = OverviewReadState::Incomplete;
    const auto known = [&](const char *field) {
        auto value = count(summary, field);
        if (partial && value == 0) value.reset();
        return value;
    };
    overview.testsPassed = known("currentTestsPassed");
    overview.testsFailed = known("currentTestFailures");
    overview.testsBlocked = known("currentTestBlocked");
    overview.benchmarks = known("currentBenchmarksMeasured");
    overview.benchmarkFailures = known("currentBenchmarkFailures");
    overview.benchmarkBlocked = known("currentBenchmarkBlocked");
    overview.benchmarkRegressions = known("currentBenchmarkRegressions");
    overview.benchmarkSlower = known("currentBenchmarkSlower");
    overview.benchmarkMissingBaselines = known("currentBenchmarkMissingBaselines");
    overview.benchmarkNeedsBaseline = overview.benchmarkMissingBaselines.value_or(0) > 0;

    const auto evidence = [&](const char *field) {
        const auto run = summary.value(field).toObject();
        const auto repository = run.value("repository").toString();
        if (overview.verificationRead.state == OverviewReadState::Stale || !run.value("runId").isString()
            || (!sources.repository.isEmpty() && !sameRepository(repository, sources.repository))) return OverviewLink{};
        return OverviewLink{"Evidence", run.value("runId").toString(), repository};
    };
    overview.testEvidence = evidence("currentTestRun");
    overview.benchmarkEvidence = evidence("currentBenchmarkRun");

    QSet<QString> reported;
    const auto rows = summary.value("overviewIssues").toArray();
    for (const auto &value : rows) {
        const auto row = value.toObject();
        const auto repository = row.value("repository").toString();
        const auto run = row.value("runId").toString();
        if (repository.isEmpty() || run.isEmpty() || (!sources.repository.isEmpty() && !sameRepository(repository, sources.repository))) continue;
        const auto workload = workloadKey(repository, row, "checkId");
        const auto type = row.value("kind").toString();
        const auto profile = row.value("profile").toString();
        const auto key = workload + QChar::Null + profile;
        if (reported.contains(key)) continue;
        reported.insert(key);
        const auto status = row.value("status").toString();
        const auto kind = status == "FAIL" ? OverviewIssueKind::VerificationFailed
            : status == "REGRESSION" ? OverviewIssueKind::PerformanceRegression
            : status == "BASELINE" ? OverviewIssueKind::Baseline : OverviewIssueKind::VerificationBlocked;
        overview.issues.append({kind, row.value("checkId").toString(), row.value("reason").toString(),
            {"Evidence", run, repository}, 1, type, profile, row.value("changePercent").toDouble()});
    }
    overview.additionalIssues += qMax(0, summary.value("overviewIssueCount").toInt() - int(rows.size()));

}

void projectCapabilities(DevelopmentOverview &overview, const OverviewSources &sources)
{
    QSet<QString> workloads;
    for (const auto &issue : overview.issues) {
        if (issue.link.route != "Evidence" || !issue.profile.isEmpty() ||
            (issue.kind != OverviewIssueKind::VerificationFailed && issue.kind != OverviewIssueKind::VerificationBlocked)) continue;
        const QJsonObject workload{{"kind", issue.verificationType}, {"id", issue.subject}};
        workloads.insert(workloadKey(issue.link.repository, workload, "id"));
    }
    auto reports = sources.scopedCapabilities;
    if (!sources.capabilities.isEmpty()) reports.append(sources.capabilities);
    for (const auto &reply : reports) {
        const auto result = reply.value("result").toObject();
        const auto repository = result.value("repository").toString(sources.capabilityRepository);
        if (!sources.repository.isEmpty() && !sameRepository(repository, sources.repository)) continue;
        for (const auto &value : result.value("capabilities").toArray()) {
            const auto capability = value.toObject();
            const auto key = workloadKey(repository, capability, "id");
            if (capability.value("availability") != "BLOCKED" || capability.value("integration") != "native"
                || workloads.contains(key)) continue;
            workloads.insert(key);
            const auto id = capability.value("id").toString();
            const auto type = capability.value("kind").toString();
            overview.issues.append({OverviewIssueKind::Prerequisite, capability.value("label").toString(id),
                capability.value("reason").toString(),
                {type == "software-benchmark" ? "Benchmark" : "Quality", id, repository, result.value("revision").toString()}, 1, type});
        }
    }
}

void groupRelatedIssues(DevelopmentOverview &overview)
{
    QHash<QString, qsizetype> groups;
    QList<OverviewIssue> issues;
    for (auto issue : std::as_const(overview.issues)) {
        if (issue.detail.trimmed().isEmpty() ||
            (issue.kind != OverviewIssueKind::Prerequisite && issue.kind != OverviewIssueKind::VerificationBlocked)) {
            issues.append(std::move(issue));
            continue;
        }
        const auto key = repositoryKey(issue.link.repository) + QChar::Null + issue.detail.simplified();
        const auto index = groups.value(key, -1);
        if (index < 0) {
            groups.insert(key, issues.size());
            issues.append(std::move(issue));
        } else {
            auto &group = issues[index];
            if (group.related.isEmpty()) group.related.append({group.subject, group.link});
            group.related.append({issue.subject, issue.link});
            group.count = int(group.related.size());
        }
    }
    overview.issues = std::move(issues);
}

void projectAcceptance(DevelopmentOverview &overview, const OverviewSources &sources)
{
    if (sources.acceptanceRead.state == OverviewReadState::Stale) return;
    const auto envelope = data(sources.acceptance);
    const auto report = envelope.value("result").toObject();
    const auto repository = report.value("repository").toString();
    const auto candidate = report.value("candidate").toString();
    if (envelope.value("schemaVersion") != 1 || envelope.value("authority") != "quality-read-model"
        || repository.isEmpty() || candidate.isEmpty()) {
        if (overview.acceptanceRead.state == OverviewReadState::Ready)
            overview.acceptanceRead.state = OverviewReadState::Unavailable;
        return;
    }
    overview.acceptanceRead.repository = repository;
    const bool matches = [&] {
        if (!sources.repository.isEmpty() && !sameRepository(repository, sources.repository)) return false;
        for (auto scope = sources.revisions.constBegin(); scope != sources.revisions.constEnd(); ++scope)
            if (sameRepository(scope.key(), repository) && scope.value() == candidate) return true;
        return false;
    }();
    if (!matches) {
        if (overview.acceptanceRead.state == OverviewReadState::Ready)
            overview.acceptanceRead.state = OverviewReadState::OutOfScope;
        return;
    }
    const auto acceptance = report.value("acceptance").toObject();
    if (acceptance.value("ownerAccepted").toBool() ||
        (acceptance.value("ownerAccepted").isBool() && acceptance.value("readyForOwnerAcceptance").toBool())) {
        overview.ownerAccepted = acceptance.value("ownerAccepted").toBool();
        overview.acceptanceEvidence = {"CommittedEvidence", {}, repository};
    } else if (overview.acceptanceRead.state == OverviewReadState::Ready) {
        overview.acceptanceRead.state = OverviewReadState::Empty;
    }
}

} // namespace

DevelopmentOverview projectDevelopmentOverview(const OverviewSources &sources)
{
    DevelopmentOverview overview;
    overview.repository = sources.repository;
    overview.planRead = sources.planRead;
    overview.checkpointRead = sources.checkpointRead;
    overview.verificationRead = sources.verificationRead;
    overview.capabilityRead = sources.capabilityRead;
    overview.capabilityBindings = sources.capabilityBindings;
    overview.acceptanceRead = sources.acceptanceRead;
    overview.registryRead = sources.registryRead;
    const auto project = [&](OverviewReadState state, auto operation) {
        const auto first = overview.issues.size();
        const int additional = overview.additionalIssues;
        operation(overview, sources);
        if (state == OverviewReadState::Stale) {
            // Retain the last observed figures, while excluding obsolete actions from the live total.
            overview.issues.resize(first);
            overview.additionalIssues = additional;
        }
    };
    project(overview.planRead.state, projectPlans);
    project(overview.checkpointRead.state, projectCheckpoints);
    project(overview.verificationRead.state, projectVerification);
    project(overview.capabilityRead.state, projectCapabilities);
    projectAcceptance(overview, sources);
    groupRelatedIssues(overview);
    if (!overview.checkpointsInScope) overview.checkpointRead.state = OverviewReadState::OutOfScope;
    if (overview.checkpointRead.state == OverviewReadState::Ready && overview.checkpoints == 0)
        overview.checkpointRead.state = OverviewReadState::Empty;
    if (overview.planRead.state == OverviewReadState::Ready && overview.progress && overview.progress->total == 0)
        overview.planRead.state = OverviewReadState::Empty;
    for (const auto *source : {&overview.planRead, &overview.checkpointRead, &overview.verificationRead, &overview.capabilityRead}) {
        overview.incomplete |= source->state != OverviewReadState::Ready && source->state != OverviewReadState::Empty
            && source->state != OverviewReadState::OutOfScope;
    }
    if (overview.registryRead) overview.incomplete |= overview.registryRead->state != OverviewReadState::Ready;
    std::stable_sort(overview.issues.begin(), overview.issues.end(), [](const auto &left, const auto &right) {
        return left.kind < right.kind;
    });
    return overview;
}
